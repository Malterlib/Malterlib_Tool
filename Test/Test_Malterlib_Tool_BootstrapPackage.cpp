// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_TestHelpers.h"

#include <Mib/Cryptography/SignFiles>

namespace NMib::NTool
{
	using namespace NTestHelpers;
	using namespace NCryptography;

	namespace
	{
		constexpr ch8 gc_Contents[] = "MToolBootstrapPackage.bound.json";

		CStr fg_ToStr(CByteVector const &_Data)
		{
			return CStr((ch8 const *)_Data.f_GetArray(), _Data.f_GetLen());
		}

		struct CPackageFixture : CRepositoryFixture
		{
			TCFuture<void> f_InitPackage();
			void f_Configure(TCVector<CStr> const &_Files, umint _Version = 6, CStr const &_Release = "bootstrap/6", TCVector<CEJsonSorted> const &_ExtraPackages = {}) const;
			CEJsonSorted f_Bootstrap(CStr const &_Platform, CStr const &_Architecture, umint _Version = 6) const;
			void f_WriteRoots(CByteVector const &_Root, CByteVector const &_PostQuantumRoot, TCVector<CByteVector> const &_TimestampRoots = fg_GetTimestampRoots());
			TCFuture<CProcessLaunchActor::CSimpleLaunchResult> f_Package(TCVector<CStr> _Params);
			TCFuture<void> f_Sign();
			TCFuture<void> f_PrepareAndSign();

			CChain m_Classical;
			CChain m_PostQuantum;
			TCMap<CStr, TCVector<CStr>> m_Roots; // File names by the name of their list in the Bootstrap setting
			CStr m_ToolName = "MTool";
			CStr m_LinkName = "mib";
			TCVector<CStr> m_Files{"Bootstrap.version", "MTool", "mib", "LICENSE"};
			CStr m_Tool = "The tool";
			CStr m_Platform = "TestPlatform";
			CStr m_Architecture = "arm64";
		};

		void CPackageFixture::f_Configure(TCVector<CStr> const &_Files, umint _Version, CStr const &_Release, TCVector<CEJsonSorted> const &_ExtraPackages) const
		{
			CStr Configuration = R"(Type
{
	CBootstrap: {Version: int, Platform: string, Architecture: string, SignatureCAs: [string], PostQuantumCAs: [string], TimestampCAs: [string]}
	CPackage: {PackageName: string, Files: [string], Compress: bool = true, CompressArguments: [string] = ["-a"], Bootstrap: type(CBootstrap)?}
	CRepositoryReleasePackage: {ReleaseName: string, Description: string, SourceReference: string, MakeLatest: bool = true, Packages: [type(CPackage)]}
}
Repository
{
	ReleasePackage: type(CRepositoryReleasePackage)?
}
%Repository "."
{
	Repository
	{
		Type "Root"
		DefaultBranch "main"
		URL "https://example.invalid/bootstrap-fixture.git"
)";
			CEJsonSorted Files;
			for (auto const &File : _Files)
				Files.f_Insert(File);

			CEJsonSorted Release =
				{
					"ReleaseName"_= _Release
					, "Description"_= "Fixture"
					, "SourceReference"_= "main"
					, "Packages"_= _
					[
						CEJsonSorted
						{
							"PackageName"_= "MTool.tar.gz"
							, "Files"_= Files
							, "Bootstrap"_= f_Bootstrap(m_Platform, m_Architecture, _Version)
						}
					]
				}
			;
			for (auto const &Package : _ExtraPackages)
				Release["Packages"].f_Insert(Package);

			Configuration += "\t\tLocation " + CEJsonSorted(m_Path).f_ToString(nullptr) + "\n";
			Configuration += "\t\tReleasePackage " + Release.f_ToString(nullptr) + "\n\t}\n}\n";
			f_Write("Test.MBuildSystem", Configuration);
		}

		CEJsonSorted CPackageFixture::f_Bootstrap(CStr const &_Platform, CStr const &_Architecture, umint _Version) const
		{
			CEJsonSorted Bootstrap{"Version"_= int64(_Version), "Platform"_= _Platform, "Architecture"_= _Architecture};
			for (auto pRoots : {"SignatureCAs", "PostQuantumCAs", "TimestampCAs"})
			{
				Bootstrap[pRoots] = EJsonType_Array;
				if (auto *pFiles = m_Roots.f_FindEqual(pRoots))
				{
					for (auto const &File : *pFiles)
						Bootstrap[pRoots].f_Insert(m_Root / "roots" / File);
				}
			}

			return Bootstrap;
		}

		void CPackageFixture::f_WriteRoots(CByteVector const &_Root, CByteVector const &_PostQuantumRoot, TCVector<CByteVector> const &_TimestampRoots)
		{
			CFile::fs_CreateDirectory(m_Root / "roots");
			auto fWrite = [&](CStr const &_Type, CByteVector const &_Certificate)
				{
					CStr File = "{}{}.crt"_f << _Type << m_Roots[_Type].f_GetLen();
					CFile::fs_WriteFile(_Certificate, m_Root / "roots" / File);
					m_Roots[_Type].f_InsertLast(File);
				}
			;

			m_Roots.f_Clear();
			fWrite("SignatureCAs", _Root);
			fWrite("PostQuantumCAs", _PostQuantumRoot);
			for (auto const &Root : _TimestampRoots)
				fWrite("TimestampCAs", Root);
		}

		TCFuture<CProcessLaunchActor::CSimpleLaunchResult> CPackageFixture::f_Package(TCVector<CStr> _Params)
		{
			TCVector<CStr> Params = _Params;
			Params.f_Insert
				(
					{
						"--skip-update"
						, "--no-color"
						, "--build-system"
						, m_Path / "Test.MBuildSystem"
						, "--output-directory"
						, m_Path / "output"
						, "--no-use-user-settings"
						, "--no-use-cached-environment"
					}
				)
			;

			co_return co_await f_Tool(fg_Move(Params), true);
		}

		TCFuture<void> CPackageFixture::f_Sign()
		{
			CStr File = m_Path / gc_Contents;
			auto fSign = fg_SignFiles
				(
					fg_TempCopy(File)
					, fg_TempCopy(m_Classical.m_PrivateKey)
					, fg_TempCopy(m_Classical.m_Certificate)
					, EDigestType_SHA512
					, {.m_TimestampURLs = {"http://timestamp.digicert.com", "http://timestamp.sectigo.com"}, .m_TimestampTrustedCACertificates = fg_GetTimestampRoots()}
					, ESignatureFormat::mc_Detached
					, {m_PostQuantum.m_PrivateKey, m_PostQuantum.m_Certificate}
				)
			;
			auto Signature = co_await fSign();
			CFile::fs_WriteFile(Signature["Signature"].f_Binary(), File + ".sig");
			CFile::fs_WriteFile(Signature["Certificate"].f_Binary(), File + ".crt");
			CFile::fs_WriteFile(Signature["TimestampToken"].f_Binary(), File + ".tst");
			CFile::fs_WriteFile(Signature["PostQuantum"]["Signature"].f_Binary(), File + ".pq.sig");
			CFile::fs_WriteFile(Signature["PostQuantum"]["Certificate"].f_Binary(), File + ".pq.crt");

			co_return {};
		}

		TCFuture<void> CPackageFixture::f_PrepareAndSign()
		{
			auto Result = co_await f_Package({"prepare-release-package"});
			if (Result.m_ExitCode)
				co_return DMibErrorInstance(Result.f_GetCombinedOut());
			co_await f_Sign();

			co_return {};
		}

		TCFuture<void> CPackageFixture::f_InitPackage()
		{
			auto Capture = co_await (g_CaptureExceptions % "Initializing bootstrap package fixture");
			co_await f_Init();

			m_Classical = fg_CreateChain(CPublicKeySettings_EC_Secp521r1{}, CPublicKeySettings_EC_Secp521r1{});
			m_PostQuantum = fg_CreateChain(CPublicKeySettings_SlhDsa_Shake_256f{}, CPublicKeySettings_MlDsa_87{});

			f_Write("Bootstrap.version", "6\n");
			f_Write(m_ToolName, m_Tool);
			f_Write("LICENSE", "The license\n");
			CFile::fs_CreateSymbolicLink(m_ToolName, m_Path / m_LinkName, EFileAttrib_File, ESymbolicLinkFlag_Relative);
			f_WriteRoots(m_Classical.m_Root, m_PostQuantum.m_Root);
			f_Configure(m_Files);

			co_await f_PrepareAndSign();

			co_return {};
		}

		void fg_ExpectRejected(CStr const &_Case, CStr const &_Error, CProcessLaunchActor::CSimpleLaunchResult const &_Result)
		{
			DMibTestPath(_Case);
			DMibExpect(_Result.m_ExitCode, !=, 0u);
			DMibExpect(_Result.f_GetCombinedOut().f_Find(_Error), >=, 0);
			DMibExpect(_Result.f_GetCombinedOut().f_Find("Would release"), <, 0);
		}
	}

	namespace
	{
		// The fixture downloads the archive from a local file URL.
		struct CBootstrapFixture : CPackageFixture
		{
			TCFuture<void> f_InitBootstrap();
			TCFuture<void> f_Publish(TCVector<CStr> _Files);
			TCFuture<CProcessLaunchActor::CSimpleLaunchResult> f_Mib();
			TCFuture<void> f_ExpectInstalled(CStr _Case, CStr _Message = "Verified ");
			TCFuture<void> f_ExpectRejected(CStr _Case, CStr _Error);
			void f_WriteScript(CByteVector const &_Root, CByteVector const &_PostQuantumRoot) const;
			void f_FakeOpenSSL(CStr const &_Version);
			TCVector<CStr> f_SignedFiles() const;

			CStr m_Bash = "/bin/bash";
			CStr m_Checkout;
			CStr m_Bootstrap;
			CStr m_Archive;
			CStr m_Path_Environment;
			bool m_bPostQuantum = false;
		};

		void CBootstrapFixture::f_WriteScript(CByteVector const &_Root, CByteVector const &_PostQuantumRoot) const
		{
			CStr Script = fg_ToStr(fg_ReadEmbedded("Core/mib"));
			for (auto pVariable : {"MalterlibReleaseCAs", "MalterlibPostQuantumCAs"})
			{
				auto const &Root = CStr(pVariable) == "MalterlibReleaseCAs" ? _Root : _PostQuantumRoot;
				CStr Start = "\n{}='"_f << pVariable;
				aint iStart = Script.f_Find(Start);
				aint iEnd = iStart < 0 ? -1 : Script.f_Find(iStart + Start.f_GetLen(), "'\n");
				if (iEnd < 0)
					DMibError("Cannot find the assignment to {} in mib"_f << pVariable);
				Script = Script.f_Left(iStart) + Start + "\n" + fg_ToStr(Root) + Script.f_Extract(iEnd);
			}
			f_Write("mib-script", Script);
		}

		TCFuture<void> CBootstrapFixture::f_InitBootstrap()
		{
			auto Capture = co_await (g_CaptureExceptions % "Initializing bootstrap fixture");
			CStr Version = fg_ToStr(fg_ReadEmbedded("Core/Bootstrap.version")).f_Trim();
			m_Tool = "#!/bin/sh\necho \"$1\" >> \"$HOME/ran\"\nexit 3\n"; // The tool always exits with 3. Check $HOME/ran for the install-binaries call.
#ifdef DPlatformFamily_Windows
			m_ToolName = "MTool.exe";
			m_LinkName = "mib.exe";
			m_Files = {"Bootstrap.version", "MTool.exe", "mib.exe", "LICENSE"};
#endif
			co_await f_InitPackage();
			f_WriteScript(m_Classical.m_Root, m_PostQuantum.m_Root);
#ifdef DPlatformFamily_Windows
			m_Bash = CFile::fs_GetPath(m_Shell) / "bash.exe";
#endif
			m_Checkout = m_Root / "checkout";
			CStr Home = m_Root / "bootstrap-home";
			m_Bootstrap = Home / ".Malterlib/bootstrap" / Version;
			CFile::fs_CreateDirectory(m_Checkout / "Malterlib/Core/Scripts");
			CFile::fs_CreateDirectory(Home);
			CFile::fs_WriteFile(fg_ReadEmbedded("Core/Bootstrap.version"), m_Checkout / "Malterlib/Core/Bootstrap.version");
			CFile::fs_WriteFile(fg_ReadEmbedded("Core/Detect.sh"), m_Checkout / "Malterlib/Core/Scripts/Detect.sh");
			CStr Next = m_Checkout / "Malterlib/Core/Scripts/mib.sh"; // An existing installation skips straight to this script.
			CFile::fs_WriteStringToFile(Next, "#!/bin/bash\nexit 3\n", false);
			CFile::fs_SetAttributes(Next, CFile::fs_GetAttributes(Next) | EFileAttrib_Executable);
#ifndef DPlatformFamily_Windows
			// Bootstrap checks for git-lfs even in containers that lack it. The fixture uses no LFS files.
			CStr LFS = m_Root / "fake-lfs/git-lfs";
			CFile::fs_CreateDirectoryForFile(LFS);
			CFile::fs_WriteStringToFile(LFS, "#!/bin/sh\n", false);
			f_ShellScriptTool(LFS);
			m_Environment["PATH"] = CFile::fs_GetPath(LFS) + ":" + m_Environment["PATH"];
#endif
			CFile::fs_WriteStringToFile(Home / ".gitconfig", "[filter \"lfs\"]\n", false);
			m_Environment["HOME"] = Home;
			m_Environment["TERM"] = "dumb";
			m_Environment["MalterlibRepoRoot"] = "file://{}{}"_f << (m_Root[0] == '/' ? "" : "/") << (m_Root / "releases").f_Replace(" ", "%20");

			auto Detected = co_await f_Run
				(
					m_Bash
					, {"-c", "source Malterlib/Core/Scripts/Detect.sh && echo \"$MalterlibPlatform $MalterlibArch\" && command -v openssl && openssl version"}
					, m_Checkout
				)
			;
			auto Lines = Detected.f_GetStdOut().f_SplitLine<true>();
			if (Detected.m_ExitCode || Lines.f_GetLen() < 3)
				co_return DMibErrorInstance("Cannot detect the host platform and OpenSSL version. {}"_f << Detected.f_GetCombinedOut());
			CStr Platform = Lines[0];
			m_Platform = fg_GetStrSep(Platform, " ");
			m_Architecture = Platform;
			m_Environment["REAL_OPENSSL"] = Lines[1];
			int32 Major = 0;
			int32 Minor = 0;
			aint nParsed = 0;
			(CStr::CParse("OpenSSL {}.{}.") >> Major >> Minor).f_Parse(Lines[2], nParsed);
			m_bPostQuantum = nParsed == 2 && (Major > 3 || (Major == 3 && Minor >= 5));

			m_Archive = m_Root / ("releases/MalterlibBinaries_{}_{}_rLFS/releases/download/bootstrap/{}/MTool.tar.gz"_f << m_Platform << m_Architecture << Version);
			CFile::fs_CreateDirectoryForFile(m_Archive);
			f_Write("Bootstrap.version", Version + "\n");
			f_Configure(m_Files, Version.f_ToInt(umint(0)));
			co_await f_PrepareAndSign();

			co_return {};
		}

		TCVector<CStr> CBootstrapFixture::f_SignedFiles() const
		{
			TCVector<CStr> Files = m_Files;
			for (auto pSuffix : {"", ".sig", ".crt", ".tst", ".pq.sig", ".pq.crt"})
				Files.f_InsertLast(CStr(gc_Contents) + pSuffix);

			return Files;
		}

		TCFuture<void> CBootstrapFixture::f_Publish(TCVector<CStr> _Files)
		{
			auto Capture = co_await (g_CaptureExceptions % "Publishing a bootstrap package");
			if (CFile::fs_FileExists(m_Archive))
				CFile::fs_DeleteFile(m_Archive);

			TCVector<CStr> Params{"--no-mac-metadata", "--no-xattrs", "-P", "-czf", m_Archive, "--"};
			Params.f_Insert(_Files);
			auto Result = co_await f_Run(m_ToolDirectory / ("bsdtar" + CFile::mc_ExecutableExtension), fg_Move(Params), m_Path);
			if (Result.m_ExitCode)
				co_return DMibErrorInstance(Result.f_GetCombinedOut());

			co_return {};
		}

		TCFuture<CProcessLaunchActor::CSimpleLaunchResult> CBootstrapFixture::f_Mib()
		{
			auto Capture = co_await (g_CaptureExceptions % "Running mib");
			CFile::fs_CopyFile(m_Path / "mib-script", m_Checkout / "mib");
			CStr Ran = m_Environment["HOME"] / "ran";
			if (CFile::fs_FileExists(Ran))
				CFile::fs_DeleteFile(Ran);

			co_return co_await f_Run(m_Bash, {"./mib", "--help"}, m_Checkout);
		}

		TCFuture<void> CBootstrapFixture::f_ExpectInstalled(CStr _Case, CStr _Message)
		{
			auto Capture = co_await (g_CaptureExceptions % "Checking bootstrap installation");
			auto Result = co_await f_Mib();

			if (Result.m_ExitCode != 3)
				co_return DMibErrorInstance("{}: {}"_f << _Case << Result.f_GetCombinedOut());

			DMibTestPath(_Case);
			DMibExpect(Result.f_GetCombinedOut().f_Find(_Message), >=, 0);
			DMibExpect(CFile::fs_ReadStringFromFile(m_Environment["HOME"] / "ran", true).f_Trim(), ==, "install-binaries");
			for (auto const &File : TCVector<CStr>{"Bootstrap.version", m_ToolName, "LICENSE"})
			{
				DMibTestPath(File);
				DMibExpect(CFile::fs_ReadFile(m_Bootstrap / File), ==, CFile::fs_ReadFile(m_Path / File));
			}
			DMibExpect(CFile::fs_ResolveSymbolicLink(m_Bootstrap / m_LinkName), ==, m_ToolName);
			DMibExpect(CFile::fs_FindFiles(m_Bootstrap / "*").f_GetLen(), ==, 4u);
			DMibExpect(CFile::fs_FindFiles(CFile::fs_GetPath(m_Bootstrap) / "*", EFileAttrib_Directory).f_GetLen(), ==, 1u);
			CFile::fs_DeleteDirectoryRecursive(m_Bootstrap);

			co_return {};
		}

		TCFuture<void> CBootstrapFixture::f_ExpectRejected(CStr _Case, CStr _Error)
		{
			auto Capture = co_await (g_CaptureExceptions % "Checking bootstrap rejection");
			auto Result = co_await f_Mib();

			if (Result.f_GetCombinedOut().f_Find(_Error) < 0)
				co_return DMibErrorInstance("{}: Expected '{}' in: {}"_f << _Case << _Error << Result.f_GetCombinedOut());

			DMibTestPath(_Case);
			DMibExpect(Result.m_ExitCode, ==, 1u);
			DMibExpectFalse(CFile::fs_FileExists(m_Environment["HOME"] / "ran"));
			DMibExpect(CFile::fs_FindFiles(CFile::fs_GetPath(m_Bootstrap) / "*", EFileAttrib_Directory).f_GetLen(), ==, 0u);

			co_return {};
		}

		// Override only the reported version. An empty version simulates a missing executable.
		void CBootstrapFixture::f_FakeOpenSSL(CStr const &_Version)
		{
			CStr Fake = m_Root / "fake-openssl/openssl";
			CFile::fs_CreateDirectoryForFile(Fake);
			CFile::fs_WriteStringToFile
				(
					Fake
					, _Version ? CStr("#!/bin/sh\nif [ \"$1\" = version ]; then echo \"{}\"; else exec \"$REAL_OPENSSL\" \"$@\"; fi\n"_f << _Version) : CStr("#!/bin/sh\nexit 127\n")
					, false
				)
			;
			f_ShellScriptTool(Fake);
			if (!m_Path_Environment)
				m_Path_Environment = m_Environment["PATH"];
#ifdef DPlatformFamily_Windows
			m_Environment["PATH"] = CFile::fs_GetPath(Fake) + ";" + m_Path_Environment;
#else
			m_Environment["PATH"] = CFile::fs_GetPath(Fake) + ":" + m_Path_Environment;
#endif
		}
	}

	struct CBootstrapPackage_Tests : CTest
	{
		void f_DoTests();
	};

	void CBootstrapPackage_Tests::f_DoTests()
	{
		DMibTestSuite("Release Checks") -> TCFuture<void>
		{
			auto Capture = co_await (g_CaptureExceptions % "Checking bootstrap archives before release");
			CPackageFixture Repo;
			co_await Repo.f_InitPackage();

			CStr Contents = CFile::fs_ReadStringFromFile(Repo.m_Path / gc_Contents, true);
			auto fDigest = [](CStr const &_Text)
				{
					return CHash_SHA512::fs_DigestFromData(CByteVector((uint8 const *)_Text.f_GetStr(), _Text.f_GetLen())).f_GetString();
				}
			;
			DMibExpect
				(
					Contents
					, ==
					, CStr
					(
						"{{\n\t\"BootstrapVersion\": \"6\",\n\t\"Platform\": \"TestPlatform\",\n\t\"Architecture\": \"arm64\",\n\t\"Files\": {{\n"
						"\t\t\"Bootstrap.version\": \"{}\",\n\t\t\"LICENSE\": \"{}\",\n\t\t\"MTool\": \"{}\"\n\t},\n\t\"Aliases\": {{\n\t\t\"mib\": \"MTool\"\n\t}\n}\n"_f
						<< fDigest("6\n")
						<< fDigest("The license\n")
						<< fDigest("The tool")
					)
				)
			;

			{
				DMibTestPath("Valid");
				auto Result = co_await Repo.f_Package({"release-package", "--pretend"});
				DMibExpect(Result.f_GetCombinedOut().f_Find("Would release asset MTool.tar.gz"), >=, 0);
				DMibExpect(Result.m_ExitCode, ==, 0u);
			}

#ifdef DPlatformFamily_macOS
			{
				co_await Repo.f_Run("/usr/bin/xattr", {"-w", "org.malterlib.test", "value", Repo.m_Path / "MTool"}, Repo.m_Path);
				{
					DMibTestPath("Extended Attribute");
					auto Result = co_await Repo.f_Package({"release-package", "--pretend"});
					DMibExpect(Result.m_ExitCode, ==, 0u);
				}

				CStr Configuration = CFile::fs_ReadStringFromFile(Repo.m_Path / "Test.MBuildSystem", true);
				CStr WithMetadata = Configuration.f_Replace("\"PackageName\"", "\"CompressArguments\": [\"-a\", \"--mac-metadata\"], \"PackageName\"");
				DMibAssert(WithMetadata, !=, Configuration);
				Repo.f_Write("Test.MBuildSystem", WithMetadata);
				fg_ExpectRejected("Hidden Entry", "Invalid bootstrap entry name '._MTool'", co_await Repo.f_Package({"release-package", "--pretend"}));
				Repo.f_Write("Test.MBuildSystem", Configuration);
			}
#endif

			Repo.f_Write("MTool", "Another tool");
			fg_ExpectRejected("Changed File", "The SHA-512 digest of 'MTool' differs from the signed digest", co_await Repo.f_Package({"release-package", "--pretend"}));
			Repo.f_Write("MTool", "The tool");

			for (auto pSuffix : {".sig", ".crt", ".tst", ".pq.sig", ".pq.crt"})
			{
				CStr File = Repo.m_Path / (CStr(gc_Contents) + pSuffix);
				auto Data = CFile::fs_ReadFile(File);
				auto Changed = Data;
				Changed[Changed.f_GetLen() / 2] ^= 1;
				CFile::fs_WriteFile(Changed, File);
				fg_ExpectRejected("Changed {}"_f << pSuffix, "The bootstrap package 'MTool.tar.gz' is not valid", co_await Repo.f_Package({"release-package", "--pretend"}));
				CFile::fs_DeleteFile(File);
				fg_ExpectRejected("Missing {}"_f << pSuffix, pSuffix, co_await Repo.f_Package({"release-package", "--pretend"}));
				CFile::fs_WriteFile(Data, File);
			}

			Repo.f_Write(gc_Contents, Contents.f_Replace("TestPlatform", "OtherPlatform"));
			fg_ExpectRejected("Changed List", "Detached signature verification failed", co_await Repo.f_Package({"release-package", "--pretend"}));
			Repo.f_Write(gc_Contents, Contents);

			Repo.f_Write("Extra", "Not signed");
			auto WithExtra = Repo.m_Files;
			WithExtra.f_InsertLast("Extra");
			Repo.f_Configure(WithExtra);
			fg_ExpectRejected("Unsigned File", "The signed list has no regular file named 'Extra'", co_await Repo.f_Package({"release-package", "--pretend"}));

			auto Without = Repo.m_Files;
			Without.f_Remove(Without.f_GetLen() - 1);
			Repo.f_Configure(Without);
			fg_ExpectRejected("Missing File", "The archive is missing the signed file 'LICENSE'", co_await Repo.f_Package({"release-package", "--pretend"}));

			Repo.f_Configure(Repo.m_Files, 7);
			fg_ExpectRejected
				(
					"Other Release"
					, "For MTool.tar.gz, Bootstrap.Version is set to 7, which does not match the release name 'bootstrap/6'"
					, co_await Repo.f_Package({"release-package", "--pretend"})
				)
			;

			Repo.f_Configure(Repo.m_Files, 7, "bootstrap/7");
			fg_ExpectRejected
				(
					"Other Version"
					, "The signed list specifies version 6 for TestPlatform arm64. Expected version 7 for TestPlatform arm64"
					, co_await Repo.f_Package({"release-package", "--pretend"})
				)
			;
			Repo.f_Configure(Repo.m_Files);

			Repo.f_Configure(Repo.m_Files, 6, "bootstrap/6", {CEJsonSorted{"PackageName"_= "Other", "Files"_= _["Missing"], "Compress"_= false}});
			fg_ExpectRejected("Missing Uncompressed File", "Missing file 'Missing' in package Other", co_await Repo.f_Package({"release-package", "--pretend"}));
			Repo.f_Configure(Repo.m_Files);

			CFile::fs_DeleteFile(Repo.m_Path / "mib");
			CFile::fs_CreateSymbolicLink("LICENSE", Repo.m_Path / "mib", EFileAttrib_File, ESymbolicLinkFlag_Relative);
			fg_ExpectRejected("Changed Link", "The archive's symbolic links differ from the signed list", co_await Repo.f_Package({"release-package", "--pretend"}));
			CFile::fs_DeleteFile(Repo.m_Path / "mib");
			Repo.f_Write("mib", "A file");
			fg_ExpectRejected("File instead of Link", "The signed list has no regular file named 'mib'", co_await Repo.f_Package({"release-package", "--pretend"}));
			CFile::fs_DeleteFile(Repo.m_Path / "mib");
#ifndef DPlatformFamily_Windows
			CFile::fs_CreateHardLink(Repo.m_Path / "MTool", Repo.m_Path / "mib");
			fg_ExpectRejected("Hard Link", "'mib' must be a regular file or a symbolic link", co_await Repo.f_Package({"release-package", "--pretend"}));
			CFile::fs_DeleteFile(Repo.m_Path / "mib");
#endif
			CFile::fs_CreateSymbolicLink("MTool", Repo.m_Path / "mib", EFileAttrib_File, ESymbolicLinkFlag_Relative);

			auto Other = fg_CreateChain(CPublicKeySettings_EC_Secp521r1{}, CPublicKeySettings_EC_Secp521r1{});
			auto fRelease = [&]
				{
					Repo.f_Configure(Repo.m_Files);

					return Repo.f_Package({"release-package", "--pretend"});
				}
			;
			Repo.f_WriteRoots(Other.m_Root, Repo.m_PostQuantum.m_Root);
			fg_ExpectRejected("Other Release Root", "Certificate chain check failed", co_await fRelease());

			auto OtherPostQuantum = fg_CreateChain(CPublicKeySettings_SlhDsa_Shake_256f{}, CPublicKeySettings_MlDsa_87{});
			Repo.f_WriteRoots(Repo.m_Classical.m_Root, OtherPostQuantum.m_Root);
			fg_ExpectRejected("Other Post-Quantum Root", "Certificate chain check failed", co_await fRelease());

			Repo.f_WriteRoots(Repo.m_Classical.m_Root, Repo.m_PostQuantum.m_Root, {Other.m_Root});
			fg_ExpectRejected("Other Timestamp Root", "Timestamp certificate chain check failed", co_await fRelease());

			for (auto pRoots : {"SignatureCAs", "PostQuantumCAs", "TimestampCAs"})
			{
				Repo.f_WriteRoots(Repo.m_Classical.m_Root, Repo.m_PostQuantum.m_Root);
				Repo.m_Roots[pRoots].f_Clear();
				fg_ExpectRejected("No {}"_f << pRoots, "SignatureCAs, PostQuantumCAs and TimestampCAs must each list at least one file", co_await fRelease());
			}

			Repo.f_WriteRoots(Repo.m_Classical.m_Root, Repo.m_PostQuantum.m_Root);
			{
				CEJsonSorted Invalid{"PackageName"_= "Invalid.tar.gz", "Files"_= _["Bootstrap.version"]};
				Invalid["Bootstrap"] = Repo.f_Bootstrap("TestPlatform", "arm64");
				Invalid["Bootstrap"].f_RemoveMember("SignatureCAs");
				Repo.f_Configure(Repo.m_Files, 6, "bootstrap/6", {Invalid});
				fg_ExpectRejected("Invalid Settings", "Object is missing 'SignatureCAs'", co_await Repo.f_Package({"release-package", "--pretend"}));
			}

			CFile::fs_DeleteFile(Repo.m_Root / "roots" / Repo.m_Roots["PostQuantumCAs"][0]);
			fg_ExpectRejected("Missing Root File", "Cannot read the trusted roots of package MTool.tar.gz", co_await fRelease());

			Repo.f_WriteRoots(Repo.m_Classical.m_Root, Repo.m_PostQuantum.m_Root);
			Repo.f_Configure({"Bootstrap.version", "MTool", "LICENSE"});
			co_await Repo.f_PrepareAndSign();
			fg_ExpectRejected("No mib", "A bootstrap package must include 'mib'", co_await Repo.f_Package({"release-package", "--pretend"}));

			{
				DMibTestPath("Prepared Again");
				Repo.f_WriteRoots(Repo.m_Classical.m_Root, Repo.m_PostQuantum.m_Root);
				Repo.f_Configure(Repo.m_Files);
				Repo.f_Write("MTool", "Another tool");
				auto Result = co_await Repo.f_Package({"prepare-release-package"});
				DMibExpect(Result.m_ExitCode, ==, 0u);
				DMibExpect(CFile::fs_ReadStringFromFile(Repo.m_Path / gc_Contents, true), ==, Contents.f_Replace(fDigest("The tool"), fDigest("Another tool")));
				DMibExpectFalse(CFile::fs_FileExists(Repo.m_Path / (CStr(gc_Contents) + ".sig")));
			}

			co_return {};
		};

		DMibTestSuite("Bootstrap") -> TCFuture<void>
		{
			auto Capture = co_await (g_CaptureExceptions % "Testing mib with a bootstrap package");
			CBootstrapFixture Repo;
			co_await Repo.f_InitBootstrap();
			auto Files = Repo.f_SignedFiles();

			{
				DMibTestPath("Roots of mib");
				CStr Script = fg_ToStr(fg_ReadEmbedded("Core/mib")).f_Replace("\r\n", "\n");
				auto fScriptRoots = [&](CStr const &_Variable)
					{
						CStr Start = "\n{}='"_f << _Variable;
						aint iStart = Script.f_Find(Start);
						if (iStart < 0)
							DMibError("Cannot find {} in mib"_f << _Variable);

						CStr Value = Script.f_Extract(iStart + Start.f_GetLen());
						Value = Value.f_Left(Value.f_Find("'\n")).f_TrimLeft("\n");

						TCSet<CStr> Roots;
						while (Value)
						{
							CStr End = "-----END CERTIFICATE-----\n";
							aint iEnd = Value.f_Find(End);
							if (iEnd < 0)
								DMibError("{} in mib has something other than certificates"_f << _Variable);

							Roots[Value.f_Left(iEnd + End.f_GetLen())];
							Value = Value.f_Extract(iEnd + End.f_GetLen());
						}

						return Roots;
					}
				;
				auto fFileRoots = [](CStr const &_Type)
					{
						TCSet<CStr> Roots;
						for (auto const &Root : fg_ReadBootstrapRoots(_Type))
							Roots[fg_ToStr(Root)];

						return Roots;
					}
				;

				DMibExpect(fScriptRoots("MalterlibTimestampCAs"), ==, fFileRoots("Timestamp"));

				// Both are empty until signed packages are published
				auto Signature = fScriptRoots("MalterlibReleaseCAs");
				auto PostQuantum = fScriptRoots("MalterlibPostQuantumCAs");
				if (!Signature.f_IsEmpty() || !PostQuantum.f_IsEmpty())
				{
					DMibExpect(Signature, ==, fFileRoots("Signature"));
					DMibExpect(PostQuantum, ==, fFileRoots("PostQuantum"));
				}
			}

			co_await Repo.f_Publish(Files);
			co_await Repo.f_ExpectInstalled("Valid", Repo.m_bPostQuantum ? "Verified both signatures on the bootstrap file list." : "can't verify the post-quantum signature");

			CFile::fs_CreateDirectory(Repo.m_Bootstrap);
			CFile::fs_WriteStringToFile(Repo.m_Bootstrap / "Bootstrap.version", "6\n", false);
			CFile::fs_WriteStringToFile(Repo.m_Bootstrap / "Left", "From an interrupted bootstrap", false);
			co_await Repo.f_ExpectInstalled("Incomplete Directory");

			{
				auto First = Repo.f_Run(Repo.m_Bash, {"-c", "GIT_CONFIG_GLOBAL=\"$HOME/config1\" \"$BASH\" ./mib --help"}, Repo.m_Checkout); // Avoid contention for Git's config lock.
				auto Second = Repo.f_Run(Repo.m_Bash, {"-c", "GIT_CONFIG_GLOBAL=\"$HOME/config2\" \"$BASH\" ./mib --help"}, Repo.m_Checkout);
				auto FirstResult = co_await fg_Move(First);
				auto SecondResult = co_await fg_Move(Second);
				DMibTestPath("Two at the Same Time");
				DMibExpect(FirstResult.m_ExitCode, ==, 3u);
				DMibExpect(SecondResult.m_ExitCode, ==, 3u);
				DMibExpect(CFile::fs_FindFiles(Repo.m_Bootstrap / "*").f_GetLen(), ==, 4u);

				auto Again = co_await Repo.f_Mib();
				{
					DMibTestPath("Already Installed");
					DMibExpect(Again.m_ExitCode, ==, 3u);
					DMibExpect(Again.f_GetCombinedOut().f_Find("Bootstrapping"), <, 0);
				}
				CFile::fs_DeleteDirectoryRecursive(Repo.m_Bootstrap);
			}

			for (auto pVersion : {"OpenSSL 3.0.13 30 Jan 2024", "LibreSSL 3.3.6"})
			{
				Repo.f_FakeOpenSSL(pVersion);
				co_await Repo.f_ExpectInstalled(pVersion, "{} can't verify the post-quantum signature"_f << pVersion);
			}
			if (!Repo.m_bPostQuantum)
			{
				Repo.f_FakeOpenSSL("OpenSSL 3.5.0 8 Apr 2025");
				co_await Repo.f_ExpectRejected("Broken Post-Quantum Support", "post-quantum");
			}
#ifdef DPlatformFamily_macOS
			{
				CStr Real = Repo.m_Environment["REAL_OPENSSL"];
				Repo.m_Environment["REAL_OPENSSL"] = "/usr/bin/openssl";
				Repo.f_FakeOpenSSL("LibreSSL 3.3.6");
				co_await Repo.f_ExpectInstalled("OpenSSL of macOS", "can't verify the post-quantum signature");
				Repo.m_Environment["REAL_OPENSSL"] = Real;
			}
#endif
			Repo.f_FakeOpenSSL("Other 1.0");
			co_await Repo.f_ExpectRejected("Unknown OpenSSL", "Unrecognized openssl version 'Other 1.0'");
			Repo.f_FakeOpenSSL("");
			co_await Repo.f_ExpectRejected("No OpenSSL", "Cannot run openssl to verify the package");
			Repo.m_Environment["PATH"] = Repo.m_Path_Environment;

			Repo.f_Write(Repo.m_ToolName, "Another tool");
			co_await Repo.f_Publish(Files);
			co_await Repo.f_ExpectRejected("Changed File", "The SHA-512 digest of '{}' differs from the signed digest"_f << Repo.m_ToolName);
			Repo.f_Write(Repo.m_ToolName, Repo.m_Tool);

			for (auto pSuffix : {"", ".sig", ".crt", ".tst", ".pq.sig", ".pq.crt"})
			{
				CStr Name = CStr(gc_Contents) + pSuffix;
				auto Without = Files;
				Without.f_Remove(Files.f_Contains(Name));
				co_await Repo.f_Publish(Without);
				co_await Repo.f_ExpectRejected("Missing {}"_f << Name, "The package is missing '{}'"_f << Name);

				if (CStr(pSuffix).f_StartsWith(".pq") && !Repo.m_bPostQuantum)
					continue;

				auto Data = CFile::fs_ReadFile(Repo.m_Path / Name);
				auto Changed = Data;
				Changed[Changed.f_GetLen() / 2] ^= 1;
				CFile::fs_WriteFile(Changed, Repo.m_Path / Name);
				co_await Repo.f_Publish(Files);
				co_await Repo.f_ExpectRejected("Changed {}"_f << Name, "Cannot bootstrap Malterlib: ");
				CFile::fs_WriteFile(Data, Repo.m_Path / Name);
			}

			Repo.f_Write("Extra", "Not signed");
			auto WithExtra = Files;
			WithExtra.f_InsertLast("Extra");
			co_await Repo.f_Publish(WithExtra);
			co_await Repo.f_ExpectRejected("Unsigned File", "The archive entries differ from the signed file list");

			auto Without = Files;
			Without.f_Remove(Files.f_Contains("LICENSE"));
			co_await Repo.f_Publish(Without);
			co_await Repo.f_ExpectRejected("Missing File", "The archive entries differ from the signed file list");

			auto Twice = Files;
			Twice.f_InsertLast("LICENSE");
			co_await Repo.f_Publish(Twice);
			co_await Repo.f_ExpectRejected("Same Name Twice", "The archive contains duplicate entry names");

			CFile::fs_WriteStringToFile(Repo.m_Root / "outside", "Outside", false);
			auto Outside = Files;
			Outside.f_InsertLast("../outside");
			co_await Repo.f_Publish(Outside);
			co_await Repo.f_ExpectRejected("Path to Outside", "Invalid bootstrap entry name '../outside'");

			CFile::fs_CreateDirectory(Repo.m_Path / "directory");
			auto Directory = Files;
			Directory.f_InsertLast("directory");
			co_await Repo.f_Publish(Directory);
			co_await Repo.f_ExpectRejected("Directory", "Invalid bootstrap entry name 'directory/'");

			CFile::fs_DeleteFile(Repo.m_Path / Repo.m_LinkName);
			CFile::fs_CreateSymbolicLink("LICENSE", Repo.m_Path / Repo.m_LinkName, EFileAttrib_File, ESymbolicLinkFlag_Relative);
			co_await Repo.f_Publish(Files);
			co_await Repo.f_ExpectRejected("Changed Link", "The archive entries differ from the signed file list");
			CFile::fs_DeleteFile(Repo.m_Path / Repo.m_LinkName);
#ifndef DPlatformFamily_Windows
			CFile::fs_CreateHardLink(Repo.m_Path / Repo.m_ToolName, Repo.m_Path / Repo.m_LinkName);
			co_await Repo.f_Publish(Files);
			co_await Repo.f_ExpectRejected("Hard Link", "'mib' must be a regular file or a symbolic link");
			CFile::fs_DeleteFile(Repo.m_Path / Repo.m_LinkName);
#endif
			CFile::fs_CreateSymbolicLink(Repo.m_ToolName, Repo.m_Path / Repo.m_LinkName, EFileAttrib_File, ESymbolicLinkFlag_Relative);
			co_await Repo.f_Publish(Files);

			auto Other = fg_CreateChain(CPublicKeySettings_EC_Secp521r1{}, CPublicKeySettings_EC_Secp521r1{});
			Repo.f_WriteScript(Other.m_Root, Repo.m_PostQuantum.m_Root);
			co_await Repo.f_ExpectRejected("Other Release Root", "The package is not signed with a trusted certificate");
			if (Repo.m_bPostQuantum)
			{
				auto OtherPostQuantum = fg_CreateChain(CPublicKeySettings_SlhDsa_Shake_256f{}, CPublicKeySettings_MlDsa_87{});
				Repo.f_WriteScript(Repo.m_Classical.m_Root, OtherPostQuantum.m_Root);
				co_await Repo.f_ExpectRejected("Other Post-Quantum Root", "The package is not signed with a trusted post-quantum certificate");
			}
			Repo.f_WriteScript(Repo.m_Classical.m_Root, Repo.m_PostQuantum.m_Root);
			{
				CStr Script = CFile::fs_ReadStringFromFile(Repo.m_Path / "mib-script", true);
				for (auto const &Root : fg_GetTimestampRoots())
					Script = Script.f_Replace(fg_ToStr(Root), fg_ToStr(Other.m_Root));
				Repo.f_Write("mib-script", Script);
				co_await Repo.f_ExpectRejected("Other Timestamp Roots", "The timestamp is not from a trusted timestamp service");
				Repo.f_WriteScript(Repo.m_Classical.m_Root, Repo.m_PostQuantum.m_Root);
			}

			{
				CStr Contents = CFile::fs_ReadStringFromFile(Repo.m_Path / gc_Contents, true);
				Repo.f_Write(gc_Contents, Contents.f_Replace(Repo.m_Platform, "OtherPlatform"));
				co_await Repo.f_Sign();
				co_await Repo.f_Publish(Files);
				co_await Repo.f_ExpectRejected("Other Platform", "The signed file list has the wrong layout or does not specify bootstrap version");

				Repo.f_Write(gc_Contents, Contents);
				auto OtherKey = fg_CreateChain(CPublicKeySettings_EC_Secp521r1{}, CPublicKeySettings_EC_Secp384r1{});
				fg_Swap(Repo.m_Classical, OtherKey);
				co_await Repo.f_Sign();
				Repo.f_WriteScript(Repo.m_Classical.m_Root, Repo.m_PostQuantum.m_Root);
				co_await Repo.f_Publish(Files);
				co_await Repo.f_ExpectRejected("Other Key Type", "must specify 'ASN1 OID: secp521r1'");
			}

			co_return {};
		};

		DMibTestSuite("Preparation") -> TCFuture<void>
		{
			auto Capture = co_await (g_CaptureExceptions % "Preparing a bootstrap package");
			CPackageFixture Repo;
			co_await Repo.f_Init();
			Repo.f_Write("Bootstrap.version", "6\n");
			Repo.f_Write("MTool", "The tool");

			Repo.f_Configure({"Bootstrap.version", "MTool"}, 7);
			fg_ExpectRejected("Other Version", "Bootstrap.version must contain exactly '7' with at most one trailing newline", co_await Repo.f_Package({"prepare-release-package"}));

			Repo.f_Write("Bootstrap.version", "\xEF\xBB\xBF" "6\n");
			Repo.f_Configure({"Bootstrap.version", "MTool"});
			fg_ExpectRejected("Byte Order Mark", "Bootstrap.version must contain exactly '6' with at most one trailing newline", co_await Repo.f_Package({"prepare-release-package"}));
			Repo.f_Write("Bootstrap.version", "6\n");

			CEJsonSorted Other{"PackageName"_= "Other.tar.gz", "Files"_= _["Bootstrap.version"]};
			Other["Bootstrap"] = Repo.f_Bootstrap("OtherPlatform", "arm64");
			Repo.f_Configure({"Bootstrap.version", "MTool"}, 6, "bootstrap/6", {Other});
			fg_ExpectRejected("Different Packages", "must have the same files and Bootstrap settings", co_await Repo.f_Package({"prepare-release-package"}));

			{
				DMibTestPath("Same Package in Other Order");
				CEJsonSorted Same{"PackageName"_= "Same.tar.gz", "Files"_= _["MTool", "Bootstrap.version"]};
				Same["Bootstrap"] = Repo.f_Bootstrap("TestPlatform", "arm64");
				Repo.f_Configure({"Bootstrap.version", "MTool"}, 6, "bootstrap/6", {Same});
				auto Result = co_await Repo.f_Package({"prepare-release-package"});
				DMibExpect(Result.m_ExitCode, ==, 0u);
				CFile::fs_DeleteFile(Repo.m_Path / gc_Contents);
			}

			Repo.f_Configure({"MTool"});
			fg_ExpectRejected("No Version", "The package has no Bootstrap.version", co_await Repo.f_Package({"prepare-release-package"}));

			Repo.f_Configure({"Bootstrap.version", "MTool", "sub/file"});
			fg_ExpectRejected("Subdirectory", "Invalid bootstrap entry name 'sub/file'", co_await Repo.f_Package({"prepare-release-package"}));

			CFile::fs_CreateSymbolicLink("../outside", Repo.m_Path / "mib", EFileAttrib_File, ESymbolicLinkFlag_Relative);
			Repo.f_Configure({"Bootstrap.version", "MTool", "mib"});
			fg_ExpectRejected("Link to Outside", "Symbolic link 'mib' must point to a packaged file. Invalid target '../outside'", co_await Repo.f_Package({"prepare-release-package"}));
			DMibExpectFalse(CFile::fs_FileExists(Repo.m_Path / gc_Contents));

#ifndef DPlatformFamily_Windows
			{
				DMibTestPath("Sign Command");
				Repo.f_Configure({"Bootstrap.version", "MTool"});
				Repo.f_Write("sign", "#!/bin/sh\necho \"$@\" > \"$(dirname \"$0\")/arguments\"\nfor s in $SUFFIXES; do : > \"$(dirname \"$0\")/MToolBootstrapPackage.bound.json$s\"; done\n");
				TCVector<CStr> Params{"prepare-release-package", "--sign-command", "[\"{}\", \"--authority\", \"test\"]"_f << Repo.f_ShellScriptTool(Repo.m_Path / "sign")};
				Repo.m_Environment["SUFFIXES"] = ".sig .crt .tst .pq.sig";
				fg_ExpectRejected("Missing Signature File", "did not write 'MToolBootstrapPackage.bound.json.pq.crt'", co_await Repo.f_Package(Params));

				Repo.m_Environment["SUFFIXES"] = ".sig .crt .tst .pq.sig .pq.crt";
				auto Result = co_await Repo.f_Package(Params);
				DMibExpect(Result.m_ExitCode, ==, 0u);
				DMibExpect
					(
						CFile::fs_ReadStringFromFile(Repo.m_Path / "arguments", true)
						, ==
						, CStr("--code-signing-manager-sign-files --authority test --format detached --input {}\n"_f << Repo.m_Path / gc_Contents)
					)
				;
			}
#endif

			co_return {};
		};
	}

	DMibTestRegister(CBootstrapPackage_Tests, Malterlib::Tool);
}
