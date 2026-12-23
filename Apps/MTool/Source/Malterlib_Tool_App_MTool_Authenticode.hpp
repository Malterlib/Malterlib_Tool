// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <openssl/mem.h>

namespace NMib::NTool::NAuthenticode
{
	template <typename tf_CHash>
	CByteVector CHashedRanges::f_Digest(CByteVector const &_Data) const
	{
		tf_CHash Hash;
		for (auto &Range : m_Ranges)
			Hash.f_AddData(_Data.f_GetArray() + Range.m_Start, Range.m_End - Range.m_Start);

		uint8 const Padding[8] = {};
		Hash.f_AddData(Padding, m_nPadding);

		auto Digest = Hash.f_GetDigest();
		return CByteVector(Digest.f_GetData(), Digest.mc_Size);
	}

	// A DER element whose contents _fContents writes
	template <typename tf_FContents>
	void fg_AddElement(CBB *_pParent, CBS_ASN1_TAG _Tag, tf_FContents &&_fContents)
	{
		CBB Child;
		fg_Check(CBB_add_asn1(_pParent, &Child, _Tag));
		_fContents(&Child);
		fg_Check(CBB_flush(_pParent));
	}

	// As fg_AddElement, with the elements that _fContents writes sorted as DER requires of a set
	template <typename tf_FContents>
	void fg_AddSetOf(CBB *_pParent, CBS_ASN1_TAG _Tag, tf_FContents &&_fContents)
	{
		CBB Child;
		fg_Check(CBB_add_asn1(_pParent, &Child, _Tag));
		_fContents(&Child);
		fg_Check(CBB_flush_asn1_set_of(&Child));
		fg_Check(CBB_flush(_pParent));
	}

	// An attribute with the one value that _fValue writes
	template <typename tf_FValue>
	void fg_AddAttribute(CBB *_pParent, ch8 const *_pOID, tf_FValue &&_fValue)
	{
		fg_AddElement
			(
				_pParent
				, CBS_ASN1_SEQUENCE
				, [&](CBB *_pAttribute)
				{
					fg_AddOID(_pAttribute, _pOID);
					fg_AddElement(_pAttribute, CBS_ASN1_SET, _fValue);
				}
			)
		;
	}

	template <typename tf_FContents>
	CByteVector fg_Encode(tf_FContents &&_fContents)
	{
		CBB Encoder;
		CBB_zero(&Encoder);
		auto Cleanup = g_OnScopeExit / [&]
			{
				CBB_cleanup(&Encoder);
			}
		;

		fg_Check(CBB_init(&Encoder, 4096));
		_fContents(&Encoder);

		uint8_t *pData = nullptr;
		size_t nBytes = 0;
		fg_Check(CBB_finish(&Encoder, &pData, &nBytes));

		CByteVector Data(pData, nBytes);
		OPENSSL_free(pData);

		return Data;
	}

	template <typename tf_CStream>
	void CCabinetHeader::f_Stream(tf_CStream &_Stream)
	{
		_Stream % m_Magic;
		_Stream % m_Reserved0;
		_Stream % m_Size;
		_Stream % m_Reserved1;
		_Stream % m_FilesOffset;
		_Stream % m_Reserved2;
		_Stream % m_Version;
		_Stream % m_nFolders;
		_Stream % m_nFiles;
		_Stream % m_Flags;
		_Stream % m_SetIdentifier;
		_Stream % m_iInSet;
	}

	template <typename tf_CStream>
	void CCabinetFolder::f_Stream(tf_CStream &_Stream)
	{
		_Stream % m_BlocksOffset;
		_Stream % m_nBlocks;
		_Stream % m_Compression;
	}

	template <typename tf_CStream>
	void CCabinetReserve::f_Stream(tf_CStream &_Stream)
	{
		_Stream % m_HeaderReserveSize;
		_Stream % m_FolderReserveSize;
		_Stream % m_BlockReserveSize;
		_Stream % m_Marker;
		_Stream % m_SignatureOffset;
		_Stream % m_SignatureSize;
		_Stream % m_Reserved0;
		_Stream % m_Reserved1;
	}
}
