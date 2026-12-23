// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_App_MTool_Authenticode.h"
#include "Malterlib_Tool_App_MTool_PKCS11.h"

#include <Mib/Concurrency/AsyncDestroy>
#include <Mib/Cryptography/Hashes/SHA>
#include <Mib/Web/HttpClient>

#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/nid.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>

using namespace NMib::NTool;
using namespace NMib::NTool::NAuthenticode;

namespace
{
	constexpr ch8 gc_OID_RSA[] = "1.2.840.113549.1.1.1";
	constexpr ch8 gc_OID_ContentType[] = "1.2.840.113549.1.9.3";
	constexpr ch8 gc_OID_MessageDigest[] = "1.2.840.113549.1.9.4";
	constexpr ch8 gc_OID_StatementType[] = "1.3.6.1.4.1.311.2.1.11";
	constexpr ch8 gc_OID_OpusInfo[] = "1.3.6.1.4.1.311.2.1.12";
	constexpr ch8 gc_OID_IndividualCodeSigning[] = "1.3.6.1.4.1.311.2.1.21";
	constexpr ch8 gc_OID_Timestamp[] = "1.3.6.1.4.1.311.3.3.1";

	constexpr umint gc_MaxChain = 5;
	constexpr umint gc_TimestampAttempts = 3;

	template <auto t_fFree>
	struct TCOpenSSLDeleter
	{
		template <typename tf_CObject>
		void operator () (tf_CObject *_pObject) const;
	};

	template <auto t_fFree>
	template <typename tf_CObject>
	void TCOpenSSLDeleter<t_fFree>::operator () (tf_CObject *_pObject) const
	{
		t_fFree(_pObject);
	}

	using CCertificatePointer = std::unique_ptr<X509, TCOpenSSLDeleter<X509_free>>;
	using CKeyPointer = std::unique_ptr<EVP_PKEY, TCOpenSSLDeleter<EVP_PKEY_free>>;
	using CBIOPointer = std::unique_ptr<BIO, TCOpenSSLDeleter<BIO_free>>;

	CByteVector fg_SHA256(CByteVector const &_Data)
	{
		auto Digest = CHash_SHA256::fs_DigestFromData(_Data);
		return CByteVector(Digest.f_GetData(), Digest.mc_Size);
	}

	CCertificatePointer fg_ParseCertificate(CByteVector const &_Data)
	{
		uint8 const *pData = _Data.f_GetArray();
		CCertificatePointer pCertificate(d2i_X509(nullptr, &pData, long(_Data.f_GetLen())));
		if (!pCertificate)
			DMibError("Failed to parse a certificate");

		return pCertificate;
	}

	CByteVector fg_EncodeCertificate(X509 *_pCertificate)
	{
		uint8 *pData = nullptr;
		int nBytes = i2d_X509(_pCertificate, &pData);
		if (nBytes <= 0)
			DMibError("Failed to encode a certificate");

		CByteVector Data(pData, umint(nBytes));
		OPENSSL_free(pData);

		return Data;
	}

	CStr fg_CommonName(X509 *_pCertificate)
	{
		ch8 Name[256] = {};
		X509_NAME_get_text_by_NID(X509_get_subject_name(_pCertificate), NID_commonName, Name, sizeof(Name));
		return Name;
	}

	bool fg_IsSelfSigned(X509 *_pCertificate)
	{
		return X509_NAME_cmp(X509_get_subject_name(_pCertificate), X509_get_issuer_name(_pCertificate)) == 0;
	}

	bool fg_IsIssuer(X509 *_pIssuer, X509 *_pCertificate)
	{
		return X509_check_issued(_pIssuer, _pCertificate) == X509_V_OK && X509_verify(_pCertificate, X509_get0_pubkey(_pIssuer)) == 1;
	}

	TCVector<CByteVector> fg_ReadPEMCertificates(CStr const &_File)
	{
		auto Data = CFile::fs_ReadFile(_File);
		CBIOPointer pBIO(BIO_new_mem_buf(Data.f_GetArray(), Data.f_GetLen()));

		TCVector<CByteVector> Certificates;
		while (CCertificatePointer pCertificate{PEM_read_bio_X509(pBIO.get(), nullptr, nullptr, nullptr)})
			Certificates.f_Insert(fg_EncodeCertificate(pCertificate.get()));
		ERR_clear_error();

		if (Certificates.f_IsEmpty())
			DMibError("'{}' has no certificates in PEM format"_f << _File);

		return Certificates;
	}

	// Where a certificate says that the certificate of its issuer can be downloaded
	CStr fg_IssuerURL(X509 *_pCertificate)
	{
		std::unique_ptr<AUTHORITY_INFO_ACCESS, TCOpenSSLDeleter<AUTHORITY_INFO_ACCESS_free>> pAccess
			(
				static_cast<AUTHORITY_INFO_ACCESS *>(X509_get_ext_d2i(_pCertificate, NID_info_access, nullptr, nullptr))
			)
		;
		for (size_t iAccess = 0; pAccess && iAccess < sk_ACCESS_DESCRIPTION_num(pAccess.get()); ++iAccess)
		{
			auto *pDescription = sk_ACCESS_DESCRIPTION_value(pAccess.get(), iAccess);
			if (OBJ_obj2nid(pDescription->method) != NID_ad_ca_issuers || pDescription->location->type != GEN_URI)
				continue;

			auto *pURL = pDescription->location->d.uniformResourceIdentifier;
			return CStr(reinterpret_cast<ch8 const *>(ASN1_STRING_get0_data(pURL)), umint(ASN1_STRING_length(pURL)));
		}

		return {};
	}

	// The certificate to sign with, and what signs with its key
	struct CSigner
	{
		TCActor<CPKCS11TokenActor> m_Token; // Has the key, unless it is in m_pKey
		CKeyPointer m_pKey;
		TCVector<CByteVector> m_Chain;      // The certificate of the signer first, and without the root
		CStr m_Description;
		CStr m_DescriptionURL;
	};

	enum class EFileType
	{
		mc_Executable
		, mc_Cabinet
		, mc_Catalog
	};

	struct CSignedFile
	{
		CByteVector m_Data;
		CByteVector m_Content; // The contents of the element that is signed, without its tag and length
		CByteVector m_InnerContentInfo;
		CStr m_ContentType;
		EFileType m_Type = EFileType::mc_Executable;
	};

	EFileType fg_GetFileType(CByteVector const &_Data)
	{
		if (fg_IsExecutable(_Data))
			return EFileType::mc_Executable;
		if (_Data.f_GetLen() >= 4 && NMemory::fg_MemCmp(_Data.f_GetArray(), reinterpret_cast<uint8 const *>("MSCF"), 4) == 0)
			return EFileType::mc_Cabinet;
		if (_Data.f_GetLen() >= 1 && _Data[0] == 0x30)
			return EFileType::mc_Catalog;

		DMibError("Only executables, drivers, cabinets and catalogs can be signed");
	}

	// Make room in the header of a cabinet for where its signature is, and remove a signature that it has
	void fg_PrepareCabinet(CByteVector &o_Data)
	{
		CReadStream Source(o_Data);

		CCabinetHeader Header;
		Source >> Header;
		if (Header.m_Flags & ~CCabinetHeader::mc_FlagReserve)
			DMibError("Cabinets that are part of a set can't be signed");

		CCabinetReserve Reserve;
		if (Header.m_Flags & CCabinetHeader::mc_FlagReserve)
		{
			Source >> Reserve;
			if (Reserve.m_HeaderReserveSize != CCabinetReserve::mc_HeaderReserveSize || Reserve.m_FolderReserveSize || Reserve.m_BlockReserveSize)
				DMibError("The header of the cabinet is reserved for something else than a signature");

			if (Reserve.m_SignatureOffset)
			{
				if (Reserve.m_SignatureOffset > o_Data.f_GetLen() || o_Data.f_GetLen() - Reserve.m_SignatureOffset != Reserve.m_SignatureSize)
					DMibError("The signature of the cabinet isn't at its end");
				o_Data.f_SetLen(Reserve.m_SignatureOffset);
			}

			return;
		}

		if (Header.m_Size != o_Data.f_GetLen())
			DMibError("The size of the cabinet differs from the one in its header");

		Header.m_Size += CCabinetReserve::mc_Size;
		Header.m_FilesOffset += CCabinetReserve::mc_Size;
		Header.m_Flags |= CCabinetHeader::mc_FlagReserve;

		CWriteStream Destination;
		Destination << Header << Reserve;
		for (umint iFolder = 0; iFolder < Header.m_nFolders; ++iFolder)
		{
			CCabinetFolder Folder;
			Source >> Folder;
			Folder.m_BlocksOffset += CCabinetReserve::mc_Size;
			Destination << Folder;
		}
		umint Position = Source.f_GetPosition();
		Destination.f_FeedBytes(o_Data.f_GetArray() + Position, o_Data.f_GetLen() - Position);

		o_Data = Destination.f_MoveVector();
	}

	// Leaves out the checksum, the index in a set and where the signature is
	CHashedRanges fg_CabinetRanges(CByteVector const &_Data)
	{
		CHashedRanges Ranges;
		Ranges.m_Ranges.f_Insert({0, 4});
		Ranges.m_Ranges.f_Insert({8, 34});
		Ranges.m_Ranges.f_Insert({56, _Data.f_GetLen()});

		return Ranges;
	}

	void fg_CheckParse(int _Result)
	{
		if (!_Result)
			DMibError("The catalog isn't valid");
	}

	// The certificate trust list in a catalog, signed or not, as an element
	CByteVector fg_GetCatalogContent(CByteVector const &_Data)
	{
		CBS Data;
		CBS_init(&Data, _Data.f_GetArray(), _Data.f_GetLen());

		CBS ContentInfo;
		CBS OID;
		CBS Content;
		CBS SignedData;
		CBS DigestAlgorithms;
		CBS InnerContentInfo;
		CBS InnerOID;
		CBS InnerContent;
		CBS TrustList;
		uint64_t Version = 0;
		fg_CheckParse(CBS_get_asn1(&Data, &ContentInfo, CBS_ASN1_SEQUENCE));
		fg_CheckParse(CBS_get_asn1(&ContentInfo, &OID, CBS_ASN1_OBJECT));
		fg_CheckParse(CBS_get_asn1(&ContentInfo, &Content, gc_Constructed0));
		fg_CheckParse(CBS_get_asn1(&Content, &SignedData, CBS_ASN1_SEQUENCE));
		fg_CheckParse(CBS_get_asn1_uint64(&SignedData, &Version));
		fg_CheckParse(CBS_get_asn1(&SignedData, &DigestAlgorithms, CBS_ASN1_SET));
		fg_CheckParse(CBS_get_asn1(&SignedData, &InnerContentInfo, CBS_ASN1_SEQUENCE));
		fg_CheckParse(CBS_get_asn1(&InnerContentInfo, &InnerOID, CBS_ASN1_OBJECT));

		auto Expected = fg_Encode
			(
				[](CBB *_pOID)
				{
					fg_Check(CBB_add_asn1_oid_from_text(_pOID, gc_OID_CertificateTrustList, NStr::fg_StrLen(gc_OID_CertificateTrustList)));
				}
			)
		;
		fg_CheckParse(CBS_mem_equal(&InnerOID, Expected.f_GetArray(), Expected.f_GetLen()));
		fg_CheckParse(CBS_get_asn1(&InnerContentInfo, &InnerContent, gc_Constructed0));
		fg_CheckParse(CBS_get_asn1_element(&InnerContent, &TrustList, CBS_ASN1_SEQUENCE));

		return CByteVector(CBS_data(&TrustList), CBS_len(&TrustList));
	}

	CSignedFile fg_PrepareFile(CStr const &_File)
	{
		CSignedFile File;
		File.m_Data = CFile::fs_ReadFile(_File);
		File.m_Type = fg_GetFileType(File.m_Data);

		CByteVector Content;
		if (File.m_Type == EFileType::mc_Catalog)
		{
			File.m_ContentType = gc_OID_CertificateTrustList;
			Content = fg_GetCatalogContent(File.m_Data);
		}
		else
		{
			bool bExecutable = File.m_Type == EFileType::mc_Executable;
			CByteVector Digest;
			if (bExecutable)
			{
				auto Ranges = CHashedRanges::fs_Executable(File.m_Data);
				Digest = Ranges.f_Digest<CHash_SHA256>(File.m_Data);

				// Without a signature that it has
				CExecutableLayout Layout(File.m_Data);
				CWriteStream Stream(fg_Move(File.m_Data));
				Stream.f_SetPosition(Layout.m_SecurityDirectory);
				Stream << uint32(0) << uint32(0);
				Stream.f_SetLength(Layout.m_End);
				Stream.f_SetPosition(Layout.m_End); // f_SetLength makes room from the position on
				Stream.f_SetLength(Layout.m_End + Ranges.m_nPadding);
				File.m_Data = Stream.f_MoveVector();
			}
			else
			{
				fg_PrepareCabinet(File.m_Data);
				Digest = fg_CabinetRanges(File.m_Data).f_Digest<CHash_SHA256>(File.m_Data);
			}

			File.m_ContentType = gc_OID_IndirectData;
			Content = fg_Encode
				(
					[&](CBB *_pContent)
					{
						fg_AddIndirectData(_pContent, bExecutable, Digest, EIndirectDataUse::mc_Signature);
					}
				)
			;
		}

		File.m_InnerContentInfo = fg_Encode
			(
				[&](CBB *_pParent)
				{
					fg_AddElement
						(
							_pParent
							, CBS_ASN1_SEQUENCE
							, [&](CBB *_pContentInfo)
							{
								fg_AddOID(_pContentInfo, File.m_ContentType);
								fg_AddElement
									(
										_pContentInfo
										, gc_Constructed0
										, [&](CBB *_pContent)
										{
											fg_AddBytes(_pContent, Content);
										}
									)
								;
							}
						)
					;
				}
			)
		;

		CBS Element;
		CBS Inner;
		CBS_init(&Element, Content.f_GetArray(), Content.f_GetLen());
		fg_CheckParse(CBS_get_asn1(&Element, &Inner, CBS_ASN1_SEQUENCE));
		File.m_Content = CByteVector(CBS_data(&Inner), CBS_len(&Inner));

		return File;
	}

	// The attributes that the signature covers. They are signed as a set, but are in the signature with the tag [0].
	CByteVector fg_EncodeSignedAttributes(CSignedFile const &_File, CSigner const &_Signer, CBS_ASN1_TAG _Tag)
	{
		return fg_Encode
			(
				[&](CBB *_pParent)
				{
					fg_AddSetOf
						(
							_pParent
							, _Tag
							, [&](CBB *_pAttributes)
							{
								fg_AddAttribute
									(
										_pAttributes
										, gc_OID_ContentType
										, [&](CBB *_pValue)
										{
											fg_AddOID(_pValue, _File.m_ContentType);
										}
									)
								;
								fg_AddAttribute
									(
										_pAttributes
										, gc_OID_StatementType
										, [&](CBB *_pValue)
										{
											fg_AddElement
												(
													_pValue
													, CBS_ASN1_SEQUENCE
													, [](CBB *_pStatement)
													{
														fg_AddOID(_pStatement, gc_OID_IndividualCodeSigning);
													}
												)
											;
										}
									)
								;
								fg_AddAttribute
									(
										_pAttributes
										, gc_OID_MessageDigest
										, [&](CBB *_pValue)
										{
											fg_AddOctets(_pValue, fg_SHA256(_File.m_Content));
										}
									)
								;
								fg_AddAttribute
									(
										_pAttributes
										, gc_OID_OpusInfo
										, [&](CBB *_pValue)
										{
											fg_AddElement
												(
													_pValue
													, CBS_ASN1_SEQUENCE
													, [&](CBB *_pOpusInfo)
													{
														if (_Signer.m_Description)
														{
															fg_AddElement
																(
																	_pOpusInfo
																	, gc_Constructed0
																	, [&](CBB *_pName)
																	{
																		fg_AddUTF16BigEndian(_pName, CBS_ASN1_CONTEXT_SPECIFIC | 0, _Signer.m_Description);
																	}
																)
															;
														}
														if (_Signer.m_DescriptionURL)
														{
															fg_AddElement
																(
																	_pOpusInfo
																	, gc_Constructed1
																	, [&](CBB *_pLink)
																	{
																		auto &URL = _Signer.m_DescriptionURL;
																		CByteVector Data(reinterpret_cast<uint8 const *>(URL.f_GetStr()), URL.f_GetLen());
																		fg_AddElement
																			(
																				_pLink
																				, CBS_ASN1_CONTEXT_SPECIFIC | 0
																				, [&](CBB *_pURL)
																				{
																					fg_AddBytes(_pURL, Data);
																				}
																			)
																		;
																	}
																)
															;
														}
													}
												)
											;
										}
									)
								;
							}
						)
					;
				}
			)
		;
	}

	CByteVector fg_EncodeSignature(CSignedFile const &_File, CSigner const &_Signer, CByteVector const &_Signature, CByteVector const &_Timestamp)
	{
		auto pCertificate = fg_ParseCertificate(_Signer.m_Chain[0]);

		uint8 *pIssuer = nullptr;
		int nIssuer = i2d_X509_NAME(X509_get_issuer_name(pCertificate.get()), &pIssuer);
		uint8 *pSerial = nullptr;
		int nSerial = i2d_ASN1_INTEGER(X509_get0_serialNumber(pCertificate.get()), &pSerial);
		auto Cleanup = g_OnScopeExit / [&]
			{
				OPENSSL_free(pIssuer);
				OPENSSL_free(pSerial);
			}
		;
		if (nIssuer <= 0 || nSerial <= 0)
			DMibError("Failed to encode the issuer of the certificate");

		auto SignedAttributes = fg_EncodeSignedAttributes(_File, _Signer, gc_Constructed0);

		auto fAddSignerInfo = [&](CBB *_pSignerInfo)
			{
				fg_Check(CBB_add_asn1_uint64(_pSignerInfo, 1));
				fg_AddElement
					(
						_pSignerInfo
						, CBS_ASN1_SEQUENCE
						, [&](CBB *_pIssuerAndSerial)
						{
							fg_Check(CBB_add_bytes(_pIssuerAndSerial, pIssuer, size_t(nIssuer)));
							fg_Check(CBB_add_bytes(_pIssuerAndSerial, pSerial, size_t(nSerial)));
						}
					)
				;
				fg_AddAlgorithm(_pSignerInfo, gc_OID_SHA256);
				fg_AddBytes(_pSignerInfo, SignedAttributes);
				fg_AddAlgorithm(_pSignerInfo, gc_OID_RSA);
				fg_AddOctets(_pSignerInfo, _Signature);
				if (_Timestamp.f_IsEmpty())
					return;

				fg_AddElement
					(
						_pSignerInfo
						, gc_Constructed1
						, [&](CBB *_pUnsignedAttributes)
						{
							fg_AddAttribute
								(
									_pUnsignedAttributes
									, gc_OID_Timestamp
									, [&](CBB *_pValue)
									{
										fg_AddBytes(_pValue, _Timestamp);
									}
								)
							;
						}
					)
				;
			}
		;
		auto fAddSignedData = [&](CBB *_pSignedData)
			{
				fg_Check(CBB_add_asn1_uint64(_pSignedData, 1));
				fg_AddElement
					(
						_pSignedData
						, CBS_ASN1_SET
						, [](CBB *_pDigestAlgorithms)
						{
							fg_AddAlgorithm(_pDigestAlgorithms, gc_OID_SHA256);
						}
					)
				;
				fg_AddBytes(_pSignedData, _File.m_InnerContentInfo);
				fg_AddElement
					(
						_pSignedData
						, gc_Constructed0
						, [&](CBB *_pCertificates)
						{
							for (auto &Certificate : _Signer.m_Chain)
								fg_AddBytes(_pCertificates, Certificate);
						}
					)
				;
				fg_AddElement
					(
						_pSignedData
						, CBS_ASN1_SET
						, [&](CBB *_pSignerInfos)
						{
							fg_AddElement(_pSignerInfos, CBS_ASN1_SEQUENCE, fAddSignerInfo);
						}
					)
				;
			}
		;

		return fg_Encode
			(
				[&](CBB *_pParent)
				{
					fg_AddElement
						(
							_pParent
							, CBS_ASN1_SEQUENCE
							, [&](CBB *_pContentInfo)
							{
								fg_AddOID(_pContentInfo, gc_OID_SignedData);
								fg_AddElement
									(
										_pContentInfo
										, gc_Constructed0
										, [&](CBB *_pContent)
										{
											fg_AddElement(_pContent, CBS_ASN1_SEQUENCE, fAddSignedData);
										}
									)
								;
							}
						)
					;
				}
			)
		;
	}

	// The checksum in the header has to be zero, and the size even, as that of a signed executable is
	uint32 fg_ExecutableCheckSum(CByteVector const &_Data)
	{
		CReadStream Stream(_Data);
		uint64 Sum = 0;
		while (!Stream.f_IsAtEndOfStream())
		{
			uint16 Value = 0;
			Stream >> Value;
			Sum += Value;
		}
		while (Sum >> 16)
			Sum = (Sum & 0xFFFF) + (Sum >> 16);

		return uint32(Sum + _Data.f_GetLen());
	}

	CByteVector fg_AddSignature(CSignedFile const &_File, CByteVector const &_Signature)
	{
		if (_File.m_Type == EFileType::mc_Catalog)
			return _Signature;

		CWriteStream Stream(_File.m_Data);
		CByteVector Signature = _Signature;
		umint HeaderSize = _File.m_Type == EFileType::mc_Executable ? 8 : 0;
		while ((Signature.f_GetLen() + HeaderSize) % 8)
			Signature.f_Insert(uint8(0));

		umint Position = _File.m_Data.f_GetLen();
		if (Position + Signature.f_GetLen() + HeaderSize > 0xFFFF'FFFF)
			DMibError("The file is too large to sign");

		if (_File.m_Type == EFileType::mc_Cabinet)
		{
			CCabinetReserve Reserve;
			Reserve.m_SignatureOffset = uint32(Position);
			Reserve.m_SignatureSize = uint32(Signature.f_GetLen());
			Stream.f_SetPosition(CCabinetHeader::mc_Size);
			Stream << Reserve;
			Stream.f_SetPosition(Position);
			Stream.f_FeedBytes(Signature.f_GetArray(), Signature.f_GetLen());

			return Stream.f_MoveVector();
		}

		CExecutableLayout Layout(_File.m_Data);
		uint32 nSignatureBytes = uint32(Signature.f_GetLen() + HeaderSize);
		Stream.f_SetPosition(Layout.m_SecurityDirectory);
		Stream << uint32(Position) << nSignatureBytes;
		Stream.f_SetPosition(Layout.m_CheckSum);
		Stream << uint32(0);
		Stream.f_SetPosition(Position);
		Stream << nSignatureBytes;
		Stream << uint16(0x0200); // Revision
		Stream << uint16(2); // PKCS #7 signed data
		Stream.f_FeedBytes(Signature.f_GetArray(), Signature.f_GetLen());

		uint32 CheckSum = fg_ExecutableCheckSum(Stream.f_GetVector());
		Stream.f_SetPosition(Layout.m_CheckSum);
		Stream << CheckSum;

		return Stream.f_MoveVector();
	}

	// A signature that the certificate doesn't verify would only show on Windows
	void fg_VerifySignature(CSigner const &_Signer, CByteVector const &_Digest, CByteVector const &_Signature)
	{
		auto pCertificate = fg_ParseCertificate(_Signer.m_Chain[0]);
		auto *pRSA = EVP_PKEY_get0_RSA(X509_get0_pubkey(pCertificate.get()));
		if (!pRSA)
			DMibError("Only certificates with RSA keys are supported");

		if (RSA_verify(NID_sha256, _Digest.f_GetArray(), _Digest.f_GetLen(), _Signature.f_GetArray(), _Signature.f_GetLen(), pRSA) != 1)
		{
			ERR_clear_error();
			DMibError("The key doesn't belong to the certificate '{}'"_f << fg_CommonName(pCertificate.get()));
		}
	}

	CByteVector fg_EncodeTimestampRequest(CByteVector const &_Digest, CByteVector const &_Nonce)
	{
		return fg_Encode
			(
				[&](CBB *_pParent)
				{
					fg_AddElement
						(
							_pParent
							, CBS_ASN1_SEQUENCE
							, [&](CBB *_pRequest)
							{
								fg_Check(CBB_add_asn1_uint64(_pRequest, 1));
								fg_AddElement
									(
										_pRequest
										, CBS_ASN1_SEQUENCE
										, [&](CBB *_pImprint)
										{
											fg_AddAlgorithm(_pImprint, gc_OID_SHA256);
											fg_AddOctets(_pImprint, _Digest);
										}
									)
								;
								fg_AddElement
									(
										_pRequest
										, CBS_ASN1_INTEGER
										, [&](CBB *_pNonce)
										{
											fg_AddBytes(_pNonce, _Nonce);
										}
									)
								;
								fg_Check(CBB_add_asn1_bool(_pRequest, 1)); // Include the certificates
							}
						)
					;
				}
			)
		;
	}

	void fg_CheckTimestamp(int _Result)
	{
		if (!_Result)
			DMibError("The reply of the timestamp server isn't valid");
	}

	// The token in a reply, once it is known to be for this request. Its own signature is left to who verifies the file.
	CByteVector fg_ParseTimestampReply(CByteVector const &_Reply, CByteVector const &_Digest, CByteVector const &_Nonce)
	{
		CBS Reply;
		CBS_init(&Reply, _Reply.f_GetArray(), _Reply.f_GetLen());

		CBS Response;
		CBS Status;
		uint64_t StatusCode = 0;
		fg_CheckTimestamp(CBS_get_asn1(&Reply, &Response, CBS_ASN1_SEQUENCE));
		fg_CheckTimestamp(CBS_get_asn1(&Response, &Status, CBS_ASN1_SEQUENCE));
		fg_CheckTimestamp(CBS_get_asn1_uint64(&Status, &StatusCode));
		if (StatusCode > 1)
			DMibError("The timestamp server refused the request with status {}"_f << uint64(StatusCode));

		CBS Token;
		fg_CheckTimestamp(CBS_get_asn1_element(&Response, &Token, CBS_ASN1_SEQUENCE));
		CByteVector Result(CBS_data(&Token), CBS_len(&Token));

		CBS ContentInfo;
		CBS OID;
		CBS Content;
		CBS SignedData;
		CBS DigestAlgorithms;
		CBS InnerContentInfo;
		CBS InnerContent;
		CBS Info;
		CBS Fields;
		CBS Imprint;
		CBS Algorithm;
		CBS Digest;
		uint64_t Version = 0;
		fg_CheckTimestamp(CBS_get_asn1(&Token, &ContentInfo, CBS_ASN1_SEQUENCE));
		fg_CheckTimestamp(CBS_get_asn1(&ContentInfo, &OID, CBS_ASN1_OBJECT));
		fg_CheckTimestamp(CBS_get_asn1(&ContentInfo, &Content, gc_Constructed0));
		fg_CheckTimestamp(CBS_get_asn1(&Content, &SignedData, CBS_ASN1_SEQUENCE));
		fg_CheckTimestamp(CBS_get_asn1_uint64(&SignedData, &Version));
		fg_CheckTimestamp(CBS_get_asn1(&SignedData, &DigestAlgorithms, CBS_ASN1_SET));
		fg_CheckTimestamp(CBS_get_asn1(&SignedData, &InnerContentInfo, CBS_ASN1_SEQUENCE));
		fg_CheckTimestamp(CBS_get_asn1(&InnerContentInfo, &OID, CBS_ASN1_OBJECT));
		fg_CheckTimestamp(CBS_get_asn1(&InnerContentInfo, &InnerContent, gc_Constructed0));
		fg_CheckTimestamp(CBS_get_asn1(&InnerContent, &Info, CBS_ASN1_OCTETSTRING));
		fg_CheckTimestamp(CBS_get_asn1(&Info, &Fields, CBS_ASN1_SEQUENCE));
		fg_CheckTimestamp(CBS_get_asn1_uint64(&Fields, &Version));
		fg_CheckTimestamp(CBS_get_asn1(&Fields, &OID, CBS_ASN1_OBJECT));
		fg_CheckTimestamp(CBS_get_asn1(&Fields, &Imprint, CBS_ASN1_SEQUENCE));
		fg_CheckTimestamp(CBS_get_asn1(&Imprint, &Algorithm, CBS_ASN1_SEQUENCE));
		fg_CheckTimestamp(CBS_get_asn1(&Imprint, &Digest, CBS_ASN1_OCTETSTRING));
		if (!CBS_mem_equal(&Digest, _Digest.f_GetArray(), _Digest.f_GetLen()))
			DMibError("The timestamp is for something else than the signature");

		bool bNonce = false;
		CBS_ASN1_TAG Tag = 0;
		CBS Field;
		while (CBS_len(&Fields) && CBS_get_any_asn1(&Fields, &Field, &Tag))
			bNonce = bNonce || (Tag == CBS_ASN1_INTEGER && CBS_mem_equal(&Field, _Nonce.f_GetArray(), _Nonce.f_GetLen()));
		if (!bNonce)
			DMibError("The timestamp isn't a reply to this request");

		return Result;
	}

	TCFuture<CByteVector> fg_GetTimestamp(TCActor<CHttpClientActor> _HttpClient, CStr _URL, CByteVector _Signature)
	{
		co_await ECoroutineFlag_CaptureExceptions;

		// A positive number without leading zeroes, so that it comes back with the same bytes
		CByteVector Nonce;
		Nonce.f_SetLen(8);
		RAND_bytes(Nonce.f_GetArray(), Nonce.f_GetLen());
		Nonce[0] = (Nonce[0] & 0x3F) | 0x40;

		auto Digest = fg_SHA256(_Signature);

		CHttpClientActor::CRequest Request;
		Request.m_URL = _URL;
		Request.m_Method = CHttpClientActor::EMethod_POST;
		Request.m_Headers["Content-Type"] = "application/timestamp-query";
		Request.m_Headers["Accept"] = "application/timestamp-reply";
		Request.m_SendData = fg_EncodeTimestampRequest(Digest, Nonce);

		TCSharedPointer<CByteVector> pReply = fg_Construct();
		Request.f_AsyncReceive().m_fWrite = g_ActorFunctor / [pReply](CByteVector _Data) -> TCFuture<void>
			{
				pReply->f_Insert(_Data);

				co_return {};
			}
		;

		auto Result = co_await (_HttpClient(&CHttpClientActor::f_SendRequest, fg_Move(Request)) % ("Failed to get a timestamp from '{}'"_f << _URL));
		if (Result.m_StatusCode != 200)
			co_return DMibErrorInstance("Failed to get a timestamp from '{}': {} {}"_f << _URL << Result.m_StatusCode << Result.m_StatusMessage);

		co_return fg_ParseTimestampReply(*pReply, Digest, Nonce);
	}

	TCFuture<CByteVector> fg_Download(TCActor<CHttpClientActor> _HttpClient, CStr _URL)
	{
		CHttpClientActor::CRequest Request;
		Request.m_URL = _URL;
		Request.m_bFollowRedirects = true;

		TCSharedPointer<CByteVector> pData = fg_Construct();
		Request.f_AsyncReceive().m_fWrite = g_ActorFunctor / [pData](CByteVector _Data) -> TCFuture<void>
			{
				pData->f_Insert(_Data);

				co_return {};
			}
		;

		auto Result = co_await (_HttpClient(&CHttpClientActor::f_SendRequest, fg_Move(Request)) % ("Failed to download '{}'"_f << _URL));
		if (Result.m_StatusCode != 200)
			co_return DMibErrorInstance("Failed to download '{}': {} {}"_f << _URL << Result.m_StatusCode << Result.m_StatusMessage);

		co_return fg_Move(*pData);
	}

	// The certificates from the signer's to the one below the root, which a signature has to include as Windows doesn't know them.
	// Those that aren't given are downloaded from where the certificates say.
	TCFuture<TCVector<CByteVector>> fg_GetChain(TCActor<CHttpClientActor> _HttpClient, CByteVector _Certificate, TCVector<CByteVector> _Known)
	{
		co_await ECoroutineFlag_CaptureExceptions;

		TCVector<CByteVector> Chain = {_Certificate};
		while (true)
		{
			auto pLast = fg_ParseCertificate(Chain.f_GetLast());
			if (fg_IsSelfSigned(pLast.get()))
				break;
			if (Chain.f_GetLen() > gc_MaxChain)
				co_return DMibErrorInstance("The certificate chain is too long");

			CByteVector Issuer;
			for (auto &Known : _Known)
			{
				if (fg_IsIssuer(fg_ParseCertificate(Known).get(), pLast.get()))
					Issuer = Known;
			}

			if (Issuer.f_IsEmpty())
			{
				CStr URL = fg_IssuerURL(pLast.get());

				// The certificate below the root may not say where the root is, which isn't needed
				if (!URL)
				{
					if (Chain.f_GetLen() > 1)
						break;
					co_return DMibErrorInstance("The certificate '{}' doesn't say where the one of its issuer is. Give it with --chain"_f << fg_CommonName(pLast.get()));
				}

				Issuer = co_await fg_Download(_HttpClient, URL);

				auto pCertificate = fg_ParseCertificate(Chain.f_GetLast());
				if (!fg_IsIssuer(fg_ParseCertificate(Issuer).get(), pCertificate.get()))
					co_return DMibErrorInstance("'{}' isn't the certificate of the issuer of '{}'"_f << URL << fg_CommonName(pCertificate.get()));
			}

			// The root is left out, as it has to be trusted already
			if (fg_IsSelfSigned(fg_ParseCertificate(Issuer).get()))
				break;

			Chain.f_Insert(fg_Move(Issuer));
		}

		co_return Chain;
	}

	bool fg_IsValidNow(X509 *_pCertificate)
	{
		return X509_cmp_current_time(X509_get0_notBefore(_pCertificate)) < 0 && X509_cmp_current_time(X509_get0_notAfter(_pCertificate)) > 0;
	}

	// The certificate to sign with among those of a token, which can also have the ones of its issuers and expired ones
	CByteVector fg_SelectCertificate(TCVector<CByteVector> const &_Certificates, CStr const &_Name)
	{
		CByteVector Selected;
		CStr SelectedName;
		int64_t SelectedEnd = 0;
		CStr Names;
		umint nFound = 0;
		for (auto &Certificate : _Certificates)
		{
			auto pCertificate = fg_ParseCertificate(Certificate);
			if (X509_check_ca(pCertificate.get()) || !fg_IsValidNow(pCertificate.get()))
				continue;

			CStr Name = fg_CommonName(pCertificate.get());
			fg_AddStrSep(Names, "'{}'"_f << Name, ", ");
			if (_Name && Name != _Name)
				continue;

			// A certificate and its renewal have the same name, and are both valid for a while
			int64_t End = 0;
			ASN1_TIME_to_posix(X509_get0_notAfter(pCertificate.get()), &End);
			if (Name != SelectedName)
				++nFound;
			else if (End <= SelectedEnd)
				continue;

			Selected = Certificate;
			SelectedName = Name;
			SelectedEnd = End;
		}

		if (nFound == 0)
			DMibError("The token doesn't have the certificate, or it isn't valid now. Valid certificates: {}"_f << (Names ? Names : CStr("none")));
		if (nFound > 1)
			DMibError("The token has several certificates, so select one with --certificate-name: {}"_f << Names);

		return Selected;
	}

	struct CSignOptions
	{
		TCVector<CStr> m_Files;
		CStr m_TimestampURL; // Empty for no timestamp
	};

	CKeyPointer fg_ReadKey(CStr const &_File)
	{
		auto Data = CFile::fs_ReadFile(_File);
		CBIOPointer pBIO(BIO_new_mem_buf(Data.f_GetArray(), Data.f_GetLen()));
		CKeyPointer pKey(PEM_read_bio_PrivateKey(pBIO.get(), nullptr, nullptr, const_cast<ch8 *>("")));
		if (!pKey || !EVP_PKEY_get0_RSA(pKey.get()))
		{
			ERR_clear_error();
			DMibError("'{}' has no unencrypted RSA key in PEM format"_f << _File);
		}

		return pKey;
	}

	TCFuture<CByteVector> fg_Sign(TCSharedPointer<CSigner> _pSigner, CByteVector _Digest)
	{
		co_await ECoroutineFlag_CaptureExceptions;

		CByteVector Signature;
		if (_pSigner->m_Token)
			Signature = co_await _pSigner->m_Token(&CPKCS11TokenActor::f_SignSHA256, _Digest);
		else
		{
			auto *pRSA = EVP_PKEY_get0_RSA(_pSigner->m_pKey.get());
			Signature.f_SetLen(RSA_size(pRSA));
			unsigned nBytes = 0;
			if (RSA_sign(NID_sha256, _Digest.f_GetArray(), _Digest.f_GetLen(), Signature.f_GetArray(), &nBytes, pRSA) != 1)
				DMibError("Failed to sign with the key");
			Signature.f_SetLen(nBytes);
		}

		fg_VerifySignature(*_pSigner, _Digest, Signature);

		co_return Signature;
	}

	// Logs in to the token and selects the key of the certificate to sign with, which is the first of the returned ones
	TCFuture<TCVector<CByteVector>> fg_OpenToken(TCActor<CPKCS11TokenActor> _Token, CStr _CertificateName, TCSharedPointer<CCommandLineControl> _pCommandLine)
	{
		co_await ECoroutineFlag_CaptureExceptions;

		auto Login = co_await _Token(&CPKCS11TokenActor::f_Open);

		CStrSecure PIN;
		if (Login == CPKCS11TokenActor::ELogin::mc_PIN)
		{
			// A prompt doesn't return when its input ends, so there has to be someone to answer it
			if (!NSys::fg_ConsoleInputIsTerminal())
				co_return DMibErrorInstance("The token needs a PIN, which has to be entered in a terminal");

			NProcess::CStdInReaderPromptParams Prompt;
			Prompt.m_Prompt = "PIN of the token: ";
			Prompt.m_bPassword = true;
			PIN = co_await _pCommandLine->f_ReadPrompt(Prompt);
		}
		if (Login != CPKCS11TokenActor::ELogin::mc_NotNeeded)
			co_await _Token(&CPKCS11TokenActor::f_Login, PIN);

		auto Certificates = co_await _Token(&CPKCS11TokenActor::f_GetCertificates);
		auto Certificate = fg_SelectCertificate(Certificates, _CertificateName);
		co_await _Token(&CPKCS11TokenActor::f_SelectKey, Certificate);

		Certificates.f_InsertFirst(Certificate);

		co_return Certificates;
	}

	TCFuture<void> fg_SignFiles(TCActor<CHttpClientActor> _HttpClient, TCSharedPointer<CSigner> _pSigner, CSignOptions _Options, TCSharedPointer<CCommandLineControl> _pCommandLine)
	{
		co_await ECoroutineFlag_CaptureExceptions;

		for (auto &FileName : _Options.m_Files)
		{
			struct CPrepared
			{
				CSignedFile m_File;
				CByteVector m_Digest;
			};

			auto Prepared = co_await
				(
					g_Dispatch(fg_BlockingActor()) / [_pSigner, FileName]() -> CPrepared
					{
						CPrepared Prepared;
						Prepared.m_File = fg_PrepareFile(FileName);

						Prepared.m_Digest = fg_SHA256(fg_EncodeSignedAttributes(Prepared.m_File, *_pSigner, CBS_ASN1_SET));

						return Prepared;
					}
					% ("Failed to sign '{}'"_f << FileName)
				)
			;
			auto Signature = co_await (fg_Sign(_pSigner, Prepared.m_Digest) % ("Failed to sign '{}'"_f << FileName));

			CByteVector Timestamp;
			for (umint iAttempt = 1; _Options.m_TimestampURL; ++iAttempt)
			{
				auto Result = co_await fg_GetTimestamp(_HttpClient, _Options.m_TimestampURL, Signature).f_Wrap();
				if (Result)
				{
					Timestamp = fg_Move(*Result);
					break;
				}
				if (iAttempt == gc_TimestampAttempts)
					co_return Result.f_GetException();

				co_await fg_Timeout(fp64(iAttempt));
			}

			co_await
				(
					g_Dispatch(fg_BlockingActor())
					/ [_pSigner, FileName, Prepared, Signature, Timestamp]()
					{
						auto Data = fg_AddSignature(Prepared.m_File, fg_EncodeSignature(Prepared.m_File, *_pSigner, Signature, Timestamp));
						fg_WriteFile(FileName, Data);
					}
					% ("Failed to write '{}'"_f << FileName)
				)
			;

			*_pCommandLine += "Signed {}\n"_f << FileName;
		}

		co_return {};
	}
}

struct CTool_SignWindows : public CDistributedTool, public CAllowUnsafeThis
{
	void f_Register
		(
			TCActor<CDistributedToolAppActor> const &_ToolActor
			, CDistributedAppCommandLineSpecification::CSection &o_ToolsSection
			, CDistributedAppCommandLineSpecification &o_CommandLine
			, NStr::CStr const &_ClassName
		)
	;
};

void CTool_SignWindows::f_Register
	(
		TCActor<CDistributedToolAppActor> const &_ToolActor
		, CDistributedAppCommandLineSpecification::CSection &o_ToolsSection
		, CDistributedAppCommandLineSpecification &o_CommandLine
		, NStr::CStr const &_ClassName
	)
{
	if (fg_IsMalterlib())
		return;

	o_ToolsSection.f_RegisterCommand
		(
			{
				"Names"_o= _o["SignWindows"]
				, "Description"_o= "Sign Windows executables, drivers, catalogs and cabinets with Authenticode, on any platform.\n"
				"Signs with SHA-256, with a key on a token through the PKCS #11 library of its vendor, as for Certum SimplySign, or with a key in a"
				" file. A signature that a file already has is replaced.\n"
				, "Category"_o= "Build"
				, "Options"_o=
				{
					"PKCS11Library?"_o=
					{
						"Names"_o= _o["--pkcs11-library"]
						, "Default"_o= ""
						, "Description"_o= "The PKCS #11 library of the token to sign with.\n"
						"For SimplySign on macOS: /usr/local/lib/libSimplySignPKCS.dylib\n"
					}
					, "CertificateName?"_o=
					{
						"Names"_o= _o["--certificate-name"]
						, "Default"_o= ""
						, "Description"_o= "The common name of the certificate to sign with. Only needed when the token has several.\n"
					}
					, "Key?"_o=
					{
						"Names"_o= _o["--key"]
						, "Default"_o= ""
						, "Description"_o= "Sign with the RSA key in this unencrypted PEM file instead of a token, as for test signing.\n"
					}
					, "Certificate?"_o=
					{
						"Names"_o= _o["--certificate"]
						, "Default"_o= ""
						, "Description"_o= "The PEM file with the certificate of --key.\n"
					}
					, "Chain?"_o=
					{
						"Names"_o= _o["--chain"]
						, "Default"_o= ""
						, "Description"_o= "A PEM file with the certificates of the issuers. Those that aren't given are downloaded.\n"
					}
					, "TimestampURL?"_o=
					{
						"Names"_o= _o["--timestamp-url"]
						, "Default"_o= "http://time.certum.pl"
						, "Description"_o= "The RFC 3161 timestamp server. A signature without a timestamp is only valid as long as the certificate.\n"
					}
					, "Timestamp?"_o=
					{
						"Names"_o= _o["--timestamp"]
						, "Default"_o= true
						, "Description"_o= "Add a timestamp to the signatures.\n"
					}
					, "Description?"_o=
					{
						"Names"_o= _o["--description"]
						, "Default"_o= ""
						, "Description"_o= "The name of the program, which Windows shows when it asks for permission to run it.\n"
					}
					, "DescriptionURL?"_o=
					{
						"Names"_o= _o["--description-url"]
						, "Default"_o= ""
						, "Description"_o= "The address of a page about the program.\n"
					}
				}
				, "Parameters"_o=
				{
					"Files..."_o=
					{
						"Type"_o= _o[""]
						, "Description"_o= "The files to sign."
					}
				}
			}
			, [](NEncoding::CEJsonSorted const _Params, TCSharedPointer<CCommandLineControl> _pCommandLine) -> TCFuture<uint32>
			{
				co_await ECoroutineFlag_CaptureExceptions;

				CStr Library = _Params["PKCS11Library"].f_String();
				CStr CertificateName = _Params["CertificateName"].f_String();
				CStr KeyFile = _Params["Key"].f_String();
				CStr CertificateFile = _Params["Certificate"].f_String();
				if (Library.f_IsEmpty() == KeyFile.f_IsEmpty())
					co_return DMibErrorInstance("Specify what to sign with: either --pkcs11-library or --key");
				if (KeyFile.f_IsEmpty() != CertificateFile.f_IsEmpty())
					co_return DMibErrorInstance("Specify --key and --certificate together");

				CSignOptions Options;
				Options.m_Files = _Params["Files"].f_StringArray();
				if (_Params["Timestamp"].f_Boolean())
				{
					Options.m_TimestampURL = _Params["TimestampURL"].f_String();
					if (!Options.m_TimestampURL)
						co_return DMibErrorInstance("The timestamp server is empty. Use --no-timestamp to sign without one");
				}

				TCSharedPointer<CSigner> pSigner = fg_Construct();
				pSigner->m_Description = _Params["Description"].f_String();
				pSigner->m_DescriptionURL = _Params["DescriptionURL"].f_String();

				TCActor<CPKCS11TokenActor> Token;
				auto DestroyToken = co_await fg_AsyncDestroy
					(
						[&Token]() -> TCFuture<void>
						{
							if (auto ToDestroy = fg_Move(Token))
								co_await fg_Move(ToDestroy).f_Destroy();

							co_return {};
						}
					)
				;

				TCVector<CByteVector> Known; // The certificate to sign with first
				if (Library)
				{
					Token = fg_Construct(fg_Construct(Library), "PKCS #11 token");
					pSigner->m_Token = Token;
					Known = co_await fg_OpenToken(Token, CertificateName, _pCommandLine);
				}

				Known.f_Insert
					(
						co_await
						(
							g_Dispatch(fg_BlockingActor()) / [pSigner, KeyFile, CertificateFile, ChainFile = _Params["Chain"].f_String()]() -> TCVector<CByteVector>
							{
								TCVector<CByteVector> Certificates;
								if (KeyFile)
								{
									Certificates = fg_ReadPEMCertificates(CertificateFile);
									if (auto pCertificate = fg_ParseCertificate(Certificates[0]); !fg_IsValidNow(pCertificate.get()))
										DMibError("The certificate '{}' has expired or isn't valid yet"_f << fg_CommonName(pCertificate.get()));

									pSigner->m_pKey = fg_ReadKey(KeyFile);
								}
								if (ChainFile)
									Certificates.f_Insert(fg_ReadPEMCertificates(ChainFile));

								return Certificates;
							}
						)
					)
				;

				TCActor<CHttpClientActor> HttpClient = fg_Construct(CHttpClientActor::CCertificateConfig{}, 30.0);
				auto DestroyHttpClient = co_await fg_AsyncDestroy(HttpClient);

				pSigner->m_Chain = co_await fg_GetChain(HttpClient, Known[0], Known);
				co_await fg_SignFiles(HttpClient, pSigner, Options, _pCommandLine);

				co_return 0u;
			}
		)
	;
}

DMibRuntimeClass(NMib::NConcurrency::CDistributedTool, CTool_SignWindows);
