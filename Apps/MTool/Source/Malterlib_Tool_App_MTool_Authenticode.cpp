// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_App_MTool_Authenticode.h"

namespace NMib::NTool::NAuthenticode
{
	void fg_Check(int _Result)
	{
		if (!_Result)
			DMibError("Failed to encode ASN.1");
	}

	void fg_AddOID(CBB *_pParent, ch8 const *_pOID)
	{
		fg_AddElement
			(
				_pParent
				, CBS_ASN1_OBJECT
				, [&](CBB *_pElement)
				{
					fg_Check(CBB_add_asn1_oid_from_text(_pElement, _pOID, NStr::fg_StrLen(_pOID)));
				}
			)
		;
	}

	void fg_AddOctets(CBB *_pParent, CByteVector const &_Data)
	{
		fg_Check(CBB_add_asn1_octet_string(_pParent, _Data.f_GetArray(), _Data.f_GetLen()));
	}

	void fg_AddBytes(CBB *_pParent, CByteVector const &_Data)
	{
		fg_Check(CBB_add_bytes(_pParent, _Data.f_GetArray(), _Data.f_GetLen()));
	}

	void fg_AddNull(CBB *_pParent)
	{
		fg_AddElement
			(
				_pParent
				, CBS_ASN1_NULL
				, [](CBB *_pElement)
				{
				}
			)
		;
	}

	void fg_AddAlgorithm(CBB *_pParent, ch8 const *_pOID)
	{
		fg_AddElement
			(
				_pParent
				, CBS_ASN1_SEQUENCE
				, [&](CBB *_pAlgorithm)
				{
					fg_AddOID(_pAlgorithm, _pOID);
					fg_AddNull(_pAlgorithm);
				}
			)
		;
	}

	void fg_AddUTF16BigEndian(CBB *_pParent, CBS_ASN1_TAG _Tag, CStr const &_Value)
	{
		CWStr Value = _Value;
		fg_AddElement
			(
				_pParent
				, _Tag
				, [&](CBB *_pElement)
				{
					for (umint iCharacter = 0; iCharacter < Value.f_GetLen(); ++iCharacter)
						fg_Check(CBB_add_u16(_pElement, uint16(Value[iCharacter])));
				}
			)
		;
	}

	// The SpcIndirectDataContent that a signature signs, and that the SHA-256 entry of a file in a catalog has
	void fg_AddIndirectData(CBB *_pParent, bool _bExecutable, CByteVector const &_Digest, EIndirectDataUse _Use)
	{
		auto fAddEmptyFile = [&](CBB *_pLink)
			{
				fg_AddElement
					(
						_pLink
						, CBS_ASN1_CONTEXT_SPECIFIC | 0
						, [](CBB *_pElement)
						{
						}
					)
				;
			}
		;
		auto fAddImageData = [&](CBB *_pImageData)
			{
				fg_AddElement
					(
						_pImageData
						, CBS_ASN1_BITSTRING
						, [&](CBB *_pFlags)
						{
							// The number of unused bits, and in a catalog the three bits 101. Inf2Cat and SignTool differ in this.
							if (_Use == EIndirectDataUse::mc_Catalog)
								fg_Check(CBB_add_u16(_pFlags, 0x05A0));
							else
								fg_Check(CBB_add_u8(_pFlags, 0));
						}
					)
				;
				fg_AddElement
					(
						_pImageData
						, gc_Constructed0
						, [&](CBB *_pFile)
						{
							fg_AddElement(_pFile, gc_Constructed2, fAddEmptyFile);
						}
					)
				;
			}
		;

		fg_AddElement
			(
				_pParent
				, CBS_ASN1_SEQUENCE
				, [&](CBB *_pIndirectData)
				{
					fg_AddElement
						(
							_pIndirectData
							, CBS_ASN1_SEQUENCE
							, [&](CBB *_pType)
							{
								if (_bExecutable)
								{
									fg_AddOID(_pType, gc_OID_PEImageData);
									fg_AddElement(_pType, CBS_ASN1_SEQUENCE, fAddImageData);
								}
								else
								{
									fg_AddOID(_pType, gc_OID_CabinetData);
									fg_AddElement(_pType, gc_Constructed2, fAddEmptyFile);
								}
							}
						)
					;
					fg_AddElement
						(
							_pIndirectData
							, CBS_ASN1_SEQUENCE
							, [&](CBB *_pDigestInfo)
							{
								fg_AddAlgorithm(_pDigestInfo, gc_OID_SHA256);
								fg_AddOctets(_pDigestInfo, _Digest);
							}
						)
					;
				}
			)
		;
	}

	// Creates or replaces a file in one step, so that an error, such as a full disk, leaves what was there
	void fg_WriteFile(CStr const &_File, CByteVector const &_Data)
	{
		CStr TempFile = _File + ".MToolWriting";
		auto Cleanup = g_OnScopeExit / [&]
			{
				if (CFile::fs_FileExists(TempFile, EFileAttrib_File))
					CFile::fs_DeleteFile(TempFile);
			}
		;
		{
			CFile File(TempFile, EFileOpen_Write | EFileOpen_ShareAll);
			File.f_Write(_Data.f_GetArray(), _Data.f_GetLen());
			File.f_Close(); // The destructor doesn't report errors
		}

		if (CFile::fs_FileExists(_File, EFileAttrib_File))
		{
			CFile::fs_SetAttributes(TempFile, CFile::fs_GetAttributes(_File));
			CFile::fs_AtomicReplaceFile(TempFile, _File);
		}
		else
			CFile::fs_RenameFile(TempFile, _File);
	}

	bool fg_IsExecutable(CByteVector const &_Data)
	{
		return _Data.f_GetLen() >= 2 && _Data[0] == 'M' && _Data[1] == 'Z';
	}

	CExecutableLayout::CExecutableLayout(CByteVector const &_Data)
		: m_End(_Data.f_GetLen())
	{
		CReadStream Stream(_Data);

		uint32 Header = 0;
		Stream.f_SetPosition(0x3C);
		Stream >> Header;

		uint32 HeaderMagic = 0;
		Stream.f_SetPosition(Header);
		Stream >> HeaderMagic;
		if (HeaderMagic != 0x00004550)
			DMibError("The executable has no PE header");

		umint OptionalHeader = umint(Header) + 24;
		uint16 Magic = 0;
		Stream.f_SetPosition(OptionalHeader);
		Stream >> Magic;
		if (Magic != 0x10B && Magic != 0x20B)
			DMibError("The executable has an unknown optional header");

		m_CheckSum = OptionalHeader + 64;
		m_SecurityDirectory = OptionalHeader + (Magic == 0x20B ? 112 : 96) + 4 * 8;

		uint32 Signature = 0;
		uint32 nSignatureBytes = 0;
		Stream.f_SetPosition(m_SecurityDirectory);
		Stream >> Signature >> nSignatureBytes;
		if (Signature)
		{
			// Anything after the signature would be left out of the hash without notice
			if (Signature < m_SecurityDirectory + 8 || Signature > m_End || m_End - Signature != nSignatureBytes)
				DMibError("The signature of the executable isn't at its end");
			m_End = Signature;
		}
	}

	CHashedRanges CHashedRanges::fs_File(CByteVector const &_Data)
	{
		CHashedRanges Ranges;
		Ranges.m_Ranges.f_Insert({0, _Data.f_GetLen()});

		return Ranges;
	}

	CHashedRanges CHashedRanges::fs_Executable(CByteVector const &_Data)
	{
		CExecutableLayout Layout(_Data);

		CHashedRanges Ranges;
		Ranges.m_Ranges.f_Insert({0, Layout.m_CheckSum});
		Ranges.m_Ranges.f_Insert({Layout.m_CheckSum + 4, Layout.m_SecurityDirectory});
		Ranges.m_Ranges.f_Insert({Layout.m_SecurityDirectory + 8, Layout.m_End});

		// Signing pads the file to where the signature starts
		Ranges.m_nPadding = (8 - Layout.m_End % 8) % 8;

		return Ranges;
	}
}
