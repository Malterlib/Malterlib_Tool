// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_App_MTool_PKCS11.h"

namespace NMib::NTool
{
	using namespace NConcurrency;

	namespace
	{
		constexpr fp64 gc_LockTimeout = 10.0 * 60.0; // Seconds

		// The part of the interface of PKCS #11 that signing uses. Its structures are packed on Windows only.
		using CK_ULONG = unsigned long; // NOLINT(malterlib-type-naming): the names of the standard
		using CK_RV = CK_ULONG; // NOLINT(malterlib-type-naming): the names of the standard

#ifdef DPlatformFamily_Windows
#	pragma pack(push, 1)
#endif
		struct CVersion
		{
			uint8 m_Major = 0;
			uint8 m_Minor = 0;
		};

		struct CFunctionList
		{
			CVersion m_Version;
			void *m_Functions[68] = {};
		};

		struct CTokenInfo
		{
			uint8 m_Label[32] = {};
			uint8 m_Manufacturer[32] = {};
			uint8 m_Model[16] = {};
			uint8 m_SerialNumber[16] = {};
			CK_ULONG m_Flags = 0;
			CK_ULONG m_Limits[10] = {};
			CVersion m_HardwareVersion;
			CVersion m_FirmwareVersion;
			uint8 m_UTCTime[16] = {};
		};

		struct CAttribute
		{
			CK_ULONG m_Type = 0;
			void *m_pValue = nullptr;
			CK_ULONG m_nBytes = 0;
		};

		struct CMechanism
		{
			CK_ULONG m_Mechanism = 0;
			void *m_pParameter = nullptr;
			CK_ULONG m_nBytes = 0;
		};
#ifdef DPlatformFamily_Windows
#	pragma pack(pop)
#endif

		// Positions in the function list
		enum EFunction
		{
			EFunction_Initialize          = 0
			, EFunction_Finalize          = 1
			, EFunction_GetSlotList       = 4
			, EFunction_GetTokenInfo      = 6
			, EFunction_OpenSession       = 12
			, EFunction_CloseSession      = 13
			, EFunction_Login             = 18
			, EFunction_GetAttributeValue = 24
			, EFunction_FindObjectsInit   = 26
			, EFunction_FindObjects       = 27
			, EFunction_FindObjectsFinal  = 28
			, EFunction_SignInit          = 42
			, EFunction_Sign              = 43
		};

		constexpr CK_ULONG gc_FunctionFailed = 0x6;
		constexpr CK_ULONG gc_DeviceRemoved = 0x32;
		constexpr CK_ULONG gc_TokenNotPresent = 0xE0;
		constexpr CK_ULONG gc_AlreadyInitialized = 0x191;
		constexpr CK_ULONG gc_AlreadyLoggedIn = 0x100;
		constexpr CK_ULONG gc_PINIncorrect = 0xA0;
		constexpr CK_ULONG gc_PINLocked = 0xA4;

		constexpr CK_ULONG gc_TokenLoginRequired = 0x4;
		constexpr CK_ULONG gc_TokenProtectedAuthentication = 0x100;
		constexpr CK_ULONG gc_SessionSerial = 0x4;
		constexpr CK_ULONG gc_User = 1;

		constexpr CK_ULONG gc_AttributeClass = 0x0;
		constexpr CK_ULONG gc_AttributeValue = 0x11;
		constexpr CK_ULONG gc_AttributeID = 0x102;
		constexpr CK_ULONG gc_ClassCertificate = 1;
		constexpr CK_ULONG gc_ClassPrivateKey = 3;
		constexpr CK_ULONG gc_MechanismRSA = 1;

		// The DigestInfo of a SHA-256 hash, up to the hash, which the mechanism leaves to its caller
		constexpr uint8 gc_SHA256DigestInfo[] = {0x30, 0x31, 0x30, 0x0D, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00, 0x04, 0x20};
	}

	struct CPKCS11TokenActor::CInternal
	{
		CInternal();
		~CInternal();

		template <typename ...tfp_CParams>
		CK_RV f_Call(EFunction _Function, tfp_CParams ...p_Params);
		template <typename ...tfp_CParams>
		void f_CallChecked(EFunction _Function, ch8 const *_pAction, tfp_CParams ...p_Params);

		TCVector<CK_ULONG> f_FindObjects(CK_ULONG _Class, CByteVector const *_pID);
		CByteVector f_GetAttribute(CK_ULONG _Object, CK_ULONG _Attribute);

		CLockFile m_Lock; // Released last, when the session has ended
		void *m_pLibrary = nullptr;
		CFunctionList *m_pFunctions = nullptr;
		CK_ULONG m_Session = 0;
		CK_ULONG m_Key = 0;
		ELogin m_Login = ELogin::mc_NotNeeded;
		bool m_bInitialized = false;
		bool m_bSession = false;
		bool m_bKey = false;
	};

	// A token fails to sign for a process while another one uses it, which the targets of a build do at the same time
	CPKCS11TokenActor::CInternal::CInternal()
		: m_Lock(CFile::fs_GetUserLocalProgramDirectory() / "SignWindows.lock") // The temporary directory can differ between the processes of a user
	{
		CFile::fs_CreateDirectory(CFile::fs_GetPath(m_Lock.f_GetLockFile()));
		m_Lock.f_LockWithException(gc_LockTimeout);
	}

	CPKCS11TokenActor::CInternal::~CInternal()
	{
		if (m_bSession)
			f_Call(EFunction_CloseSession, m_Session);
		if (m_bInitialized)
			f_Call(EFunction_Finalize, static_cast<void *>(nullptr));

		// The library stays loaded, as it can have threads that end after it is finalized
	}

	template <typename ...tfp_CParams>
	CK_RV CPKCS11TokenActor::CInternal::f_Call(EFunction _Function, tfp_CParams ...p_Params)
	{
		auto *pFunction = m_pFunctions->m_Functions[_Function];
		if (!pFunction)
			DMibError("The PKCS #11 library lacks a function that signing needs");

		using FFunction = CK_RV (tfp_CParams ...p_FunctionParams);

		return reinterpret_cast<FFunction *>(pFunction)(p_Params...);
	}

	template <typename ...tfp_CParams>
	void CPKCS11TokenActor::CInternal::f_CallChecked(EFunction _Function, ch8 const *_pAction, tfp_CParams ...p_Params)
	{
		CK_RV Result = f_Call(_Function, p_Params...);
		if (Result == 0)
			return;

		if (Result == gc_PINIncorrect)
			DMibError("The PIN is incorrect");
		if (Result == gc_PINLocked)
			DMibError("The PIN is locked");

		if (Result == gc_DeviceRemoved || Result == gc_TokenNotPresent)
			DMibError("Failed to {}, as the token isn't there any more. Check that it is still connected or logged in"_f << _pAction);

		if (Result == gc_FunctionFailed)
			DMibError("Failed to {}, as the token refused it. One in the cloud, as SimplySign, may need a new login or have a limit on signatures"_f << _pAction);

		DMibError("Failed to {} with the PKCS #11 library: error 0x{nfh}"_f << _pAction << uint64(Result));
	}

	TCVector<CK_ULONG> CPKCS11TokenActor::CInternal::f_FindObjects(CK_ULONG _Class, CByteVector const *_pID)
	{
		CByteVector ID;
		CAttribute Attributes[2];
		Attributes[0] = {gc_AttributeClass, &_Class, sizeof(_Class)};
		CK_ULONG nAttributes = 1;
		if (_pID)
		{
			ID = *_pID;
			Attributes[1] = {gc_AttributeID, ID.f_GetArray(), CK_ULONG(ID.f_GetLen())};
			++nAttributes;
		}

		f_CallChecked(EFunction_FindObjectsInit, "search the token", m_Session, static_cast<CAttribute *>(Attributes), nAttributes);
		auto Cleanup = g_OnScopeExit / [&]
			{
				f_Call(EFunction_FindObjectsFinal, m_Session);
			}
		;

		TCVector<CK_ULONG> Objects;
		while (true)
		{
			CK_ULONG Object = 0;
			CK_ULONG nObjects = 0;
			f_CallChecked(EFunction_FindObjects, "search the token", m_Session, &Object, CK_ULONG(1), &nObjects);
			if (!nObjects)
				return Objects;

			Objects.f_Insert(Object);
		}
	}

	CByteVector CPKCS11TokenActor::CInternal::f_GetAttribute(CK_ULONG _Object, CK_ULONG _Attribute)
	{
		CAttribute Attribute{_Attribute, nullptr, 0};
		f_CallChecked(EFunction_GetAttributeValue, "read the token", m_Session, _Object, &Attribute, CK_ULONG(1));

		CByteVector Value;
		Value.f_SetLen(Attribute.m_nBytes);
		Attribute.m_pValue = Value.f_GetArray();
		f_CallChecked(EFunction_GetAttributeValue, "read the token", m_Session, _Object, &Attribute, CK_ULONG(1));
		Value.f_SetLen(Attribute.m_nBytes);

		return Value;
	}

	// Opens a session on the only token that the library has
	CPKCS11TokenActor::CPKCS11TokenActor(CStr const &_Library)
		: mp_Library(_Library)
	{
	}

	CPKCS11TokenActor::~CPKCS11TokenActor() = default;

	TCFuture<void> CPKCS11TokenActor::fp_Destroy()
	{
		mp_pInternal.f_Clear();

		co_return {};
	}

	// Waits for other processes that use a token
	TCFuture<CPKCS11TokenActor::ELogin> CPKCS11TokenActor::f_Open()
	{
		co_await ECoroutineFlag_CaptureExceptions;

		mp_pInternal = fg_Construct();
		auto &Internal = *mp_pInternal;

		Internal.m_pLibrary = NSys::fg_LoadLibrary(mp_Library);
		if (!Internal.m_pLibrary)
			DMibError("Failed to load the PKCS #11 library '{}'"_f << mp_Library);

		auto fGetFunctionList = reinterpret_cast<CK_RV (*)(CFunctionList **o_pFunctionList)>(NSys::fg_GetLibrarySymbol(Internal.m_pLibrary, "C_GetFunctionList"));
		if (!fGetFunctionList || fGetFunctionList(&Internal.m_pFunctions) != 0 || !Internal.m_pFunctions)
			DMibError("'{}' isn't a PKCS #11 library"_f << mp_Library);

		CK_RV Result = Internal.f_Call(EFunction_Initialize, static_cast<void *>(nullptr));
		if (Result != 0 && Result != gc_AlreadyInitialized)
			DMibError("Failed to initialize the PKCS #11 library: error 0x{nfh}"_f << uint64(Result));
		Internal.m_bInitialized = Result == 0;

		CK_ULONG Slots[16] = {};
		CK_ULONG nSlots = 16;
		Internal.f_CallChecked(EFunction_GetSlotList, "list the tokens", uint8(1), static_cast<CK_ULONG *>(Slots), &nSlots);
		if (nSlots == 0)
			DMibError("The PKCS #11 library has no token. Log in to the software of its vendor first");
		if (nSlots > 1)
			DMibError("The PKCS #11 library has {} tokens, and only one is supported"_f << uint64(nSlots));

		CTokenInfo TokenInfo;
		Internal.f_CallChecked(EFunction_GetTokenInfo, "read the token", Slots[0], &TokenInfo);
		if (TokenInfo.m_Flags & gc_TokenLoginRequired)
			Internal.m_Login = TokenInfo.m_Flags & gc_TokenProtectedAuthentication ? ELogin::mc_OnDevice : ELogin::mc_PIN;

		Internal.f_CallChecked(EFunction_OpenSession, "open a session", Slots[0], gc_SessionSerial, static_cast<void *>(nullptr), static_cast<void *>(nullptr), &Internal.m_Session);
		Internal.m_bSession = true;

		co_return Internal.m_Login;
	}

	// The PIN is only used when f_Open returned that one is needed
	TCFuture<void> CPKCS11TokenActor::f_Login(CStrSecure _PIN)
	{
		co_await ECoroutineFlag_CaptureExceptions;

		auto &Internal = *mp_pInternal;
		bool bPIN = Internal.m_Login == ELogin::mc_PIN;

		CK_RV Result = Internal.f_Call(EFunction_Login, Internal.m_Session, gc_User, bPIN ? _PIN.f_GetStrUniqueWritable() : nullptr, CK_ULONG(bPIN ? _PIN.f_GetLen() : 0));
		if (Result == 0 || Result == gc_AlreadyLoggedIn)
			co_return {};

		if (Result == gc_PINIncorrect)
			DMibError("The PIN is incorrect");
		if (Result == gc_PINLocked)
			DMibError("The PIN is locked");

		DMibError("Failed to log in to the token: error 0x{nfh}"_f << uint64(Result));
	}

	TCFuture<TCVector<CByteVector>> CPKCS11TokenActor::f_GetCertificates()
	{
		co_await ECoroutineFlag_CaptureExceptions;

		TCVector<CByteVector> Certificates;
		for (auto &Object : mp_pInternal->f_FindObjects(gc_ClassCertificate, nullptr))
			Certificates.f_Insert(mp_pInternal->f_GetAttribute(Object, gc_AttributeValue));

		co_return Certificates;
	}

	// Select the private key that belongs to a certificate of f_GetCertificates, which has the same ID
	TCFuture<void> CPKCS11TokenActor::f_SelectKey(CByteVector _Certificate)
	{
		co_await ECoroutineFlag_CaptureExceptions;

		auto &Internal = *mp_pInternal;
		for (auto &Object : Internal.f_FindObjects(gc_ClassCertificate, nullptr))
		{
			if (Internal.f_GetAttribute(Object, gc_AttributeValue) != _Certificate)
				continue;

			auto ID = Internal.f_GetAttribute(Object, gc_AttributeID);
			auto Keys = Internal.f_FindObjects(gc_ClassPrivateKey, &ID);
			if (Keys.f_IsEmpty())
				break;

			Internal.m_Key = Keys[0];
			Internal.m_bKey = true;

			co_return {};
		}

		DMibError("The token has no private key for the certificate");
	}

	// An RSASSA-PKCS1-v1_5 signature of the data that has this hash
	TCFuture<CByteVector> CPKCS11TokenActor::f_SignSHA256(CByteVector _Digest)
	{
		co_await ECoroutineFlag_CaptureExceptions;

		auto &Internal = *mp_pInternal;
		DMibRequire(Internal.m_bKey);

		CByteVector Data(gc_SHA256DigestInfo, sizeof(gc_SHA256DigestInfo));
		Data.f_Insert(_Digest);

		CMechanism Mechanism{gc_MechanismRSA, nullptr, 0};
		Internal.f_CallChecked(EFunction_SignInit, "start signing", Internal.m_Session, &Mechanism, Internal.m_Key);

		CByteVector Signature;
		Signature.f_SetLen(1024);
		CK_ULONG nBytes = CK_ULONG(Signature.f_GetLen());
		Internal.f_CallChecked(EFunction_Sign, "sign", Internal.m_Session, Data.f_GetArray(), CK_ULONG(Data.f_GetLen()), Signature.f_GetArray(), &nBytes);
		Signature.f_SetLen(nBytes);

		co_return Signature;
	}
}
