// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The parts of a Windows driver package that Microsoft's tools only create on Windows. Neither command signs what it writes.

#include "Malterlib_Tool_App_MTool_Authenticode.h"

#include <Mib/Cryptography/Hashes/SHA>

#include <zlib.h>

using namespace NMib::NTool::NAuthenticode;

namespace
{
	constexpr ch8 gc_OID_CatalogList[] = "1.3.6.1.4.1.311.12.1.1";
	constexpr ch8 gc_OID_CatalogListMember2[] = "1.3.6.1.4.1.311.12.1.3";
	constexpr ch8 gc_OID_CatalogNameValue[] = "1.3.6.1.4.1.311.12.2.1";
	constexpr ch8 gc_OID_CatalogMemberInfo2[] = "1.3.6.1.4.1.311.12.2.3";

	constexpr uint32 gc_CatalogAttributeFlags = 0x10010001;

	void fg_AddNameValue(CBB *_pParent, CStr const &_Name, CStr const &_Value)
	{
		CWStr Name = _Name;
		CWStr Value = _Value;

		fg_AddElement
			(
				_pParent
				, CBS_ASN1_SEQUENCE
				, [&](CBB *_pNameValue)
				{
					fg_AddElement
						(
							_pNameValue
							, CBS_ASN1_BMPSTRING
							, [&](CBB *_pName)
							{
								for (umint iCharacter = 0; iCharacter < Name.f_GetLen(); ++iCharacter)
									fg_Check(CBB_add_u16(_pName, uint16(Name[iCharacter])));
							}
						)
					;
					fg_Check(CBB_add_asn1_uint64(_pNameValue, gc_CatalogAttributeFlags));
					fg_AddElement
						(
							_pNameValue
							, CBS_ASN1_OCTETSTRING
							, [&](CBB *_pValue)
							{
								for (umint iCharacter = 0; iCharacter < Value.f_GetLen(); ++iCharacter)
									fg_Check(CBB_add_u16le(_pValue, uint16(Value[iCharacter])));
								fg_Check(CBB_add_u16le(_pValue, 0));
							}
						)
					;
				}
			)
		;
	}

	CStr fg_HashKey(CByteVector const &_Digest)
	{
		CStr Key;
		for (uint8 Byte : _Digest)
			Key += "{nfh,sj2,sf0}"_f << Byte;

		return Key;
	}

	CByteVector fg_EncodeMember(CStr const &_FileName, bool _bExecutable, CByteVector const &_Digest, bool _bSHA256)
	{
		return fg_Encode
			(
				[&](CBB *_pMembers)
				{
					fg_AddElement
						(
							_pMembers
							, CBS_ASN1_SEQUENCE
							, [&](CBB *_pMember)
							{
								fg_AddOctets(_pMember, _Digest);

								CBB Attributes;
								fg_Check(CBB_add_asn1(_pMember, &Attributes, CBS_ASN1_SET));

								fg_AddAttribute
									(
										&Attributes
										, gc_OID_CatalogMemberInfo2
										, [&](CBB *_pValue)
										{
											fg_AddElement
												(
													_pValue
													, CBS_ASN1_CONTEXT_SPECIFIC | (_bExecutable ? 0 : 2)
													, [](CBB *_pElement)
													{
													}
												)
											;
										}
									)
								;
								fg_AddAttribute
									(
										&Attributes
										, gc_OID_CatalogNameValue
										, [](CBB *_pValue)
										{
											fg_AddNameValue(_pValue, "OSAttr", "2:10.0");
										}
									)
								;
								fg_AddAttribute
									(
										&Attributes
										, gc_OID_CatalogNameValue
										, [&](CBB *_pValue)
										{
											fg_AddNameValue(_pValue, "File", _FileName.f_LowerCase());
										}
									)
								;
								if (_bSHA256)
								{
									fg_AddAttribute
										(
											&Attributes
											, gc_OID_IndirectData
											, [&](CBB *_pValue)
											{
												fg_AddIndirectData(_pValue, _bExecutable, _Digest, EIndirectDataUse::mc_Catalog);
											}
										)
									;
								}

								// Sorts the attributes as DER requires
								fg_Check(CBB_flush_asn1_set_of(&Attributes));
								fg_Check(CBB_flush(_pMember));
							}
						)
					;
				}
			)
		;
	}

	CByteVector fg_EncodeCatalog(TCMap<CStr, CByteVector> const &_Members, TCVector<CStr> const &_Attributes, CStr const &_Time)
	{
		// Inf2Cat makes this up. Taking it from the members keeps catalogs of the same files the same.
		CHash_SHA256 IdentifierHash;
		for (auto &Member : _Members)
			IdentifierHash.f_AddData(Member.f_GetArray(), Member.f_GetLen());
		CByteVector Identifier(IdentifierHash.f_GetDigest().f_GetData(), 16);

		auto fAddTrustList = [&](CBB *_pTrustList)
			{
				fg_AddElement
					(
						_pTrustList
						, CBS_ASN1_SEQUENCE
						, [](CBB *_pUsage)
						{
							fg_AddOID(_pUsage, gc_OID_CatalogList);
						}
					)
				;
				fg_AddOctets(_pTrustList, Identifier);
				fg_AddElement
					(
						_pTrustList
						, CBS_ASN1_UTCTIME
						, [&](CBB *_pTime)
						{
							fg_Check(CBB_add_bytes(_pTime, reinterpret_cast<uint8 const *>(_Time.f_GetStr()), _Time.f_GetLen()));
						}
					)
				;
				fg_AddElement
					(
						_pTrustList
						, CBS_ASN1_SEQUENCE
						, [](CBB *_pAlgorithm)
						{
							fg_AddOID(_pAlgorithm, gc_OID_CatalogListMember2);
							fg_AddNull(_pAlgorithm);
						}
					)
				;
				fg_AddElement
					(
						_pTrustList
						, CBS_ASN1_SEQUENCE
						, [&](CBB *_pMembers)
						{
							for (auto &Member : _Members)
								fg_Check(CBB_add_bytes(_pMembers, Member.f_GetArray(), Member.f_GetLen()));
						}
					)
				;
				fg_AddElement
					(
						_pTrustList
						, gc_Constructed0
						, [&](CBB *_pExtensions)
						{
							fg_AddElement
								(
									_pExtensions
									, CBS_ASN1_SEQUENCE
									, [&](CBB *_pList)
									{
										for (umint iAttribute = 0; iAttribute + 1 < _Attributes.f_GetLen(); iAttribute += 2)
										{
											auto Value = fg_Encode
												(
													[&](CBB *_pValue)
													{
														fg_AddNameValue(_pValue, _Attributes[iAttribute], _Attributes[iAttribute + 1]);
													}
												)
											;
											fg_AddElement
												(
													_pList
													, CBS_ASN1_SEQUENCE
													, [&](CBB *_pExtension)
													{
														fg_AddOID(_pExtension, gc_OID_CatalogNameValue);
														fg_AddOctets(_pExtension, Value);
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
		;

		return fg_Encode
			(
				[&](CBB *_pCatalog)
				{
					fg_AddElement
						(
							_pCatalog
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
											fg_AddElement
												(
													_pContent
													, CBS_ASN1_SEQUENCE
													, [&](CBB *_pSignedData)
													{
														fg_Check(CBB_add_asn1_uint64(_pSignedData, 1));
														fg_AddElement
															(
																_pSignedData
																, CBS_ASN1_SET
																, [](CBB *_pDigestAlgorithms)
																{
																}
															)
														;
														fg_AddElement
															(
																_pSignedData
																, CBS_ASN1_SEQUENCE
																, [&](CBB *_pInnerContentInfo)
																{
																	fg_AddOID(_pInnerContentInfo, gc_OID_CertificateTrustList);
																	fg_AddElement
																		(
																			_pInnerContentInfo
																			, gc_Constructed0
																			, [&](CBB *_pInnerContent)
																			{
																				fg_AddElement(_pInnerContent, CBS_ASN1_SEQUENCE, fAddTrustList);
																			}
																		)
																	;
																}
															)
														;
														fg_AddElement
															(
																_pSignedData
																, CBS_ASN1_SET
																, [](CBB *_pSignerInfos)
																{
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
			)
		;
	}

	// Cabinets hold data in blocks of this size, each compressed with the ones before it in the folder as its dictionary
	constexpr umint gc_CabinetBlockSize = 32768;

	uint32 fg_CabinetCheckSum(CByteVector const &_Data, uint32 _Seed)
	{
		CReadStream Stream(_Data);
		uint32 CheckSum = _Seed;
		for (umint iValue = 0; iValue < _Data.f_GetLen() / 4; ++iValue)
		{
			uint32 Value = 0;
			Stream >> Value;
			CheckSum ^= Value;
		}

		// The last bytes are in the opposite order
		uint32 Last = 0;
		while (!Stream.f_IsAtEndOfStream())
		{
			uint8 Byte = 0;
			Stream >> Byte;
			Last = Last << 8 | Byte;
		}

		return CheckSum ^ Last;
	}

	CByteVector fg_CompressCabinetBlock(CByteVector const &_Data, umint _Start, umint _nBytes)
	{
		z_stream Stream{};
		if (deflateInit2(&Stream, Z_BEST_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 9, Z_DEFAULT_STRATEGY) != Z_OK)
			DMibError("Failed to initialize compression");

		auto Cleanup = g_OnScopeExit / [&]
			{
				deflateEnd(&Stream);
			}
		;

		umint nDictionary = fg_Min(_Start, gc_CabinetBlockSize);
		if (nDictionary && deflateSetDictionary(&Stream, _Data.f_GetArray() + _Start - nDictionary, uInt(nDictionary)) != Z_OK)
			DMibError("Failed to set the compression dictionary");

		CByteVector Output;
		Output.f_SetLen(2 + deflateBound(&Stream, uLong(_nBytes)));
		Output[0] = 'C';
		Output[1] = 'K';

		Stream.next_in = const_cast<Bytef *>(_Data.f_GetArray() + _Start);
		Stream.avail_in = uInt(_nBytes);
		Stream.next_out = Output.f_GetArray() + 2;
		Stream.avail_out = uInt(Output.f_GetLen() - 2);
		if (deflate(&Stream, Z_FINISH) != Z_STREAM_END)
			DMibError("Failed to compress");

		Output.f_SetLen(2 + Stream.total_out);

		return Output;
	}

	// Windows looks for the catalog that the INF names, so a package with another one can't be installed
	void fg_CheckCatalogName(CStr const &_INF, CStr const &_Architecture, CStr const &_Catalog)
	{
		TCMap<CStr, TCMap<CStr, CStr>> Sections;
		CStr Section;
		for (CStr Value : CFile::fs_ReadStringFromFile(_INF, true).f_LowerCase().f_SplitLine())
		{
			CStr Key = fg_GetStrSep(Value, "=").f_Trim();
			if (Key.f_StartsWith("["))
				Section = fg_GetStrSep(Key, "]") + "]";
			else
				Sections[Section][Key] = fg_GetStrSep(Value, ";").f_Trim().f_TrimLeft("\"").f_TrimRight("\"");
		}

		// The entry for the architecture comes before that for all of them
		CStr Name;
		for (CStr Key : {CStr(_Architecture == "x64" ? "catalogfile.ntamd64" : "catalogfile.ntarm64"), CStr("catalogfile.nt"), CStr("catalogfile")})
		{
			if (auto *pCatalog = Sections["[version]"].f_FindEqual(Key); pCatalog && !Name)
				Name = *pCatalog;
		}

		auto &Strings = Sections["[strings]"];
		for (auto &String : Strings)
			Name = Name.f_Replace("%" + Strings.fs_GetKey(String) + "%", String);

		if (Name != _Catalog.f_LowerCase())
			DMibError("'{}' names '{}' as its catalog and not '{}'"_f << _INF << Name << _Catalog);
	}

	void fg_CreateDriverCatalog(CStr const &_Output, CStr const &_Architecture, TCVector<CStr> const &_Files)
	{
		CStr OperatingSystem;
		if (_Architecture == "x64")
			OperatingSystem = "_v100_X64";
		else if (_Architecture == "arm64")
			OperatingSystem = "_v100_ARM64";
		else
			DMibError("The architecture has to be x64 or arm64, not '{}'"_f << _Architecture);

		if (_Files.f_IsEmpty())
			DMibError("Specify the files of the driver package");

		// Members are in the order of the bytes of their hashes, whatever their lengths, which the order of the strings is. A file has one
		// for SHA-1 and one for SHA-256.
		TCMap<CStr, CByteVector> Members;
		bool bHasINF = false;
		for (auto &File : _Files)
		{
			if (CFile::fs_GetExtension(File).f_LowerCase() == "inf")
			{
				fg_CheckCatalogName(File, _Architecture, CFile::fs_GetFile(_Output));
				bHasINF = true;
			}

			auto Data = CFile::fs_ReadFile(File);
			CStr FileName = CFile::fs_GetFile(File);
			bool bExecutable = fg_IsExecutable(Data);

			try
			{
				auto Ranges = bExecutable ? CHashedRanges::fs_Executable(Data) : CHashedRanges::fs_File(Data);
				auto SHA1 = Ranges.f_Digest<CHash_SHA1>(Data);
				auto SHA256 = Ranges.f_Digest<CHash_SHA256>(Data);
				Members[fg_HashKey(SHA1)] = fg_EncodeMember(FileName, bExecutable, SHA1, false);
				Members[fg_HashKey(SHA256)] = fg_EncodeMember(FileName, bExecutable, SHA256, true);
			}
			catch (CException const &_Exception)
			{
				DMibError("Failed to add '{}': {}"_f << File << _Exception);
			}
		}

		if (!bHasINF)
			DMibError("The INF of the driver package is missing");

		TCVector<CStr> Attributes = {"OS", OperatingSystem};

		auto Now = NTime::CTimeConvert(NTime::CTime::fs_NowUTC()).f_ExtractDateTime();
		CStr Time = "{sj2,sf0}{sj2,sf0}{sj2,sf0}{sj2,sf0}{sj2,sf0}{sj2,sf0}Z"_f << Now.m_Year % 100 << Now.m_Month << Now.m_DayOfMonth << Now.m_Hour << Now.m_Minute << Now.m_Second;

		fg_WriteFile(_Output, fg_EncodeCatalog(Members, Attributes, Time));
	}

	void fg_CreateCabinet(CStr const &_Output, CStr const &_Folder, TCVector<CStr> const &_Files)
	{
		CStr Folder = _Folder.f_ReplaceChar('/', '\\');

		if (_Files.f_IsEmpty())
			DMibError("Specify the files to add to the cabinet");
		if (_Files.f_GetLen() > 0xFFFF)
			DMibError("A cabinet can't have more than 65535 files");

		// The files are one after the other in the data of the only folder of the cabinet, which isn't the one in their names
		CByteVector Data;
		CWriteStream FileEntries;
		for (auto &File : _Files)
		{
			CStr Name = CFile::fs_GetFile(File);
			if (Folder)
				Name = Folder + "\\" + Name;
			if (Name.f_GetLen() > 255)
				DMibError("The name '{}' is too long for a cabinet"_f << Name);

			auto Contents = CFile::fs_ReadFile(File);
			if (Contents.f_GetLen() > 0x7FFF'8000 || Data.f_GetLen() > 0x7FFF'8000 - Contents.f_GetLen())
				DMibError("The files are too large for a cabinet");

			bool bUTF8 = false;
			for (umint iCharacter = 0; iCharacter < Name.f_GetLen(); ++iCharacter)
				bUTF8 = bUTF8 || uch8(Name[iCharacter]) >= 0x80;

			auto WriteTime = NTime::CTimeConvert(CFile::fs_GetWriteTime(File).f_ToLocal()).f_ExtractDateTime();
			uint16 Date = uint16((fg_Clamp(int64(WriteTime.m_Year), int64(1980), int64(2107)) - 1980) << 9 | WriteTime.m_Month << 5 | WriteTime.m_DayOfMonth);
			uint16 Time = uint16(WriteTime.m_Hour << 11 | WriteTime.m_Minute << 5 | WriteTime.m_Second / 2);

			FileEntries << uint32(Contents.f_GetLen());
			FileEntries << uint32(Data.f_GetLen());
			FileEntries << uint16(0); // Folder index
			FileEntries << Date;
			FileEntries << Time;
			FileEntries << uint16(0x20 | (bUTF8 ? 0x80 : 0)); // Archive, and whether the name is UTF-8
			FileEntries.f_FeedBytes(Name.f_GetStr(), Name.f_GetLen() + 1);

			Data.f_Insert(Contents);
		}

		CWriteStream Blocks;
		umint nBlocks = 0;
		for (umint Start = 0; Start < Data.f_GetLen(); Start += gc_CabinetBlockSize)
		{
			umint nBytes = fg_Min(Data.f_GetLen() - Start, gc_CabinetBlockSize);
			auto Compressed = fg_CompressCabinetBlock(Data, Start, nBytes);

			CWriteStream Sizes;
			Sizes << uint16(Compressed.f_GetLen()) << uint16(nBytes);

			Blocks << fg_CabinetCheckSum(Sizes.f_GetVector(), fg_CabinetCheckSum(Compressed, 0));
			Blocks.f_FeedBytes(Sizes.f_GetBufferConst(), Sizes.f_GetLength());
			Blocks.f_FeedBytes(Compressed.f_GetArray(), Compressed.f_GetLen());
			++nBlocks;
		}
		if (nBlocks > 0xFFFF)
			DMibError("The files are too large for a cabinet");

		CCabinetHeader Header;
		Header.m_FilesOffset = uint32(CCabinetHeader::mc_Size + CCabinetFolder::mc_Size);
		Header.m_nFiles = uint16(_Files.f_GetLen());

		CCabinetFolder CabinetFolder;
		CabinetFolder.m_BlocksOffset = uint32(Header.m_FilesOffset + FileEntries.f_GetLength());
		CabinetFolder.m_nBlocks = uint16(nBlocks);
		Header.m_Size = uint32(CabinetFolder.m_BlocksOffset + Blocks.f_GetLength());

		CWriteStream Cabinet;
		Cabinet << Header << CabinetFolder;
		Cabinet.f_FeedBytes(FileEntries.f_GetBufferConst(), FileEntries.f_GetLength());
		Cabinet.f_FeedBytes(Blocks.f_GetBufferConst(), Blocks.f_GetLength());

		fg_WriteFile(_Output, Cabinet.f_MoveVector());
	}
}

struct CTool_DriverPackage : public CDistributedTool, public CAllowUnsafeThis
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

void CTool_DriverPackage::f_Register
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
				"Names"_o= _o["CreateDriverCatalog"]
				, "Description"_o= "Create the security catalog of a Windows driver package, as Inf2Cat does for Windows 10 and later.\n"
				"Unlike Inf2Cat it only checks that the INF names the catalog, so all files of the package except the catalog have to be given.\n"
				, "Category"_o= "Build"
				, "Options"_o=
				{
					"Output"_o=
					{
						"Names"_o= _o["--output"]
						, "Type"_o= ""
						, "Description"_o= "Path of the .cat to write.\n"
					}
					, "Architecture"_o=
					{
						"Names"_o= _o["--architecture"]
						, "Type"_o= COneOf{"x64", "arm64"}
						, "Description"_o= "The architecture that the driver is for.\n"
						"One of: x64 or arm64\n"
					}
				}
				, "Parameters"_o=
				{
					"Files..."_o=
					{
						"Type"_o= _o[""]
						, "Description"_o= "The files of the package: the .inf, the .sys and any others that the INF installs."
					}
				}
			}
			, [](NEncoding::CEJsonSorted const _Params, TCSharedPointer<CCommandLineControl> _pCommandLine) -> TCFuture<uint32>
			{
				co_await ECoroutineFlag_CaptureExceptions;

				co_await
					(
						g_Dispatch(fg_BlockingActor()) / [_Params]()
						{
							fg_CreateDriverCatalog(_Params["Output"].f_String(), _Params["Architecture"].f_String(), _Params["Files"].f_StringArray());
						}
					)
				;

				co_return 0u;
			}
		)
	;

	o_ToolsSection.f_RegisterCommand
		(
			{
				"Names"_o= _o["CreateCabinet"]
				, "Description"_o= "Create a cabinet compressed with MSZIP, as MakeCab does.\n"
				, "Category"_o= "Build"
				, "Options"_o=
				{
					"Output"_o=
					{
						"Names"_o= _o["--output"]
						, "Type"_o= ""
						, "Description"_o= "Path of the .cab to write.\n"
					}
					, "Folder?"_o=
					{
						"Names"_o= _o["--folder"]
						, "Default"_o= ""
						, "Description"_o= "The folder in the cabinet to put the files in. Driver submissions to Microsoft need one for each driver.\n"
					}
				}
				, "Parameters"_o=
				{
					"Files..."_o=
					{
						"Type"_o= _o[""]
						, "Description"_o= "The files to add."
					}
				}
			}
			, [](NEncoding::CEJsonSorted const _Params, TCSharedPointer<CCommandLineControl> _pCommandLine) -> TCFuture<uint32>
			{
				co_await ECoroutineFlag_CaptureExceptions;

				co_await
					(
						g_Dispatch(fg_BlockingActor()) / [_Params]()
						{
							fg_CreateCabinet(_Params["Output"].f_String(), _Params["Folder"].f_String(), _Params["Files"].f_StringArray());
						}
					)
				;

				co_return 0u;
			}
		)
	;
}

DMibRuntimeClass(NMib::NConcurrency::CDistributedTool, CTool_DriverPackage);
