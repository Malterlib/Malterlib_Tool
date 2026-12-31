// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_TestHelpers.h"

#include <Mib/File/ExeFS>
#include <Mib/File/VirtualFSs/MalterlibFS>

namespace NMib::NTool
{
	using namespace NTestHelpers;
	using namespace NCryptography;

	struct CTrustedRoots_Tests : CTest
	{
		void f_DoTests();
	};

	void CTrustedRoots_Tests::f_DoTests()
	{
		DMibTestSuite("List") -> TCFuture<void>
		{
			auto Capture = co_await (g_CaptureExceptions % "Testing the trusted roots");
			CRepositoryFixture Repo;
			CStr Directory = Repo.m_Environment["MalterlibUserDirectory"] / "TrustedRoots";
			CFile::fs_CreateDirectory(Directory / "Signature");
			CFile::fs_CreateDirectory(Directory / "PostQuantum");
			CFile::fs_CreateDirectory(Directory / "Timestamp");

			auto Classical = fg_CreateChain(CPublicKeySettings_EC_Secp521r1{}, CPublicKeySettings_EC_Secp521r1{});
			auto Other = fg_CreateChain(CPublicKeySettings_EC_Secp521r1{}, CPublicKeySettings_EC_Secp521r1{});
			auto PostQuantum = fg_CreateChain(CPublicKeySettings_SlhDsa_Shake_256f{}, CPublicKeySettings_MlDsa_87{});

			{
				DMibTestPath("Roots of mib");
				CExeFS ExeFS;
				DMibAssertTrue(fg_OpenExeFS(ExeFS));
				CFileSystemInterface_VirtualFS Embedded(ExeFS.m_FileSystem);
				auto Data = Embedded.f_ReadFile("Core/mib");
				CStr Script((ch8 const *)Data.f_GetArray(), Data.f_GetLen());

				auto Result = co_await Repo.f_Tool({"list-trusted-roots"}, true);
				CStr Output = Result.f_GetStdOut();
				DMibExpect(Result.m_ExitCode, ==, 0u);

				TCMap<CStr, CStr> Types;
				auto Lines = Output.f_SplitLine<true>();
				for (umint iLine = 0; iLine + 2 < Lines.f_GetLen(); iLine += 3)
				{
					CStr Type = Lines[iLine];
					Types[Lines[iLine + 2].f_Replace("SHA-256:", "").f_Trim()] = fg_GetStrSep(Type, ":");
				}

				umint nRoots = 0;
				bool bAllTrusted = true;
				CStr Type;
				CStr Root;
				for (auto const &Line : Script.f_SplitLine<true>())
				{
					if (Line.f_StartsWith("MalterlibReleaseCAs='"))
						Type = "Signature";
					else if (Line.f_StartsWith("MalterlibPostQuantumCAs='"))
						Type = "Post-quantum signature";
					else if (Line.f_StartsWith("MalterlibTimestampCAs='"))
						Type = "Timestamp";

					if (Line == "-----BEGIN CERTIFICATE-----")
						Root.f_Clear();
					Root += Line + "\n";
					if (Line != "-----END CERTIFICATE-----")
						continue;

					auto *pType = Types.f_FindEqual(CCertificate::fs_GetCertificateFingerprint(CByteVector((uint8 const *)Root.f_GetStr(), Root.f_GetLen())));
					bAllTrusted = bAllTrusted && pType && *pType == Type;
					++nRoots;
				}
				DMibExpect(nRoots, >=, 2u);
				DMibExpectTrue(bAllTrusted);
			}

			auto WithBlankLine = Classical.m_Root;
			WithBlankLine.f_InsertLast(uint8('\n'));
			CFile::fs_WriteFile(WithBlankLine, Directory / "Signature/own.crt");
			CFile::fs_WriteFile(PostQuantum.m_Root, Directory / "PostQuantum/own.crt");
			CFile::fs_WriteFile(Other.m_Root, Directory / "Timestamp/own.crt");
			CFile::fs_WriteFile(Other.m_Root, Directory / "Signature/ignored.crt-old");
			{
				DMibTestPath("Roots of the User");
				auto Result = co_await Repo.f_Tool({"list-trusted-roots"}, true);
				CStr Output = Result.f_GetStdOut();
				DMibExpect(Result.m_ExitCode, ==, 0u);
				DMibExpect(Output.f_Find(CCertificate::fs_GetCertificateFingerprint(Classical.m_Root)), >=, 0);
				DMibExpect(Output.f_Find(CCertificate::fs_GetCertificateFingerprint(PostQuantum.m_Root)), >=, 0);
				DMibExpect(Output.f_Find(CCertificate::fs_GetCertificateFingerprint(Other.m_Root)), <, 0);
			}

			struct CCase
			{
				CStr m_Name;
				CByteVector m_Content;
				CStr m_Error;
			};

			auto Two = Classical.m_Root;
			Two.f_Insert(Other.m_Root);
			CStr First((ch8 const *)Classical.m_Root.f_GetArray(), Classical.m_Root.f_GetLen());
			CStr Hidden = First.f_TrimRight() + " \n" + First;
			CStr Spaces = First.f_TrimRight() + " \n";
			CStr CarriageReturn = First.f_Replace("-----BEGIN CERTIFICATE-----\n", "-----BEGIN CERTIFICATE-----\r");
			auto AfterZero = Classical.m_Root;
			AfterZero.f_InsertLast(uint8(0));
			AfterZero.f_Insert(Other.m_Root);
			CStr Text = "Something else\n";
			CStr Invalid = "-----BEGIN CERTIFICATE-----\nAAAA\n-----END CERTIFICATE-----\n";
			TCVector<CCase> Cases
				{
					{"Two Certificates", Two, "own.crt' has 2 certificates instead of one"}
					, {"Certificate after Spaces", CByteVector((uint8 const *)Hidden.f_GetStr(), Hidden.f_GetLen()), "own.crt' must contain only PEM certificates"}
					, {"Certificate after Zero", AfterZero, "own.crt' must contain only PEM certificates"}
					, {"Space after Certificate", CByteVector((uint8 const *)Spaces.f_GetStr(), Spaces.f_GetLen()), "own.crt' must contain only PEM certificates"}
					, {"Carriage Return", CByteVector((uint8 const *)CarriageReturn.f_GetStr(), CarriageReturn.f_GetLen()), "own.crt' must contain only PEM certificates"}
					, {"No Certificate", {}, "own.crt' is empty"}
					, {"Other Content", CByteVector((uint8 const *)Text.f_GetStr(), Text.f_GetLen()), "own.crt' must contain only PEM certificates"}
					, {"Invalid Certificate", CByteVector((uint8 const *)Invalid.f_GetStr(), Invalid.f_GetLen()), "own.crt' has an invalid certificate"}
				}
			;
			for (auto const &Case : Cases)
			{
				CFile::fs_WriteFile(Case.m_Content, Directory / "Signature/own.crt");
				auto Result = co_await Repo.f_Tool({"list-trusted-roots"}, true);
				DMibTestPath(Case.m_Name);
				DMibExpect(Result.m_ExitCode, !=, 0u);
				DMibExpect(Result.f_GetCombinedOut().f_Find(Case.m_Error), >=, 0);
			}

			co_return {};
		};
	}

	DMibTestRegister(CTrustedRoots_Tests, Malterlib::Tool);
}
