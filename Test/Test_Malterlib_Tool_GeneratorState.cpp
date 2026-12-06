// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_TestHelpers.h"

namespace NMib::NTool
{
	using namespace NTestHelpers;

	struct CGeneratorState_Tests : CTest
	{
		void f_DoTests();
	};

	void CGeneratorState_Tests::f_DoTests()
	{
		DMibTestSuite("GeneratorState") -> TCFuture<void>
		{
			CRepositoryFixture Repo;
			co_await Repo.f_Init();

			CStr Repository = "%Repository \"Root\"\n{\n\tRepository\n\t{\n\t\tType \"Root\"\n\t\tDefaultBranch \"main\"\n"
				"\t\tURL \"https://example.invalid/generator-state-fixture.git\"\n\t\tLocation " + CEJsonSorted(Repo.m_Path).f_ToString() + "\n\t}\n}\n"
				"*Configuration\n{\n\tDebug \"Debug\"\n}\n*Platform\n{\n\tTestPlatform \"Test platform\"\n}\n"
				"*Architecture\n{\n\tTestArch \"Test architecture\"\n}\n"
			;

			auto fGenerateFile = [](CStr const &_Name) -> CStr
				{
					return "%GenerateFile \""
						+ _Name
						+ "\"\n{\n\tGenerateFile\n\t{\n\t\tName `@(BuildSystemOutputDir)/"
						+ _Name
						+ ".txt`\n"
						"\t\tContents \""
						+ _Name
						+ "\"\n\t}\n}\n"
					;
				}
			;

			auto fGenerate = [&](CStr _OutputDirectory) -> TCFuture<CProcessLaunchActor::CSimpleLaunchResult>
				{
					return Repo.f_Tool
						(
							{
								"generate"
								, "--no-color"
								, "--skip-update"
								, "--build-system"
								, Repo.m_Path / "Test.MBuildSystem"
								, "--output-directory"
								, _OutputDirectory
								, "--no-use-user-settings"
								, "--no-use-cached-environment"
								, "--no-signal-changed"
							}
							, true
						)
					;
				}
			;

			auto fWriteBuildSystem = [&](bool _bDropped)
				{
					Repo.f_Write("Test.MBuildSystem", Repository + fGenerateFile("Kept") + (_bDropped ? fGenerateFile("Dropped") : CStr()));
				}
			;

			auto fSetStateVersions = [](CStr const &_OutputDirectory, uint32 _Version, uint32 _OldestReader)
				{
					auto StateFiles = CFile::fs_FindFiles(_OutputDirectory / "GeneratorStates" / "*.MGeneratorState");
					DMibAssertFalse(StateFiles.f_IsEmpty());

					for (auto &StateFile : StateFiles)
					{
						DMibTestPath(CFile::fs_GetFile(StateFile));
						CByteVector Data = CFile::fs_ReadFile(StateFile);
						DMibAssert(Data.f_GetLen(), >=, 2 * sizeof(uint32));
						NMemory::fg_MemCopy(Data.f_GetArray(), &_Version, sizeof(_Version));
						NMemory::fg_MemCopy(Data.f_GetArray() + sizeof(_Version), &_OldestReader, sizeof(_OldestReader));
						CFile::fs_WriteFile(StateFile, Data);
					}
				}
			;

			DMibTestCategory("LaterVersion") -> TCFuture<void>
			{
				CStr OutputDirectory = Repo.m_Root / "later";
				fWriteBuildSystem(true);
				{
					DMibTestPath("Initial");
					auto Result = co_await fGenerate(OutputDirectory);
					DMibAssert(Result.m_ExitCode, ==, 0);
					DMibAssertTrue(CFile::fs_FileExists(OutputDirectory / "Dropped.txt"));
				}

				fSetStateVersions(OutputDirectory, 0x10000, 0x123);
				fWriteBuildSystem(false);
				auto Result = co_await fGenerate(OutputDirectory);

				DMibExpect(Result.m_ExitCode, ==, 0);
				DMibExpectTrue(CFile::fs_FileExists(OutputDirectory / "Kept.txt"));
				DMibExpectFalse(CFile::fs_FileExists(OutputDirectory / "Dropped.txt"));
				DMibExpect(Result.f_GetCombinedOut().f_Find("Could not read the generator state"), <, 0);

				co_return {};
			};

			DMibTestCategory("UnreadableVersion") -> TCFuture<void>
			{
				CStr OutputDirectory = Repo.m_Root / "unreadable";
				fWriteBuildSystem(true);
				{
					DMibTestPath("Initial");
					auto Result = co_await fGenerate(OutputDirectory);
					DMibAssert(Result.m_ExitCode, ==, 0);
					DMibAssertTrue(CFile::fs_FileExists(OutputDirectory / "Dropped.txt"));
				}

				fSetStateVersions(OutputDirectory, 0x10000, 0x10000);
				fWriteBuildSystem(false);
				auto Result = co_await fGenerate(OutputDirectory);

				DMibExpect(Result.m_ExitCode, ==, 0);
				DMibExpectTrue(CFile::fs_FileExists(OutputDirectory / "Kept.txt"));
				DMibExpect(Result.f_GetCombinedOut().f_Find("Could not read the generator state"), >=, 0);
				DMibExpect(Result.f_GetCombinedOut().f_Find("needs a reader of version 0x10000 or later"), >=, 0);

				co_return {};
			};

			// Directory links let Windows run this test without symbolic link privileges.
			DMibTestCategory("ResolvedSymbolicLink") -> TCFuture<void>
			{
				CStr OutputDirectory = Repo.m_Root / "resolved";
				CStr Link = Repo.m_Root / "Pointer";
				CStr First = Repo.m_Root / "First";
				CStr Second = Repo.m_Root / "Second";
				CFile::fs_CreateDirectory(First);
				CFile::fs_CreateDirectory(Second);
				CFile::fs_SetWriteTime(Second, CFile::fs_GetWriteTime(First) + NTime::CTimeSpanConvert::fs_CreateSecondSpan(10));
				CFile::fs_CreateSymbolicLink(First, Link, EFileAttrib_Directory, ESymbolicLinkFlag_None);

				Repo.f_Write
					(
						"Test.MBuildSystem"
						, Repository
						+ "%GenerateFile \"Resolved\"\n{\n\tGenerateFile\n\t{\n\t\tName `@(BuildSystemOutputDir)/Resolved.txt`\n\t\tContents \""
						+ Link
						+ "\"->ResolveSymbolicLink()\n\t}\n}\n"
					)
				;
				{
					DMibTestPath("Initial");
					auto Result = co_await fGenerate(OutputDirectory);
					DMibAssert(Result.m_ExitCode, ==, 0)(Result.f_GetCombinedOut());
					DMibExpect(CFile::fs_ReadStringFromFile(OutputDirectory / "Resolved.txt", true), ==, First);
				}
				{
					DMibTestPath("Unchanged");
					auto Result = co_await fGenerate(OutputDirectory);
					DMibAssert(Result.m_ExitCode, ==, 0)(Result.f_GetCombinedOut());
					DMibExpect(Result.f_GetCombinedOut().f_Find("Regenerating build system"), <, 0)(Result.f_GetCombinedOut());
				}

				CFile::fs_DeleteFile(Link);
				CFile::fs_CreateSymbolicLink(Second, Link, EFileAttrib_Directory, ESymbolicLinkFlag_None);

				auto Result = co_await fGenerate(OutputDirectory);
				DMibAssert(Result.m_ExitCode, ==, 0)(Result.f_GetCombinedOut());
				DMibExpect(Result.f_GetCombinedOut().f_Find("Regenerating build system because file changed"), >=, 0)(Result.f_GetCombinedOut());
				DMibExpect(CFile::fs_ReadStringFromFile(OutputDirectory / "Resolved.txt", true), ==, Second);

				{
					// Pointer in MTool's working directory points to Second.
					DMibTestPath("Relative");
					CFile::fs_CreateSymbolicLink(First, Repo.m_Path / "Pointer", EFileAttrib_Directory, ESymbolicLinkFlag_None);
					Repo.f_Write
						(
							"Test.MBuildSystem"
							, Repository
							+ "%GenerateFile \"Resolved\"\n{\n\tGenerateFile\n\t{\n\t\tName `@(BuildSystemOutputDir)/Resolved.txt`\n"
							"\t\tContents \"Pointer\"->ResolveSymbolicLink()\n\t}\n}\n"
						)
					;
					{
						auto Result = co_await fGenerate(OutputDirectory);
						DMibAssert(Result.m_ExitCode, ==, 0)(Result.f_GetCombinedOut());
						DMibExpect(CFile::fs_ReadStringFromFile(OutputDirectory / "Resolved.txt", true), ==, First);
					}
					{
						DMibTestPath("Unchanged");
						auto Result = co_await fGenerate(OutputDirectory);
						DMibAssert(Result.m_ExitCode, ==, 0)(Result.f_GetCombinedOut());
						DMibExpect(Result.f_GetCombinedOut().f_Find("Regenerating build system"), <, 0)(Result.f_GetCombinedOut());
					}
				}

				co_return {};
			};

			// Use the same names with different contents or types in MTool's working directory.
			DMibTestCategory("RelativePaths") -> TCFuture<void>
			{
				CStr OutputDirectory = Repo.m_Root / "relative";
				Repo.f_Write("Relative.txt", "Relative");
				CFile::fs_WriteStringToFile(Repo.m_Root / "Relative.txt", "Current directory", false);
				CFile::fs_CreateDirectory(Repo.m_Path / "Directory");
				CFile::fs_WriteStringToFile(Repo.m_Root / "Directory", "Current directory", false);

				Repo.f_Write
					(
						"Test.MBuildSystem"
						, Repository
						+ "%GenerateFile \"Relative\"\n{\n\tGenerateFile\n\t{\n\t\tName `@(BuildSystemOutputDir)/Relative.txt`\n"
						"\t\tContents `@(ReadFile(\"Relative.txt\")) @(\"Directory\"->DirectoryExists()->ToString()) @(\"Directory\"->FileExists()->ToString())`\n\t}\n}\n"
					)
				;
				{
					auto Result = co_await fGenerate(OutputDirectory);
					DMibAssert(Result.m_ExitCode, ==, 0)(Result.f_GetCombinedOut());
					DMibExpect(CFile::fs_ReadStringFromFile(OutputDirectory / "Relative.txt", true), ==, "Relative true false");
				}
				{
					DMibTestPath("Unchanged");
					auto Result = co_await fGenerate(OutputDirectory);
					DMibAssert(Result.m_ExitCode, ==, 0)(Result.f_GetCombinedOut());
					DMibExpect(Result.f_GetCombinedOut().f_Find("Regenerating build system"), <, 0)(Result.f_GetCombinedOut());
				}
				{
					DMibTestPath("Changed");
					Repo.f_Write("Relative.txt", "Changed");
					auto Result = co_await fGenerate(OutputDirectory);
					DMibAssert(Result.m_ExitCode, ==, 0)(Result.f_GetCombinedOut());
					DMibExpect(CFile::fs_ReadStringFromFile(OutputDirectory / "Relative.txt", true), ==, "Changed true false");
				}
				{
					DMibTestPath("ExecuteCommand");
					Repo.f_Write
						(
							"Test.MBuildSystem"
							, Repository
							+ "%GenerateFile \"Relative\"\n{\n\tGenerateFile\n\t{\n\t\tName `@(BuildSystemOutputDir)/Relative.txt`\n"
							"\t\tContents ExecuteCommand(\""
							+ Repo.m_Path
							+ "/Relative.MState\", [\"Relative.txt\"], \"echo\", \"Executed\")\n\t}\n}\n"
						)
					;
					auto Result = co_await fGenerate(OutputDirectory);
					DMibExpect(Result.m_ExitCode, !=, 0)(Result.f_GetCombinedOut());
					DMibExpect(Result.f_GetCombinedOut().f_Find("ExecuteCommand needs absolute paths for its state file and inputs. 'Relative.txt' is relative."), >=, 0)
						(Result.f_GetCombinedOut())
					;
				}

				co_return {};
			};

			DMibTestCategory("DigestAndPlain") -> TCFuture<void>
			{
				CStr OutputDirectory = Repo.m_Root / "digest";
				Repo.f_Write("Digest.txt", "First");

				Repo.f_Write
					(
						"Test.MBuildSystem"
						, Repository
						+ "%GenerateFile \"Digest\"\n{\n\tGenerateFile\n\t{\n\t\tName `@(BuildSystemOutputDir)/Digest.txt`\n"
						"\t\tContents `@(ReadFile(\"Digest.txt\", true)) @(ReadFile(\"Digest.txt\"))`\n\t}\n}\n"
					)
				;
				{
					DMibTestPath("Initial");
					auto Result = co_await fGenerate(OutputDirectory);
					DMibAssert(Result.m_ExitCode, ==, 0)(Result.f_GetCombinedOut());
					DMibExpect(CFile::fs_ReadStringFromFile(OutputDirectory / "Digest.txt", true), ==, "First First");
				}

				CStr DigestFile = Repo.m_Path / "Digest.txt";
				auto WriteTime = CFile::fs_GetWriteTime(DigestFile);
				Repo.f_Write("Digest.txt", "Other");
				CFile::fs_SetWriteTime(DigestFile, WriteTime);

				auto Result = co_await fGenerate(OutputDirectory);
				DMibAssert(Result.m_ExitCode, ==, 0)(Result.f_GetCombinedOut());
				DMibExpect(Result.f_GetCombinedOut().f_Find("Regenerating build system because file digest changed"), >=, 0)(Result.f_GetCombinedOut());
				DMibExpect(CFile::fs_ReadStringFromFile(OutputDirectory / "Digest.txt", true), ==, "Other Other");

				co_return {};
			};

			co_return {};
		};
	}

	DMibTestRegister(CGeneratorState_Tests, Malterlib::Tool);
}
