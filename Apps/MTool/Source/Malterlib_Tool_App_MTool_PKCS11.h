// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "Malterlib_Tool_App_MTool_Main.h"

namespace NMib::NTool
{
	// Signs with an RSA key on a token, such as a smart card or a cloud key, through the PKCS #11 library of its vendor. The functions of
	// the library block, so the actor has a thread of its own. It has to be destroyed explicitly, which closes the token.
	struct CPKCS11TokenActor : public NConcurrency::CActor
	{
		using CActorHolder = NConcurrency::CSeparateThreadActorHolder;

		enum class ELogin
		{
			mc_NotNeeded
			, mc_PIN
			, mc_OnDevice // The token asks for the PIN itself
		};

		CPKCS11TokenActor(CStr const &_Library);
		~CPKCS11TokenActor();

		NConcurrency::TCFuture<ELogin> f_Open();
		NConcurrency::TCFuture<void> f_Login(CStrSecure _PIN);
		NConcurrency::TCFuture<TCVector<CByteVector>> f_GetCertificates();
		NConcurrency::TCFuture<void> f_SelectKey(CByteVector _Certificate);
		NConcurrency::TCFuture<CByteVector> f_SignSHA256(CByteVector _Digest);

	protected:
		NConcurrency::TCFuture<void> fp_Destroy() override;

	private:
		struct CInternal;

		CStr mp_Library;
		TCUniquePointer<CInternal> mp_pInternal;
	};
}
