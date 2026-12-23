// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_TestHelpers.h"

#include <Mib/Cryptography/Certificate>
#include <Mib/Cryptography/Hashes/SHA>

namespace NMib::NTool
{
	using namespace NTestHelpers;

	namespace
	{
		void fg_Write32(CByteVector &o_Data, umint _Position, uint32 _Value)
		{
			NStream::TCBinaryStreamMemoryRef<NStream::CBinaryStreamLittleEndian> Stream(o_Data);
			Stream.f_SetPosition(_Position);
			Stream << _Value;
		}

		umint fg_Read32(CByteVector const &_Data, umint _Position)
		{
			NStream::TCBinaryStreamMemoryConstRef<NStream::CBinaryStreamLittleEndian> Stream(_Data);
			Stream.f_SetPosition(_Position);
			uint32 Value = 0;
			Stream >> Value;

			return Value;
		}

		// The least of a 64-bit executable that its hash depends on, with a size that signing has to pad
		CByteVector fg_Executable()
		{
			CByteVector Data;
			for (umint iByte = 0; iByte < 1021; ++iByte)
				Data.f_Insert(uint8(iByte * 7));

			Data[0] = 'M';
			Data[1] = 'Z';
			fg_Write32(Data, 0x3C, 0x80);
			fg_Write32(Data, 0x80, 0x00004550);
			Data[0x98] = 0x0B;
			Data[0x99] = 0x02;
			fg_Write32(Data, 0x98 + 144, 0);
			fg_Write32(Data, 0x98 + 148, 0);

			return Data;
		}

		// What signing changes: the checksum, the padding, the directory entry of the signature and the signature
		CByteVector fg_SignedExecutable()
		{
			auto Data = fg_Executable();
			while (Data.f_GetLen() % 8)
				Data.f_Insert(uint8(0));

			fg_Write32(Data, 0x98 + 64, 0x12345678);
			fg_Write32(Data, 0x98 + 144, uint32(Data.f_GetLen()));
			fg_Write32(Data, 0x98 + 148, 64);
			for (umint iByte = 0; iByte < 64; ++iByte)
				Data.f_Insert(uint8(0xAA));

			return Data;
		}

		// What the hash of the executable covers: the padded file without the checksum and the directory entry of the signature
		CByteVector fg_HashedExecutable()
		{
			auto Data = fg_Executable();
			while (Data.f_GetLen() % 8)
				Data.f_Insert(uint8(0));

			CByteVector Hashed(Data.f_GetArray(), 0x98 + 64);
			Hashed.f_Insert(Data.f_GetArray() + 0x98 + 68, 144 - 68);
			Hashed.f_Insert(Data.f_GetArray() + 0x98 + 152, Data.f_GetLen() - 0x98 - 152);

			return Hashed;
		}

		bool fg_Contains(CByteVector const &_Data, CByteVector const &_Find)
		{
			for (umint Start = 0; Start + _Find.f_GetLen() <= _Data.f_GetLen(); ++Start)
			{
				if (CByteVector(_Data.f_GetArray() + Start, _Find.f_GetLen()) == _Find)
					return true;
			}

			return false;
		}

		CByteVector fg_SHA256(CByteVector const &_Data)
		{
			auto Digest = NCryptography::CHash_SHA256::fs_DigestFromData(_Data);
			return CByteVector(Digest.f_GetData(), Digest.mc_Size);
		}

		// Everything but the time, which has 13 characters after the identifier of 16 bytes
		CByteVector fg_WithoutTime(CByteVector const &_Catalog)
		{
			uint8 const TimeTag[] = {0x17, 0x0D};
			for (umint Start = 0; Start + 15 <= _Catalog.f_GetLen(); ++Start)
			{
				if (_Catalog[Start] == TimeTag[0] && _Catalog[Start + 1] == TimeTag[1] && _Catalog[Start + 14] == 'Z')
				{
					CByteVector Result(_Catalog.f_GetArray(), Start);
					Result.f_Insert(_Catalog.f_GetArray() + Start + 15, _Catalog.f_GetLen() - Start - 15);
					return Result;
				}
			}

			return {};
		}
	}

	struct CDriverPackage_Tests : CTest
	{
		void f_DoTests();
	};

	void CDriverPackage_Tests::f_DoTests()
	{
		DMibTestSuite("DriverPackage") -> TCFuture<void>
		{
			CRepositoryFixture Repo;
			co_await Repo.f_Init();

			CStr Directory = Repo.m_Root / "package";
			CFile::fs_CreateDirectory(Directory / "signed");
			CStr INF = Directory / "Test.inf";
			CStr Driver = Directory / "Test.sys";
			CStr SignedDriver = Directory / "signed/Test.sys";
			CFile::fs_WriteStringToFile(INF, "[Version]\r\nClass = Keyboard\r\nCatalogFile = Test.cat\r\n", false);
			CFile::fs_WriteFile(fg_Executable(), Driver);
			CFile::fs_WriteFile(fg_SignedExecutable(), SignedDriver);

			DMibTestCategory("Catalog") -> TCFuture<void>
			{
				auto fCatalog = [&](CStr _Name, TCVector<CStr> _Params) -> TCUnsafeFuture<CByteVector>
					{
						CStr Output = Directory / _Name / "Test.cat";
						CFile::fs_CreateDirectory(Directory / _Name);
						TCVector<CStr> Params = {"CreateDriverCatalog", "--output", Output};
						Params.f_Insert(fg_Move(_Params));
						auto Result = co_await Repo.f_Tool(fg_Move(Params));
						if (Result.m_ExitCode)
							co_return DMibErrorInstance(Result.f_GetCombinedOut());

						co_return CFile::fs_ReadFile(Output);
					}
				;

				auto Catalog = co_await fCatalog("Unsigned", {"--architecture", "arm64", INF, Driver});
				DMibExpectTrue(fg_Contains(Catalog, fg_SHA256(CFile::fs_ReadFile(INF))));

				// The hash of the driver isn't that of the file, as it leaves out what signing changes
				DMibExpectFalse(fg_Contains(Catalog, fg_SHA256(CFile::fs_ReadFile(Driver))));
				DMibAssertFalse(fg_WithoutTime(Catalog).f_IsEmpty());

				// As Inf2Cat, the entries are in the order of the bytes of their hashes, with those of SHA-1 and SHA-256 mixed
				auto fPosition = [&](CByteVector const &_Find) -> umint
					{
						for (umint Start = 0; Start + _Find.f_GetLen() <= Catalog.f_GetLen(); ++Start)
						{
							if (CByteVector(Catalog.f_GetArray() + Start, _Find.f_GetLen()) == _Find)
								return Start;
						}

						return TCLimitsInt<umint>::mc_Max;
					}
				;
				TCMap<CStr, umint> Positions;
				for (auto &Hashed : {CFile::fs_ReadFile(INF), fg_HashedExecutable()})
				{
					auto SHA1 = NCryptography::CHash_SHA1::fs_DigestFromData(Hashed);
					auto SHA256 = NCryptography::CHash_SHA256::fs_DigestFromData(Hashed);
					Positions[SHA1.f_GetString()] = fPosition(CByteVector(SHA1.f_GetData(), SHA1.mc_Size));
					Positions[SHA256.f_GetString()] = fPosition(CByteVector(SHA256.f_GetData(), SHA256.mc_Size));
				}
				DMibAssert(Positions.f_GetLen(), ==, 4u);

				umint Previous = 0;
				for (auto &Position : Positions)
				{
					DMibTestPath(Positions.fs_GetKey(Position));
					DMibExpect(Position, <, Catalog.f_GetLen());
					DMibExpect(Position, >, Previous);
					Previous = Position;
				}

				auto Signed = co_await fCatalog("Signed", {"--architecture", "arm64", INF, SignedDriver});
				DMibExpect(fg_WithoutTime(Signed), ==, fg_WithoutTime(Catalog));

				auto Reordered = co_await fCatalog("Reordered", {"--architecture", "arm64", Driver, INF});
				DMibExpect(fg_WithoutTime(Reordered), ==, fg_WithoutTime(Catalog));

				auto OtherArchitecture = co_await fCatalog("x64", {"--architecture", "x64", INF, Driver});
				auto fWide = [](CStr const &_String)
					{
						CByteVector Result;
						for (umint iChar = 0; iChar < _String.f_GetLen(); ++iChar)
						{
							Result.f_Insert(uint8(_String[iChar]));
							Result.f_Insert(uint8(0));
						}

						return Result;
					}
				;
				DMibExpectTrue(fg_Contains(Catalog, fWide("_v100_ARM64")));
				DMibExpectTrue(fg_Contains(OtherArchitecture, fWide("_v100_X64")));

				auto Changed = fg_Executable();
				Changed[1000] ^= 1;
				CFile::fs_WriteFile(Changed, Driver);
				auto ChangedCatalog = co_await fCatalog("Changed", {"--architecture", "arm64", INF, Driver});
				DMibExpect(fg_WithoutTime(ChangedCatalog), !=, fg_WithoutTime(Catalog));
				CFile::fs_WriteFile(fg_Executable(), Driver);

				co_return {};
			};

			DMibTestCategory("CatalogErrors") -> TCFuture<void>
			{
				auto fFails = [&](CStr _File, CStr _Architecture, CStr _Error) -> TCUnsafeFuture<void>
					{
						DMibTestPath(_Error);
						CStr Output = Directory / "Error.cat";
						auto Result = co_await Repo.f_Tool({"CreateDriverCatalog", "--output", Output, "--architecture", _Architecture, _File});
						DMibExpect(Result.m_ExitCode, !=, 0);
						DMibExpect(Result.f_GetCombinedOut().f_Find(_Error), >=, 0);
						DMibExpectFalse(CFile::fs_FileExists(Output));

						co_return {};
					}
				;

				co_await fFails(INF, "x86", "x86");
				co_await fFails(Driver, "x64", "The INF of the driver package is missing");
				co_await fFails(INF, "x64", "names 'test.cat' as its catalog and not 'Error.cat'");

				CStr DecoratedINF = Directory / "Decorated.inf";
				CFile::fs_WriteStringToFile
					(
						DecoratedINF
						, "[Version]\r\nCatalogFile = Error.cat\r\nCatalogFile.NTarm64 = %Name%.cat ; Comment\r\n"
						"[Other]\r\nCatalogFile.NTarm64 = Error.cat\r\n[Strings]\r\nName = \"Arm\"\r\n"
						, false
					)
				;
				co_await fFails(DecoratedINF, "arm64", "names 'arm.cat' as its catalog and not 'Error.cat'");

				CStr Broken = Directory / "Broken.sys";
				auto Data = fg_Executable();
				CFile::fs_WriteFile(CByteVector(Data.f_GetArray(), 100), Broken);
				co_await fFails(Broken, "x64", "Position is past end of stream");

				Data = fg_SignedExecutable();
				Data.f_Insert(uint8(1));
				CFile::fs_WriteFile(Data, Broken);
				co_await fFails(Broken, "x64", "The signature of the executable isn't at its end");

				co_return {};
			};

			DMibTestCategory("Cabinet") -> TCFuture<void>
			{
				// Larger than several blocks, with data that only compresses because it repeats from one block to the next
				CByteVector Large;
				uint32 Random = 1;
				for (umint iByte = 0; iByte < 100'000; ++iByte)
				{
					Random = Random * 1664525 + 1013904223;
					Large.f_Insert(iByte < 30'000 ? uint8(Random >> 24) : uint8(Large[iByte - 30'000]));
				}
				CStr LargeFile = Directory / "Large.pdb";
				CFile::fs_WriteFile(Large, LargeFile);
				CStr EmptyFile = Directory / "Empty.txt";
				CFile::fs_WriteFile(CByteVector(), EmptyFile);

				CStr Cabinet = Directory / "Test.cab";
				auto Result = co_await Repo.f_Tool({"CreateCabinet", "--output", Cabinet, "--folder", "Test", INF, LargeFile, EmptyFile, Driver});
				DMibAssert(Result.m_ExitCode, ==, 0);
				DMibExpect(uint64(CFile::fs_GetFileSize(Cabinet)), <, 50'000u);

				CStr Extracted = Directory / "extracted";
				CFile::fs_CreateDirectory(Extracted);
				auto Extract = co_await Repo.f_Run(Repo.m_ToolDirectory / ("bsdtar" + CFile::mc_ExecutableExtension), {"-xf", Cabinet, "-C", Extracted}, Repo.m_Root);
				DMibAssert(Extract.m_ExitCode, ==, 0);
				for (auto &File : {INF, LargeFile, EmptyFile, Driver})
				{
					CStr Name = CFile::fs_GetFile(File);
					DMibTestPath(Name);
					DMibAssertTrue(CFile::fs_FileExists(Extracted / "Test" / Name, EFileAttrib_File));
					DMibExpectTrue(CFile::fs_ReadFile(Extracted / "Test" / Name) == CFile::fs_ReadFile(File));
				}

				co_return {};
			};

			DMibTestCategory("Sign") -> TCFuture<void>
			{
				co_await ECoroutineFlag_CaptureExceptions;

				CStr KeyDirectory = Repo.m_Root / "keys";
				CFile::fs_CreateDirectory(KeyDirectory);
				auto fGenerateKey = [&](CStr const &_Name)
					{
						NCryptography::CCertificateOptions Options;
						Options.m_CommonName = _Name;
						Options.m_KeySetting = NCryptography::CPublicKeySettings_RSA(2048);

						CByteVector Certificate;
						CSecureByteVector Key;
						NCryptography::CCertificate::fs_GenerateSelfSignedCertAndKey(Options, Certificate, Key, {});
						CFile::fs_WriteFile(Certificate, KeyDirectory / (_Name + ".pem"));
						CFile::fs_WriteFile(CByteVector(Key.f_GetArray(), Key.f_GetLen()), KeyDirectory / (_Name + ".key"));
					}
				;
				fGenerateKey("Signer");
				fGenerateKey("Other");

				auto fSign = [&](CStr _Key, CStr _Certificate, TCVector<CStr> _Files) -> TCUnsafeFuture<CProcessLaunchActor::CSimpleLaunchResult>
					{
						TCVector<CStr> Params =
							{
								"SignWindows"
								, "--no-timestamp"
								, "--description"
								, "Test program"
								, "--key"
								, KeyDirectory / (_Key + ".key")
								, "--certificate"
								, KeyDirectory / (_Certificate + ".pem")
							}
						;
						Params.f_Insert(fg_Move(_Files));

						co_return co_await Repo.f_Tool(fg_Move(Params));
					}
				;

				auto fCheck = [](CProcessLaunchActor::CSimpleLaunchResult const &_Result)
					{
						if (_Result.m_ExitCode)
							DMibError(_Result.f_GetCombinedOut());
					}
				;

				CStr SignDirectory = Repo.m_Root / "sign";
				CFile::fs_CreateDirectory(SignDirectory);
				CStr Program = SignDirectory / "Test.sys";
				CStr Catalog = SignDirectory / "Test.cat";
				CStr Cabinet = SignDirectory / "Test.cab";
				CFile::fs_WriteFile(fg_Executable(), Program);
				fCheck(co_await Repo.f_Tool({"CreateDriverCatalog", "--output", Catalog, "--architecture", "x64", INF, Program}));
				fCheck(co_await Repo.f_Tool({"CreateCabinet", "--output", Cabinet, "--folder", "Test", INF, Program}));
				auto UnsignedCatalog = CFile::fs_ReadFile(Catalog);
				umint UnsignedCabinetSize = CFile::fs_GetFileSize(Cabinet);
#ifndef DPlatformFamily_Windows
				CFile::fs_SetAttributes(Program, CFile::fs_GetAttributes(Program) | EFileAttrib_UserExecute);
#endif
				auto Attributes = CFile::fs_GetAttributes(Program);

				TCVector<CStr> Files = {Program, Catalog, Cabinet};
				fCheck(co_await fSign("Signer", "Signer", Files));

				DMibExpect(CFile::fs_GetAttributes(Program), ==, Attributes);

				auto fExpectSigner = [&](CStr const &_Name, bool _bExpected)
					{
						auto Certificate = NCryptography::CCertificate::fs_ConvertToDer_Certificate(CFile::fs_ReadFile(KeyDirectory / (_Name + ".pem")));
						for (auto &File : Files)
						{
							DMibTestPath("Certificate of {} in {}"_f << _Name << CFile::fs_GetFile(File));
							auto Data = CFile::fs_ReadFile(File);
							DMibExpect(fg_Contains(Data, Certificate), ==, _bExpected);

							// The identifier of the hash that is signed, which only the information of a signer has
							DMibExpectTrue(fg_Contains(Data, {0x06, 0x09, 0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x09, 0x04}));

							// The algorithm of the signature and the header of its 256 bytes
							DMibExpectTrue(fg_Contains(Data, {0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x01, 0x01, 0x05, 0x00, 0x04, 0x82, 0x01, 0x00}));
						}
					}
				;
				fExpectSigner("Signer", true);

				auto Original = fg_Executable();
				auto Signed = CFile::fs_ReadFile(Program);
				DMibAssert(Signed.f_GetLen(), >, Original.f_GetLen());
				DMibExpect(Signed.f_GetLen() % 8, ==, 0u);

				DMibExpectTrue(fg_Contains(Signed, fg_SHA256(fg_HashedExecutable())));

				// The directory entry has where the signature is and its size, which the signature starts with. Revision 2 and PKCS #7 signed data follow
				umint Signature = (Original.f_GetLen() + 7) / 8 * 8;
				DMibExpect(fg_Read32(Signed, 0x98 + 144), ==, Signature);
				DMibExpect(fg_Read32(Signed, 0x98 + 148), ==, Signed.f_GetLen() - Signature);
				DMibExpect(fg_Read32(Signed, Signature), ==, Signed.f_GetLen() - Signature);
				DMibExpect(fg_Read32(Signed, Signature + 4), ==, 0x0002'0200u);

				// The header of the cabinet has a marker, and then where the signature is and its size. Making room for that takes 24 bytes
				auto SignedCabinet = CFile::fs_ReadFile(Cabinet);
				DMibExpect(fg_Read32(SignedCabinet, 40), ==, 0x0010'0000u);
				DMibExpect(fg_Read32(SignedCabinet, 44), ==, UnsignedCabinetSize + 24);
				DMibExpect(fg_Read32(SignedCabinet, 48), ==, SignedCabinet.f_GetLen() - fg_Read32(SignedCabinet, 44));
				DMibExpect(SignedCabinet[fg_Read32(SignedCabinet, 44)], ==, 0x30);

				// The signed catalog still has the hashes of the package
				DMibExpectTrue(fg_Contains(CFile::fs_ReadFile(Catalog), fg_SHA256(CFile::fs_ReadFile(INF))));
				DMibExpectTrue(fg_Contains(CFile::fs_ReadFile(Catalog), fg_SHA256(fg_HashedExecutable())));

				// Signing doesn't change what the catalog has for the driver
				CStr CatalogOfSigned = SignDirectory / "signed/Test.cat";
				CFile::fs_CreateDirectory(SignDirectory / "signed");
				fCheck(co_await Repo.f_Tool({"CreateDriverCatalog", "--output", CatalogOfSigned, "--architecture", "x64", INF, Program}));
				DMibExpect(fg_WithoutTime(CFile::fs_ReadFile(CatalogOfSigned)), ==, fg_WithoutTime(UnsignedCatalog));

				CStr Extracted = SignDirectory / "extracted";
				CFile::fs_CreateDirectory(Extracted);
				fCheck(co_await Repo.f_Run(Repo.m_ToolDirectory / ("bsdtar" + CFile::mc_ExecutableExtension), {"-xf", Cabinet, "-C", Extracted}, Repo.m_Root));
				DMibExpect(CFile::fs_ReadFile(Extracted / "Test/Test.sys"), ==, Original);

				{
					DMibTestPath("Signing again replaces the signature");
					fCheck(co_await fSign("Other", "Other", Files));
					fExpectSigner("Other", true);
					fExpectSigner("Signer", false);
				}

				auto fFails = [&](CStr _Key, CStr _Certificate, CStr _File, CStr _Error) -> TCUnsafeFuture<void>
					{
						DMibTestPath(_Error);
						auto Contents = CFile::fs_ReadFile(_File);
						auto Result = co_await fSign(_Key, _Certificate, {_File});
						DMibExpect(Result.m_ExitCode, !=, 0);
						DMibExpect(Result.f_GetCombinedOut().f_Find(_Error), >=, 0);
						DMibExpectTrue(CFile::fs_ReadFile(_File) == Contents);

						co_return {};
					}
				;
				co_await fFails("Other", "Signer", Program, "The key doesn't belong to the certificate 'Signer'");
				co_await fFails("Signer", "Signer", INF, "Only executables, drivers, cabinets and catalogs can be signed");

				co_return {};
			};

			co_return {};
		};
	}

	DMibTestRegister(CDriverPackage_Tests, Malterlib::Tool);
}
