// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_TestHelpers.h"

#include <Mib/Cryptography/Hashes/SHA>
#include <Mib/Encoding/Base64>

namespace NMib::NTool
{
	using namespace NTestHelpers;

	namespace
	{
		// A local NuGet source and Visual Studio channel, whose packages setup-windows installs to Root in the test's directory
		struct CWindowsPackages : CAllowUnsafeThis
		{
			CWindowsPackages(CRepositoryFixture &_Repo);

			CStr f_URL(CStr const &_File) const;
			void f_WriteJson(CStr const &_File, CEJsonSorted const &_Json) const;
			TCFuture<CStr> f_CreateArchive(CStr _File, TCMap<CStr, CStr> _Files);
			TCFuture<void> f_AddNuGet(CStr _Name, CStr _Version, TCMap<CStr, CStr> _Files);
			TCFuture<void> f_AddVisualStudio(CStr _Name, CStr _Version, TCMap<CStr, CStr> _Files);
			CStr f_Configuration(CStr const &_Packages, CStr const &_Extra = {}) const;
			CEJsonSorted f_State() const;
			TCSet<CStr> f_InstalledFiles() const;

			CRepositoryFixture &m_Repo;
			CEJsonSorted m_Manifest;
			CStr m_Source;
			CStr m_Root;
		};

		CWindowsPackages::CWindowsPackages(CRepositoryFixture &_Repo)
			: m_Repo(_Repo)
			, m_Source(_Repo.m_Root / "source")
			, m_Root(_Repo.m_Root / "Root")
		{
			m_Manifest["packages"] = EJsonType_Array;

			CEJsonSorted PackageBase{"@type"_= "PackageBaseAddress/3.0.0", "@id"_= f_URL("packages/")};
			CEJsonSorted Registrations{"@type"_= "RegistrationsBaseUrl", "@id"_= f_URL("registrations/")};
			f_WriteJson("index.json", {"resources"_= _[PackageBase, Registrations]});

			f_WriteJson("channel.json", {"channelItems"_= _[CEJsonSorted{"type"_= "Manifest", "payloads"_= _[CEJsonSorted{"url"_= f_URL("manifest.json")}]}]});
			f_WriteJson("manifest.json", m_Manifest);
		}

		CStr CWindowsPackages::f_URL(CStr const &_File) const
		{
			return "file://" + (m_Source / _File);
		}

		void CWindowsPackages::f_WriteJson(CStr const &_File, CEJsonSorted const &_Json) const
		{
			CFile::fs_CreateDirectoryForFile(m_Source / _File);
			CFile::fs_WriteStringToFile(m_Source / _File, _Json.f_ToString(), false);
		}

		TCFuture<CStr> CWindowsPackages::f_CreateArchive(CStr _File, TCMap<CStr, CStr> _Files)
		{
			CStr Contents = m_Repo.m_Root / "contents" / CFile::fs_GetFile(_File);
			if (CFile::fs_FileExists(Contents))
				CFile::fs_DeleteDirectoryRecursive(Contents);

			for (auto &FileContents : _Files)
			{
				CStr File = Contents / _Files.fs_GetKey(FileContents);
				CFile::fs_CreateDirectoryForFile(File);
				CFile::fs_WriteStringToFile(File, FileContents, false);
			}

			CStr Archive = m_Source / _File;
			CFile::fs_CreateDirectoryForFile(Archive);
			auto Result = co_await m_Repo.f_Run(m_Repo.m_ToolDirectory / ("bsdtar" + CFile::mc_ExecutableExtension), {"-cf", Archive, "--format", "zip", "-C", Contents, "."}, m_Repo.m_Root);
			if (Result.m_ExitCode)
				co_return DMibErrorInstance("Failed to create '{}': {}"_f << Archive << Result.f_GetCombinedOut());

			co_return Archive;
		}

		TCFuture<void> CWindowsPackages::f_AddNuGet(CStr _Name, CStr _Version, TCMap<CStr, CStr> _Files)
		{
			CStr ID = _Name.f_LowerCase();
			CStr Archive = co_await f_CreateArchive("packages/{}/{}/{}.{}.nupkg"_f << ID << _Version << ID << _Version, _Files);
			auto Digest = CFile::fs_GetFileChecksum_SHA512(Archive);

			f_WriteJson("registrations/{}/{}.json"_f << ID << _Version, {"catalogEntry"_= f_URL("catalog/{}.{}.json"_f << ID << _Version)});
			f_WriteJson
				(
					"catalog/{}.{}.json"_f << ID << _Version
					,
					{
						"packageHashAlgorithm"_= "SHA512"
						, "packageHash"_= fg_Base64Encode(CByteVector(Digest.f_GetData(), Digest.mc_Size))
						, "packageSize"_= int64(CFile::fs_GetFileSize(Archive))
					}
				)
			;

			co_return {};
		}

		TCFuture<void> CWindowsPackages::f_AddVisualStudio(CStr _Name, CStr _Version, TCMap<CStr, CStr> _Files)
		{
			CStr File = "vs/{}.vsix"_f << _Name;
			CStr Archive = co_await f_CreateArchive(File, _Files);

			CEJsonSorted Payload
				{
					"url"_= f_URL(File)
					, "sha256"_= CFile::fs_GetFileChecksum_SHA256(Archive).f_GetString()
					, "size"_= int64(CFile::fs_GetFileSize(Archive))
				}
			;
			CEJsonSorted Package{"id"_= _Name, "version"_= _Version, "payloads"_= _[Payload]};

			auto &Packages = m_Manifest["packages"].f_Array();
			for (umint iPackage = 0; iPackage < Packages.f_GetLen(); ++iPackage)
			{
				if (Packages[iPackage]["id"].f_String() == _Name)
				{
					Packages.f_Remove(iPackage);
					break;
				}
			}
			Packages.f_Insert(fg_Move(Package));
			f_WriteJson("manifest.json", m_Manifest);

			co_return {};
		}

		// The declarations of Core's Shared_WindowsSetup.MSettings that the command reads, for a build system that doesn't import Core
		CStr CWindowsPackages::f_Configuration(CStr const &_Packages, CStr const &_Extra) const
		{
			auto fString = [](CStr const &_Value)
				{
					return CEJsonSorted(_Value).f_ToString().f_Trim();
				}
			;

			CStr Configuration = "Property\n{\n";
			Configuration += "\tMalterlibWindowsSetup_Directory: string = " + fString(m_Root) + "\n";
			Configuration += "\tMalterlibWindowsSetup_NuGetSource: string = " + fString(f_URL("index.json")) + "\n";
			Configuration += "\tMalterlibWindowsSetup_VisualStudioChannel: string = " + fString(f_URL("channel.json")) + "\n";
			Configuration += "\tMalterlibWindowsSetup_Packages: [{Source: string, Name: string, Version: string, Paths: [{From: string, To: string}]}] = []\n";
			Configuration += "\tMalterlibWindowsSetup_Licenses: [{Name: string, URL: string}] = [{Name: \"Test license\", URL: \"https://license.invalid\"}]\n";
			Configuration += "\tMalterlibWindowsSetup_CaseAliasDirectories: [string] = [\"Kits/*/Include\"]\n";
			Configuration += "\tMalterlibWindowsSetup_CaseAliases: [string] = [\"WINDOWS.H\"]\n";
			Configuration += _Packages;
			Configuration += "}\n";

			return Configuration + _Extra;
		}

		CEJsonSorted CWindowsPackages::f_State() const
		{
			return CEJsonSorted::fs_FromString(CFile::fs_ReadStringFromFile(m_Root / "WindowsSetup.json", true));
		}

		// Files only, without the links that a case sensitive file system gets
		TCSet<CStr> CWindowsPackages::f_InstalledFiles() const
		{
			TCSet<CStr> Files;
			for (auto &File : CFile::fs_FindFiles(CFile::CFindFilesOptions(m_Root / "*", true)))
			{
				if (File.m_Attribs & (EFileAttrib_Directory | EFileAttrib_Link))
					continue;

				CStr Path = CFile::fs_MakePathRelative(File.m_Path, m_Root);
				if (!Path.f_StartsWith(".") && Path != "WindowsSetup.json")
					Files[Path];
			}

			return Files;
		}

		CStr fg_Package(CStr const &_Source, CStr const &_Name, CStr const &_Version, CStr const &_Paths)
		{
			return "\tMalterlibWindowsSetup_Packages =+ {{Source: \"{}\", Name: \"{}\", Version: \"{}\", Paths: [{}]}\n"_f << _Source << _Name << _Version << _Paths;
		}
	}

	struct CSetupWindows_Tests : CTest
	{
		void f_DoTests();
	};

	void CSetupWindows_Tests::f_DoTests()
	{
		DMibTestSuite("SetupWindows") -> TCFuture<void>
		{
			CRepositoryFixture Repo;
			co_await Repo.f_Init();

			CWindowsPackages Packages(Repo);
			co_await Packages.f_AddNuGet
				(
					"Test.SDK"
					, "1.2.3"
					,
					{
						{"c/Include/Windows.h", "#include \"WinDef.h\"\n# include <Sub\\Types.h>\n"}
						, {"c/Include/windef.h", "windef"}
						, {"c/Include/sub/types.h", "#include \"Beside.h\"\n"}
						, {"c/Include/sub/beside.h", "beside"}
						, {"c/With%20Space/a%2Bb.h", "encoded"}
						, {"c/Lib/ARM64/Kernel32.Lib", "kernel32"}
						, {"build/Test.props", "left out"}
					}
				)
			;
			co_await Packages.f_AddVisualStudio("Test.CRT.base", "14.1", {{"Contents/VC/include/vector", "vector"}, {"manifest.json", "left out"}});

			// The packages come from different places of the build system, one of them twice, and one with a condition that doesn't hold
			CStr RuntimePackage = fg_Package("VisualStudio", "Test.CRT.base", "", "{From: \"Contents/VC\", To: \"VC\"}");
			CStr SDK = fg_Package("NuGet", "Test.SDK", "1.2.3", "{From: \"c/Lib/arm64\", To: \"Kits/10/Lib/arm64\"}, {From: \"c\", To: \"Kits/10\"}");
			CStr Extra = "Property\n{\n" + RuntimePackage + SDK + "}\n";
			Extra += "Property\n{\n\t!!HostPlatformFamily \"None\"\n" + fg_Package("NuGet", "Test.Missing", "1.0", "{From: \"c\", To: \"Missing\"}") + "}\n";

			CCheckoutFixture Checkout(Repo);
			co_await Checkout.f_Init({}, Packages.f_Configuration(RuntimePackage, Extra));

			auto fConfigure = [&](CStr const &_Packages)
				{
					Repo.f_Write("Test.MBuildSystem", Checkout.f_Configuration({}, Packages.f_Configuration(_Packages), {}));
				}
			;

			TCSet<CStr> const Expected
				{
					"Kits/10/Include/Windows.h"
					, "Kits/10/Include/sub/beside.h"
					, "Kits/10/Include/sub/types.h"
					, "Kits/10/Include/windef.h"
					, "Kits/10/Lib/arm64/Kernel32.Lib"
					, "Kits/10/With Space/a+b.h"
					, "VC/include/vector"
				}
			;

			DMibTestCategory("Pretend") -> TCFuture<void>
			{
				CStr Output = co_await Checkout.f_MibSucceeds({"setup-windows", "--pretend"});
				DMibExpect(Output.f_Find("Would install Test.SDK 1.2.3"), >=, 0);
				DMibExpect(Output.f_Find("Would install Test.CRT.base 14.1"), >=, 0);
				DMibExpect(Output.f_Find("Test.Missing"), <, 0);
				DMibExpect(Output.f_Find("2 packages, "), >=, 0);
				DMibExpectFalse(CFile::fs_FileExists(Packages.m_Root));

				co_return {};
			};

			DMibTestCategory("Licenses") -> TCFuture<void>
			{
				auto Result = co_await Checkout.f_Mib({"setup-windows"});
				DMibExpect(Result.m_ExitCode, !=, 0);
				DMibExpect(Result.f_GetCombinedOut().f_Find("Test license: https://license.invalid"), >=, 0);
				DMibExpect(Result.f_GetCombinedOut().f_Find("--accept-licenses"), >=, 0);
				DMibExpect(Packages.f_InstalledFiles(), ==, TCSet<CStr>());
				DMibExpectFalse(CFile::fs_FileExists(Packages.m_Root / "WindowsSetup.json"));

				co_return {};
			};

			DMibTestCategory("Install") -> TCFuture<void>
			{
				co_await Checkout.f_MibSucceeds({"setup-windows", "--accept-licenses"});
				DMibExpect(Packages.f_InstalledFiles(), ==, Expected);
				DMibExpect(CFile::fs_ReadStringFromFile(Packages.m_Root / "VC/include/vector", true), ==, "vector");
				DMibExpect(Packages.f_State()["Packages"]["Test.CRT.base"]["Version"].f_String(), ==, "14.1");
				DMibExpectFalse(CFile::fs_FileExists(Packages.m_Root / ".temp"));

				// As includes spell them: through a link on a case sensitive file system, and by itself on others
				TCMap<CStr, CStr> const Includes
					{
						{"windows.h", "Windows.h"}
						, {"WINDOWS.H", "Windows.h"}
						, {"WinDef.h", "windef.h"}
						, {"Sub/Types.h", "sub/types.h"}
						, {"sub/Types.h", "sub/types.h"}
						, {"sub/Beside.h", "sub/beside.h"}
					}
				;
				for (auto &Actual : Includes)
				{
					CStr Name = Includes.fs_GetKey(Actual);
					DMibTestPath(Name);
					CStr Directory = Packages.m_Root / "Kits/10/Include";
					DMibExpect(CFile::fs_ReadStringFromFile(Directory / Name, true), ==, CFile::fs_ReadStringFromFile(Directory / Actual, true));
				}

				co_return {};
			};

			DMibTestCategory("UpToDate") -> TCFuture<void>
			{
				// The licenses were accepted for this root, and there is nothing to install
				CStr Output = co_await Checkout.f_MibSucceeds({"setup-windows"});
				DMibExpect(Output.f_Find("Downloading"), <, 0);
				DMibExpect(Output.f_Find("are up to date"), >=, 0);

				co_return {};
			};

			DMibTestCategory("Update") -> TCFuture<void>
			{
				co_await Packages.f_AddVisualStudio("Test.CRT.base", "14.2", {{"Contents/VC/include/vector", "new vector"}});

				CStr Output = co_await Checkout.f_MibSucceeds({"setup-windows"});
				DMibExpect(Output.f_Find("Installed Test.CRT.base 14.2"), >=, 0);
				DMibExpect(Output.f_Find("Test.SDK"), <, 0);
				DMibExpect(CFile::fs_ReadStringFromFile(Packages.m_Root / "VC/include/vector", true), ==, "new vector");

				co_return {};
			};

			DMibTestCategory("CorruptDownload") -> TCFuture<void>
			{
				co_await Packages.f_AddVisualStudio("Test.CRT.base", "14.3", {{"Contents/VC/include/vector", "corrupt"}});
				CFile::fs_WriteStringToFile(Packages.m_Source / "vs/Test.CRT.base.vsix", "corrupt", false);

				auto Result = co_await Checkout.f_Mib({"setup-windows"});
				DMibExpect(Result.m_ExitCode, !=, 0);
				DMibExpect(Result.f_GetCombinedOut().f_Find("The download of Test.CRT.base 14.3 has the hash"), >=, 0);
				DMibExpect(CFile::fs_ReadStringFromFile(Packages.m_Root / "VC/include/vector", true), ==, "new vector");
				DMibExpect(Packages.f_State()["Packages"]["Test.CRT.base"]["Version"].f_String(), ==, "14.2");

				// The package is installed once its download is right again
				co_await Packages.f_AddVisualStudio("Test.CRT.base", "14.3", {{"Contents/VC/include/vector", "repaired"}});
				co_await Checkout.f_MibSucceeds({"setup-windows"});
				DMibExpect(CFile::fs_ReadStringFromFile(Packages.m_Root / "VC/include/vector", true), ==, "repaired");

				co_return {};
			};

			DMibTestCategory("Errors") -> TCFuture<void>
			{
				auto fFails = [&](CStr _Packages, CStr _Error) -> TCUnsafeFuture<void>
					{
						DMibTestPath(_Error);
						fConfigure(_Packages);
						auto Result = co_await Checkout.f_Mib({"setup-windows"});
						DMibExpect(Result.m_ExitCode, !=, 0);
						DMibExpect(Result.f_GetCombinedOut().f_Find(_Error), >=, 0);

						co_return {};
					}
				;

				co_await fFails(fg_Package("VisualStudio", "Test.Unknown.base", "", "{From: \"Contents\", To: \"VC\"}"), "doesn't have these packages: Test.Unknown.base");
				co_await fFails(fg_Package("NuGet", "Test.SDK", "1.2.3", "{From: \"none\", To: \"Kits\"}"), "The package Test.SDK 1.2.3 has no files in 'none'");
				co_await fFails(fg_Package("NuGet", "Test.SDK", "1.2.3", "{From: \"c\", To: \"../Outside\"}"), "has an invalid path: 'c' to '../Outside'");
				co_await fFails(fg_Package("NuGet", "Test.SDK", "", "{From: \"c\", To: \"Kits\"}"), "needs a name, and a version only when it is from NuGet");
				co_await fFails(SDK + fg_Package("NuGet", "Test.SDK", "1.2.4", "{From: \"c\", To: \"Kits/10\"}"), "The Windows setup package Test.SDK is defined in different ways");

				co_await Packages.f_AddNuGet("Test.Escape", "1.0", {{"c/%2E%2E/%2E%2E/escaped.h", "escaped"}});
				co_await fFails(fg_Package("NuGet", "Test.Escape", "1.0", "{From: \"c\", To: \"Kits\"}"), "has a file with an invalid name");
				DMibExpectFalse(CFile::fs_FileExists(Repo.m_Root / "escaped.h"));

				co_return {};
			};

			co_return {};
		};
	}

	DMibTestRegister(CSetupWindows_Tests, Malterlib::Tool);
}
