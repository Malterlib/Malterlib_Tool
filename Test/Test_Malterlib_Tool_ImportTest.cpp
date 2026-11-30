// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_TestHelpers.h"

namespace NMib::NTool
{
	using namespace NTestHelpers;

	namespace
	{
		// Find the checkout from the source path recorded in the test binary. Return empty if the checkout is missing.
		CStr fg_ImportTestSourceRoot()
		{
			CStr ThisFile = CFile::fs_GetExpandedPath(CStr(DMibPFile));
			CStr Root = CFile::fs_GetPath(CFile::fs_GetPath(CFile::fs_GetPath(CFile::fs_GetPath(ThisFile))));
			if (!CFile::fs_FileExists(Root / "Malterlib.MBuildSystem") || !CFile::fs_FileExists(Root / "Malterlib/Tool/Test/ImportTest/ImportTest.MHeader"))
				return {};

			return Root;
		}

		// Locate Out by scanning two levels because Windows can shorten both directory names.
		CStr fg_ImportTestCompiledFiles(CStr const &_Root)
		{
			for (auto &Base : CFile::fs_FindFiles(_Root / "*", EFileAttrib_Directory))
			{
				for (auto &Directory : CFile::fs_FindFiles(Base / "*", EFileAttrib_Directory))
				{
					if (CFile::fs_FileExists(Directory / "Out", EFileAttrib_Directory))
						return Directory;
				}
			}

			return {};
		}

		// Build only case programs and the standalone library for case 129. The whole workspace includes the
		// DriverKit library in case 220b, which only needs interface generation.
		TCVector<CStr> fg_ImportTestPrograms(CStr const &_NinjaFile)
		{
			TCVector<CStr> Programs;
			for (auto &Line : CFile::fs_ReadStringFromFile(_NinjaFile, true).f_SplitLine())
			{
				if (!Line.f_StartsWith("build Com_ImportTestNative") && !Line.f_StartsWith("build Lib_ImportTestLib129 "))
					continue;

				CStr Name = Line.f_Extract(6, Line.f_Find(" :") - 6);
				if (Name.f_Find("$") < 0)
					Programs.f_Insert(Name);
			}

			return Programs;
		}
	}

	struct CImportTestMarker
	{
		ch8 const *m_pTarget;
		ch8 const *m_pFile;
	};

	constexpr CImportTestMarker gc_ImportTestMarkers[] =
		{
			{"Com_ImportTestNative86", "PreLink86.marker"}
			, {"Com_ImportTestNative103", "PreLink103.marker"}
			, {"Com_ImportTestNative105", "PreLink105.marker"}
			, {"Lib_ImportTestLib129", "PreLink129.marker"}
			, {"Com_ImportTestNative172", "PreLink172.marker"}
			, {"Com_ImportTestNative190", "PreLink190.marker"}
			, {"Com_ImportTestNative194", "PreLink194.marker"}
			, {"Lib_ImportTestLib206", "PostBuild206.marker"}
		}
	;

	struct CImportTest_Tests : CTest
	{
		void f_DoTests();
	};

	void CImportTest_Tests::f_DoTests()
	{
		// Import the source checkout's build system to exercise its production rules and toolchains.
		DMibTestSuite(CTestCategory("ImportTest") << CTestGroup("Manual")) -> TCFuture<void>
		{
			auto Capture = co_await (g_CaptureExceptions % "Testing the ImportTest");

			CStr SourceRoot = fg_ImportTestSourceRoot();
			if (SourceRoot.f_IsEmpty())
			{
				DMibConOut("{}\n", "Skipping the ImportTest: the source tree that the tests were built from is not available");
				co_return {};
			}

			CRepositoryFixture Repo;
			co_await Repo.f_Init();
			Repo.m_Environment["MalterlibDisableGlobalUserSettings"] = "true";
			Repo.m_Environment["MalterlibBuildShowProgress"] = "false";
			// Regeneration during the build must use the test settings and skip repository updates.
			Repo.m_Environment["Malterlib_SkipUpdate"] = "true";
			Repo.m_Environment["Malterlib_UseUserSettings"] = "true";
			Repo.m_Environment.f_Remove("MalterlibRepositoryHardReset");

			// MTool invokes its sibling MToolCMake for imports. Generated builds invoke its sibling mib to regenerate.
			CStr ToolDirectory = Repo.m_Root / "Tool";
			CFile::fs_CreateDirectory(ToolDirectory);
			CStr TestMTool = Repo.m_ToolDirectory / ("MTool" + CFile::mc_ExecutableExtension);
			for (auto pName : {"MTool", "MToolCMake", "mib"})
				CFile::fs_CreateHardLink(TestMTool, ToolDirectory / (pName + CFile::mc_ExecutableExtension));

			CStr BuildSystemFile = Repo.m_Root / "ImportTest.MBuildSystem";
			CFile::fs_WriteStringToFile
				(
					BuildSystemFile
					, "Import \"{}\"\nImport \"{}\"\n"_f << (SourceRoot / "Malterlib.MBuildSystem") << (SourceRoot / "Malterlib/Tool/Test/ImportTest/ImportTest.MHeader")
					, false
				)
			;

			// Generate Ninja first because its build file supplies the target list for every generator.
			struct CGenerator
			{
				CStr m_Name;
				CStr m_Settings;
				CStr m_BuildPath; // Prepend to PATH while building.
			};

			TCVector<CGenerator> Generators = {{"Ninja", "", ""}};
#if defined(DPlatformFamily_macOS)
			// Require full Xcode. Xcode 27 needs a macOS 12 or later deployment target, and mib needs schemes for the case targets.
			{
				auto XcodeSelect = co_await Repo.f_RunWithStdIn("/usr/bin/xcode-select", {"-p"}, Repo.m_Root, {});
				if (XcodeSelect.m_ExitCode == 0 && XcodeSelect.f_GetStdOut().f_Find(".app/") >= 0)
					Generators.f_Insert({"Xcode", "\tMalterlibMinSupportedMacOSVersion \"12.00\"\n\tMalterlibAllSchemes true\n", ""});
			}
#elif defined(DPlatformFamily_Windows)
			// mib looks for MSBuild on PATH, which a Developer Command Prompt usually sets.
			{
				CStr VSWhere = "C:/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe";
				if (CFile::fs_FileExists(VSWhere, EFileAttrib_File))
				{
					auto Installation = co_await Repo.f_RunWithStdIn(VSWhere, {"-products", "*", "-version", "[17.0,18.0)", "-property", "installationPath"}, Repo.m_Root, {});
					auto Lines = Installation.f_GetStdOut().f_SplitLine();
					CStr MSBuildDirectory = (Lines.f_IsEmpty() ? CStr() : CStr(Lines[0].f_Trim())).f_Replace("\\", "/") / "MSBuild/Current/Bin/amd64";
					if (Installation.m_ExitCode == 0 && CFile::fs_FileExists(MSBuildDirectory / "MSBuild.exe", EFileAttrib_File))
						Generators.f_Insert({"VisualStudio2022", "", MSBuildDirectory});
				}
			}
#endif

			TCVector<CStr> Configuration;
			TCVector<CStr> Programs;
			TCVector<CStr> DeployingPrograms;

			for (auto &Generator : Generators)
			{
				DMibTestPath(Generator.m_Name);

				CStr OutputDirectory = Repo.m_Root / "BuildSystem" / Generator.m_Name;
				CStr CompiledFiles = Repo.m_Root / "CompiledFiles" / Generator.m_Name;
				CFile::fs_CreateDirectory(OutputDirectory);
				CFile::fs_WriteStringToFile
					(
						OutputDirectory / "UserSettings.MSettings"
						, "Property\n{\n\tMalterlibGenerateWorkspaces [\"ImportTest\"]\n\tMalterlibCompiledFiles \"" + CompiledFiles + "/\"\n"
						// Avoid overwriting the checkout's editor and debugger settings or the user's ~/.lldbinit.
						"\tMalterlibUseDefaultClangDFile false\n\tMalterlibUseDefaultLLDBInitFile false\n\tMalterlibDebugConfigureLLDBScript false\n" + Generator.m_Settings + "}\n"
						, false
					)
				;

				{
					DMibTestPath("Generate");

					// The build system reads Git state from the working directory.
					auto Result = co_await Repo.f_RunWithStdIn
						(
							ToolDirectory / ("mib" + CFile::mc_ExecutableExtension)
							,
							{
								"generate"
								, "--no-color"
								, "--build-system"
								, BuildSystemFile
								, "--base-directory"
								, SourceRoot
								, "--generator"
								, Generator.m_Name
								, "--output-directory"
								, OutputDirectory
								, "--no-use-cached-environment"
								, "--use-user-settings"
								, "--skip-update"
								, "--no-signal-changed"
								, "ImportTest"
							}
							, SourceRoot
							, CStr()
						)
					;
					DMibAssert(Result.m_ExitCode, ==, 0u)(Result.f_GetCombinedOut());
				}

				if (Programs.f_IsEmpty())
				{
					auto ConfigurationDirectories = CFile::fs_FindFiles(OutputDirectory / "ImportTest/*", EFileAttrib_Directory);
					DMibAssert(ConfigurationDirectories.f_GetLen(), ==, 1u);
					CStr ConfigurationName = CFile::fs_GetFile(ConfigurationDirectories[0]);
					Configuration = ConfigurationName.f_Split(" ");
					DMibAssert(Configuration.f_GetLen(), ==, 3u)(ConfigurationName);

					CStr NinjaFile = ConfigurationDirectories[0] / "build.ninja";
					Programs = fg_ImportTestPrograms(NinjaFile);
					DMibAssertFalse(Programs.f_IsEmpty());

					// The case target list includes libraries with program names. Only targets with a Deployed directory are runnable here.
					CStr NinjaContents = CFile::fs_ReadStringFromFile(NinjaFile, true);
					for (auto &Program : Programs)
					{
						if (NinjaContents.f_Find(CStr("/Out/{}/{}/{}/{}/Deployed/"_f << Program << Configuration[0] << Configuration[1] << Configuration[2])) >= 0)
							DeployingPrograms.f_Insert(Program);
					}
					DMibAssertFalse(DeployingPrograms.f_IsEmpty());
				}

				// Ordering the runtime dependency in case 114 creates a cycle in Xcode and Visual Studio.
				// Case 198 requires FirstObjects, which the fixture sets only for Ninja.
				// MSBuild needs the solution folder to address library 129, and mib passes only the target name.
				TCVector<CStr> GeneratorPrograms;
				for (auto &Program : Programs)
				{
					if (Generator.m_Name == "Ninja")
						GeneratorPrograms.f_Insert(Program);
					else if (Program.f_EndsWith("114") || Program == "Com_ImportTestNative198")
						continue;
					else if (!Generator.m_Name.f_StartsWith("VisualStudio") || !Program.f_StartsWith("Lib_"))
						GeneratorPrograms.f_Insert(Program);
				}

				{
					DMibTestPath("Build");

					CStr OriginalPath = Repo.m_Environment["PATH"];
					auto RestorePath = g_OnScopeExit / [&]
						{
							Repo.m_Environment["PATH"] = OriginalPath;
						}
					;
					if (!Generator.m_BuildPath.f_IsEmpty())
						Repo.m_Environment["PATH"] = Generator.m_BuildPath.f_Replace("/", "\\") + ";" + OriginalPath;

					auto Result = co_await Repo.f_RunWithStdIn
						(
							Repo.m_Shell
							,
							{
								SourceRoot / "mib"
								, "build-target"
								, "--output-directory"
								, OutputDirectory
								, "ImportTest"
								, CStr::fs_Join(GeneratorPrograms, ",")
								, Configuration[0]
								, Configuration[1]
								, Configuration[2]
							}
							, SourceRoot
							, CStr()
						)
					;
					DMibAssert(Result.m_ExitCode, ==, 0u)(Result.f_GetCombinedOut());
				}

				CStr WorkspaceCompiledFiles = fg_ImportTestCompiledFiles(CompiledFiles);
				DMibAssertFalse(WorkspaceCompiledFiles.f_IsEmpty())(CompiledFiles);

				for (auto &Program : DeployingPrograms)
				{
					if (GeneratorPrograms.f_Contains(Program) < 0)
						continue;

					DMibTestPath(Program);

					CStr Deployed = WorkspaceCompiledFiles / "Out" / Program / Configuration[0] / Configuration[1] / Configuration[2] / "Deployed";
					auto Executables = CFile::fs_FindFiles(Deployed / "ImportTestNative*", EFileAttrib_File);
					DMibAssert(Executables.f_GetLen(), ==, 1u)(Deployed);

					auto Result = co_await Repo.f_RunWithStdIn(Executables[0], {}, Deployed, {});
					DMibExpect(Result.m_ExitCode, ==, 0u)(Result.f_GetCombinedOut());
				}

				// Imported programs also check their build settings. The build already exercises tool87 with its required argument.
				TCVector<CStr> ImportedPrograms;
				for (auto &TargetDirectory : CFile::fs_FindFiles(WorkspaceCompiledFiles / "Out/Com_t_*", EFileAttrib_Directory))
					ImportedPrograms.f_Insert(CFile::fs_FindFiles(TargetDirectory / Configuration[0] / Configuration[1] / Configuration[2] / "*", EFileAttrib_File));
#ifdef DPlatformFamily_macOS
				for (auto &TargetDirectory : CFile::fs_FindFiles(WorkspaceCompiledFiles / "Out/Exe_t_*", EFileAttrib_Directory))
				{
					for (auto &Bundle : CFile::fs_FindFiles(TargetDirectory / Configuration[0] / Configuration[1] / Configuration[2] / "*.app", EFileAttrib_Directory))
						ImportedPrograms.f_Insert(CFile::fs_FindFiles(Bundle / "Contents/MacOS/*", EFileAttrib_File));
				}
#endif

				for (auto &Executable : ImportedPrograms)
				{
#ifdef DPlatformFamily_Windows
					if (CFile::fs_GetExtension(Executable) != "exe")
						continue;
#else
					CStr Extension = CFile::fs_GetExtension(Executable);
					if ((CFile::fs_GetAttributes(Executable) & EFileAttrib_UserExecute) == EFileAttrib_None || Extension == "dylib" || Extension == "so")
						continue;
#endif
					if (CFile::fs_GetFileNoExt(Executable) == "tool87")
						continue;

					DMibTestPath(CFile::fs_MakePathRelative(Executable, WorkspaceCompiledFiles / "Out"));
					CStr OutputDirectory = CFile::fs_GetPath(Executable);
#ifdef DPlatformFamily_macOS
					// Deployment signs the case programs. Imported programs run from the link output and need their own signature.
					co_await Repo.f_RunWithStdIn("/usr/bin/codesign", {"-f", "-s", "-", Executable}, OutputDirectory, {});
#endif
					auto Result = co_await Repo.f_RunWithStdIn(Executable, {}, OutputDirectory, {});
					DMibExpect(Result.m_ExitCode, ==, 0u)(Result.f_GetCombinedOut());
				}

				// These scripts prove they ran by writing a marker. Cases omitted on this platform have no intermediate directory.
				for (auto &Marker : gc_ImportTestMarkers)
				{
					CStr Intermediate = WorkspaceCompiledFiles / "Int" / Marker.m_pTarget / Configuration[0] / Configuration[1] / Configuration[2];
					if (!CFile::fs_FileExists(Intermediate, EFileAttrib_Directory))
						continue;

					DMibTestPath(Marker.m_pFile);
					DMibExpectTrue(CFile::fs_FileExists(Intermediate / Marker.m_pFile, EFileAttrib_File))(Intermediate);
				}
			}

			co_return {};
		};
	}

	DMibTestRegister(CImportTest_Tests, Malterlib::Tool);
}
