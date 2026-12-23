// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "Malterlib_Tool_App_MTool_Main.h"

#include <Mib/Stream/Binary>

#include <openssl/bytestring.h>

// What Windows signatures and driver catalogs have in common: the DER encoding, and the hash of a file
namespace NMib::NTool::NAuthenticode
{
	inline constexpr ch8 gc_OID_SHA256[] = "2.16.840.1.101.3.4.2.1";
	inline constexpr ch8 gc_OID_SignedData[] = "1.2.840.113549.1.7.2";
	inline constexpr ch8 gc_OID_CertificateTrustList[] = "1.3.6.1.4.1.311.10.1";
	inline constexpr ch8 gc_OID_IndirectData[] = "1.3.6.1.4.1.311.2.1.4";
	inline constexpr ch8 gc_OID_PEImageData[] = "1.3.6.1.4.1.311.2.1.15";
	inline constexpr ch8 gc_OID_CabinetData[] = "1.3.6.1.4.1.311.2.1.25"; // Also for files in catalogs that aren't cabinets

	inline constexpr CBS_ASN1_TAG gc_Constructed0 = CBS_ASN1_CONTEXT_SPECIFIC | CBS_ASN1_CONSTRUCTED | 0;
	inline constexpr CBS_ASN1_TAG gc_Constructed1 = CBS_ASN1_CONTEXT_SPECIFIC | CBS_ASN1_CONSTRUCTED | 1;
	inline constexpr CBS_ASN1_TAG gc_Constructed2 = CBS_ASN1_CONTEXT_SPECIFIC | CBS_ASN1_CONSTRUCTED | 2;

	using CReadStream = NStream::TCBinaryStreamMemoryConstRef<NStream::CBinaryStreamLittleEndian>;
	using CWriteStream = NStream::TCBinaryStreamMemory<NStream::CBinaryStreamLittleEndian>;

	enum class EIndirectDataUse
	{
		mc_Catalog
		, mc_Signature
	};

	// The parts of a file that its hash covers. For an executable those are without the checksum, the directory entry of the signature
	// and the signature itself, so that signing it doesn't change the hash.
	struct CHashedRanges
	{
		struct CRange
		{
			umint m_Start = 0;
			umint m_End = 0;
		};

		static CHashedRanges fs_File(CByteVector const &_Data);
		static CHashedRanges fs_Executable(CByteVector const &_Data);

		template <typename tf_CHash>
		CByteVector f_Digest(CByteVector const &_Data) const;

		TCVector<CRange> m_Ranges;
		umint m_nPadding = 0;
	};

	// Where the header of an executable has what signing changes
	struct CExecutableLayout
	{
		CExecutableLayout(CByteVector const &_Data);

		umint m_CheckSum = 0;
		umint m_SecurityDirectory = 0;
		umint m_End = 0; // Of the contents, where the signature starts if there is one
	};

	struct CCabinetHeader
	{
		template <typename tf_CStream>
		void f_Stream(tf_CStream &_Stream);

		static constexpr umint mc_Size = 36;
		static constexpr uint32 mc_Magic = 0x4643'534D; // MSCF
		static constexpr uint16 mc_FlagReserve = 4;     // The header is followed by a CCabinetReserve

		uint32 m_Magic = mc_Magic;
		uint32 m_Reserved0 = 0;
		uint32 m_Size = 0; // Of the cabinet, without its signature
		uint32 m_Reserved1 = 0;
		uint32 m_FilesOffset = 0;
		uint32 m_Reserved2 = 0;
		uint16 m_Version = 0x0103;
		uint16 m_nFolders = 1;
		uint16 m_nFiles = 0;
		uint16 m_Flags = 0;
		uint16 m_SetIdentifier = 0;
		uint16 m_iInSet = 0;
	};

	struct CCabinetFolder
	{
		template <typename tf_CStream>
		void f_Stream(tf_CStream &_Stream);

		static constexpr umint mc_Size = 8;

		uint32 m_BlocksOffset = 0;
		uint16 m_nBlocks = 0;
		uint16 m_Compression = 1; // MSZIP
	};

	// What follows the header of a cabinet that is signed, or prepared for it
	struct CCabinetReserve
	{
		template <typename tf_CStream>
		void f_Stream(tf_CStream &_Stream);

		static constexpr umint mc_Size = 24;
		static constexpr uint16 mc_HeaderReserveSize = 20; // From the marker on

		uint16 m_HeaderReserveSize = mc_HeaderReserveSize;
		uint8 m_FolderReserveSize = 0;
		uint8 m_BlockReserveSize = 0;
		uint32 m_Marker = 0x0010'0000;
		uint32 m_SignatureOffset = 0;
		uint32 m_SignatureSize = 0;
		uint32 m_Reserved0 = 0;
		uint32 m_Reserved1 = 0;
	};

	void fg_Check(int _Result);

	template <typename tf_FContents>
	void fg_AddElement(CBB *_pParent, CBS_ASN1_TAG _Tag, tf_FContents &&_fContents);
	template <typename tf_FContents>
	void fg_AddSetOf(CBB *_pParent, CBS_ASN1_TAG _Tag, tf_FContents &&_fContents);
	template <typename tf_FValue>
	void fg_AddAttribute(CBB *_pParent, ch8 const *_pOID, tf_FValue &&_fValue);
	template <typename tf_FContents>
	CByteVector fg_Encode(tf_FContents &&_fContents);

	void fg_AddOID(CBB *_pParent, ch8 const *_pOID);
	void fg_AddOctets(CBB *_pParent, CByteVector const &_Data);
	void fg_AddBytes(CBB *_pParent, CByteVector const &_Data);
	void fg_AddNull(CBB *_pParent);
	void fg_AddAlgorithm(CBB *_pParent, ch8 const *_pOID);
	void fg_AddUTF16BigEndian(CBB *_pParent, CBS_ASN1_TAG _Tag, CStr const &_Value);
	void fg_AddIndirectData(CBB *_pParent, bool _bExecutable, CByteVector const &_Digest, EIndirectDataUse _Use);

	void fg_WriteFile(CStr const &_File, CByteVector const &_Data);
	bool fg_IsExecutable(CByteVector const &_Data);
}

#include "Malterlib_Tool_App_MTool_Authenticode.hpp"
