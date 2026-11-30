// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_TestHelpers.h"

#include <Mib/Concurrency/AsyncDestroy>

#include "Malterlib_Tool_TestPerforceHelpers.h"

#include <Mib/Perforce/TestServer>

namespace NMib::NTool
{
	using namespace NTestHelpers;

	struct CPerforceRepoCommit_Tests : CTest
	{
		void f_DoTests();
	};

	void CPerforceRepoCommit_Tests::f_DoTests()
	{
		// Exercise repo-commit and list-commits against submitted pins in a stream workspace.
		// On a case-insensitive filesystem, use a different case in the depot to exercise file lookup.
		DMibTestSuite("ConfigFileOpenedForDelete") -> TCFuture<void>
		{
			auto Capture = co_await (g_CaptureExceptions % "Testing repo-commit with a config file opened for delete");

			if (NPerforce::CPerforceTestServer::fs_FindServerExecutable().f_IsEmpty())
			{
				DMibConOut("{}\n", "Skipping the tests of repo-commit in a Perforce root: p4d was not found in PATH");
				co_return {};
			}

			CRepositoryFixture Repo;
			co_await Repo.f_Init();

			CCheckoutFixture Checkout(Repo);
			co_await Checkout.f_Init({"A"});

			bool bIgnoresCase = CFile::fs_FileExists(Repo.m_Path / "test.mbuildsystem", EFileAttrib_File);
			CStr DepotPins = bIgnoresCase ? "//Streams/Main/repos.mrepo" : "//Streams/Main/Repos.MRepo";

			TCActor<NPerforce::CPerforceTestServer> Server = fg_Construct<NPerforce::CPerforceTestServer>();
			if (bIgnoresCase)
				co_await Server(&NPerforce::CPerforceTestServer::f_StartCaseInsensitive, Repo.m_Root / "Perforce", CStr("tester"));
			else
				co_await Server(&NPerforce::CPerforceTestServer::f_Start, Repo.m_Root / "Perforce", CStr("tester"));
			auto ServerCleanup = co_await fg_AsyncDestroy(Server);
			CStr Port = co_await Server(&NPerforce::CPerforceTestServer::f_GetPort);

			// Omit the Git root definition so the commands operate on the Perforce root.
			Repo.f_MakePerforceRoot("P4PORT={}\nP4USER=tester\nP4CLIENT=TestWork\n"_f << Port);
			CStr BuildSystem = CFile::fs_ReadStringFromFile(Repo.m_Path / "Test.MBuildSystem", true);
			Repo.f_Write("Test.MBuildSystem", BuildSystem.f_Extract(BuildSystem.f_Find("%Repository \"A\"")));
			co_await Checkout.f_MibSucceeds({"update-repos"});
			CStr Pins = CFile::fs_ReadStringFromFile(Repo.m_Path / "Repos.MRepo", true);
			co_await Server(&NPerforce::CPerforceTestServer::f_CreateStreamDepot, CStr("Streams"));
			co_await Server(&NPerforce::CPerforceTestServer::f_CreateMainlineStream, CStr("//Streams/Main"));

			using CPerforceFile = NPerforce::CPerforceTestServer::CFile;
			int64 FirstPinsChangelist = co_await Server
				(
					&NPerforce::CPerforceTestServer::f_SubmitFiles
					, CStr("//Streams/Main")
					, TCVector<CPerforceFile>{{CFile::fs_GetFile(DepotPins), Pins}, {"Foreign.txt", "a\n"}}
					, CStr("Add the pins")
				)
			;

			// The existing pins match the synced content, so p4 leaves them in place.
			CFile::fs_DeleteFile(Repo.m_Path / "Repos.MRepo");
			co_await Server(&NPerforce::CPerforceTestServer::f_CreateClient, CStr("TestWork"), CStr("//Streams/Main"), Repo.m_Path);
			auto Connection = co_await Server(&NPerforce::CPerforceTestServer::f_GetConnectionInfo, CStr("TestWork"));
			co_await
				(
					g_Dispatch(fg_BlockingActor())
					/ [Connection, Workspace = Repo.m_Path]()
					{
						NPerforce::CPerforceClientThrow Client(Connection);
						Client.f_Login(CStr());
						Client.f_Sync(Workspace / "...");
					}
					% "Failed to set up the test workspace"
				)
			;

			Repo.m_Environment["P4TICKETS"] = Connection.m_TicketFile;

			struct COpened
			{
				TCVector<CStr> m_Files; // Entries give depot path, action and changelist. "ours" denotes the repo-commit changelist.
				umint m_nPending = 0;
			};

			auto fOpened = [&](uint32 _OurChangelist) -> TCUnsafeFuture<COpened>
				{
					co_return co_await
						(
							g_Dispatch(fg_BlockingActor()) / [Connection, Workspace = Repo.m_Path, _OurChangelist]() -> COpened
							{
								NPerforce::CPerforceClientThrow Client(Connection);
								Client.f_Login(CStr());

								COpened Opened;
								TCVector<NPerforce::CPerforceClient::COpenedFile> Files;
								Client.f_NoThrow().f_GetOpenedFiles(Workspace / "...", CStr(), Files);
								for (auto &File : Files)
								{
									CStr Change = File.m_Change == CStr::fs_ToStr(_OurChangelist) ? CStr("ours") : File.m_Change;
									Opened.m_Files.f_Insert("{} {} {}"_f << File.m_DepotFile << File.m_Action << Change);
								}
								Opened.m_Files.f_Sort();
								Opened.m_nPending = Client.f_GetChangelists(CStr(), false, Client.f_GetActiveClient(), "pending").f_GetLen();

								return Opened;
							}
						)
					;
				}
			;

			{
				// LineEnd win and mac produce CRLF and CR respectively. These represent the same pins as the submitted LF
				// text.
				DMibTestPath("CrlfPins");
				int64 SecondPinsChangelist = co_await Server
					(
						&NPerforce::CPerforceTestServer::f_SubmitFiles
						, CStr("//Streams/Main")
						, TCVector<CPerforceFile>{{CFile::fs_GetFile(DepotPins), Pins}}
						, CStr("Submit the pins again")
					)
				;
				co_await
					(
						g_Dispatch(fg_BlockingActor())
						/ [Connection, Workspace = Repo.m_Path]()
						{
							NPerforce::CPerforceClientThrow Client(Connection);
							Client.f_Login(CStr());
							Client.f_Sync(Workspace / "...");
						}
						% "Failed to sync the pins"
					)
				;

				auto fSetLineEnd = [&](CStr _LineEnd, CStr _Pins) -> TCUnsafeFuture<void>
					{
						co_await
							(
								g_Dispatch(fg_BlockingActor())
								/ [Connection, Workspace = Repo.m_Path, _LineEnd, _Pins]()
								{
									NPerforce::CPerforceClientThrow Client(Connection);
									Client.f_Login(CStr());
									auto Spec = Client.f_GetClientScruct("TestWork");
									Spec.m_LineEndings = _LineEnd;
									Client.f_SetClient("TestWork", Spec);
									CFile::fs_WriteStringToFile(Workspace / "Repos.MRepo", _Pins, false);
								}
								% "Failed to set the workspace's line ends"
							)
						;

						co_return {};
					}
				;

				for (CStr LineEnd : {"win", "mac"})
				{
					DMibTestPath(LineEnd);
					co_await fSetLineEnd(LineEnd, Pins.f_Replace("\n", LineEnd == "win" ? "\r\n" : "\r"));
					auto ListCommits = co_await Checkout.f_Mib({"list-commits", "--local"});
					// End the range at the workspace so list-commits checks for unreconciled pins.
					auto ListCommitsToWorkspace = co_await Checkout.f_Mib({"list-commits", "--local", CStr("@{}"_f << FirstPinsChangelist)});
					auto RepoCommit = co_await Checkout.f_Mib({"repo-commit"});
					auto Opened = co_await fOpened(0);
					co_await fSetLineEnd("local", Pins);

					DMibExpect(ListCommits.m_ExitCode, ==, 0u)(ListCommits.f_GetCombinedOut());
					DMibExpect(ListCommits.f_GetCombinedOut().f_Find("Unreconciled"), <, 0);
					DMibExpect(ListCommits.f_GetCombinedOut().f_Find(CStr("From @{}"_f << FirstPinsChangelist)), >=, 0);
					DMibExpect(ListCommits.f_GetCombinedOut().f_Find(CStr("To   @{}"_f << SecondPinsChangelist)), >=, 0);
					DMibExpect(ListCommitsToWorkspace.m_ExitCode, ==, 0u)(ListCommitsToWorkspace.f_GetCombinedOut());
					DMibExpect(ListCommitsToWorkspace.f_GetCombinedOut().f_Find("To   workspace"), >=, 0);
					DMibExpect(ListCommitsToWorkspace.f_GetCombinedOut().f_Find("Unreconciled"), <, 0);
					DMibExpect(RepoCommit.m_ExitCode, ==, 0u)(RepoCommit.f_GetCombinedOut());
					DMibExpect(RepoCommit.f_GetCombinedOut().f_Find("Already up to date"), >=, 0);
					DMibExpect(Opened.m_Files, ==, TCVector<CStr>{});
					DMibExpect(Opened.m_nPending, ==, 0u);
				}
			}

			{
				// Open the submitted content in the default changelist to test moving an unchanged open to the repo-commit
				// changelist.
				DMibTestPath("PinInDefault");
				co_await
					(
						g_Dispatch(fg_BlockingActor())
						/ [Connection, Workspace = Repo.m_Path]()
						{
							NPerforce::CPerforceClientThrow Client(Connection);
							Client.f_Login(CStr());
							Client.f_OpenForEdit(Workspace / "Repos.MRepo");
						}
						% "Failed to open the pins"
					)
				;

				auto Result = co_await Checkout.f_Mib({"repo-commit"});
				DMibExpect(Result.m_ExitCode, ==, 0u)(Result.f_GetCombinedOut());
				auto Opened = co_await fOpened(0);
				DMibAssert(Opened.m_Files.f_GetLen(), ==, 1u);
				DMibExpect(Opened.m_Files[0].f_StartsWith(DepotPins + " edit "), ==, true);
				DMibExpect(Opened.m_Files[0].f_EndsWith(" default"), ==, false);
				DMibExpect(Opened.m_nPending, ==, 1u);

				// A rerun should keep unchanged pins in the repo-commit changelist.
				for (umint iRun = 0; iRun < 3; ++iRun)
				{
					DMibTestPath("Rerun {}"_f << iRun);
					auto Rerun = co_await Checkout.f_Mib({"repo-commit"});
					DMibExpect(Rerun.m_ExitCode, ==, 0u)(Rerun.f_GetCombinedOut());
					auto Again = co_await fOpened(0);
					DMibExpect(Again.m_Files, ==, Opened.m_Files);
					DMibExpect(Again.m_nPending, ==, 1u);
				}
			}

			// Advance a sub-repository pin so repo-commit has a real edit to open.
			co_await Checkout.f_CommitIn(Checkout.f_Repository("A"), "Change");
			co_await Checkout.f_MibSucceeds({"repo-commit"});
			CStr UpdatedPins = CFile::fs_ReadStringFromFile(Repo.m_Path / "Repos.MRepo", true);

			{
				DMibTestPath("UnchangedRerun");
				auto Before = co_await fOpened(0);
				for (umint iRun = 0; iRun < 3; ++iRun)
				{
					DMibTestPath("Run {}"_f << iRun);
					auto Result = co_await Checkout.f_Mib({"repo-commit"});
					DMibExpect(Result.m_ExitCode, ==, 0u)(Result.f_GetCombinedOut());
					DMibExpect(Result.f_GetCombinedOut().f_Find("Already up to date"), >=, 0);
					auto After = co_await fOpened(0);
					DMibExpect(After.m_Files, ==, Before.m_Files);
					DMibExpect(After.m_nPending, ==, 1u);
				}
			}

			{
				// Refuse each of the Perforce reads in turn to distinguish an error from missing revision or changelist
				// history.
				DMibTestPath("LookupFails");

				// Wrap git to delay the reverse pin log until after the Perforce query fails. Both commands must wait for
				// the log to finish.
				CStr SlowGit = Repo.m_Root / "slowgit/git";
				CFile::fs_CreateDirectoryForFile(SlowGit);
				CFile::fs_WriteStringToFile
					(
						SlowGit
						, "#!/bin/sh\n"
						"PATH=\"${PATH#*:}\"\n"
						"export PATH\n"
						"if [ \"$3\" = log ]; then\n"
						"\tcase \"$4\" in\n"
						"\t\t*..*)\n"
						"\t\t\tif git -C \"$2\" merge-base --is-ancestor \"${4#*..}\" \"${4%%..*}\" 2> /dev/null; then\n"
						"\t\t\t\tsleep 1\n"
						"\t\t\tfi\n"
						"\t\t\t;;\n"
						"\tesac\n"
						"fi\n"
						"exec git \"$@\"\n"
						, false
					)
				;
				CStr SlowGitDirectory = CFile::fs_GetPath(Repo.f_ShellScriptTool(SlowGit));
				CStr OriginalPath = Repo.m_Environment["PATH"];
#ifdef DPlatformFamily_Windows
				Repo.m_Environment["PATH"] = SlowGitDirectory.f_Replace("/", "\\") + ";" + OriginalPath;
#else
				Repo.m_Environment["PATH"] = SlowGitDirectory + ":" + OriginalPath;
#endif
				auto RestorePath = g_OnScopeExit / [&]
					{
						Repo.m_Environment["PATH"] = OriginalPath;
					}
				;

				for (CStr Command : {"fstat", "print", "changes"})
				{
					DMibTestPath(Command);
					co_await fg_SetPerforceTriggers(Connection, "Triggers:\n" + fg_RefusingTrigger(Repo, Command, ""));
					auto ListCommits = co_await Checkout.f_Mib({"list-commits"});
					auto RepoCommit = co_await Checkout.f_Mib({"repo-commit"});
					co_await fg_SetPerforceTriggers(Connection, "Triggers:\n");
					DMibExpect(ListCommits.m_ExitCode, !=, 0u)(ListCommits.f_GetCombinedOut());
					DMibExpect(ListCommits.f_GetCombinedOut().f_Find(CStr("Refused {}"_f << Command)), >=, 0);
					DMibExpect(RepoCommit.m_ExitCode, !=, 0u)(RepoCommit.f_GetCombinedOut());
					DMibExpect(RepoCommit.f_GetCombinedOut().f_Find(CStr("Refused {}"_f << Command)), >=, 0);
				}
			}

			// Restore the generated pins in the workspace while leaving their action as delete in the repo-commit
			// changelist.
			uint32 OurChangelist = co_await
				(
					g_Dispatch(fg_BlockingActor()) / [Connection, Workspace = Repo.m_Path, UpdatedPins, DepotPins]() -> uint32
					{
						NPerforce::CPerforceClientThrow Client(Connection);
						Client.f_Login(CStr());

						TCVector<NPerforce::CPerforceClient::COpenedFile> Opened;
						Client.f_NoThrow().f_GetOpenedFiles(Workspace / "Repos.MRepo", CStr(), Opened);
						uint32 Changelist = Opened.f_IsEmpty() ? 0 : Opened[0].m_Change.f_ToInt(uint32(0));
						Client.f_Revert(Workspace / "Repos.MRepo");
						Client.f_Delete(Workspace / "Repos.MRepo");
						Client.f_MoveToChangelist({DepotPins}, Changelist);
						CFile::fs_WriteStringToFile(Workspace / "Repos.MRepo", UpdatedPins, false);

						return Changelist;
					}
					% "Failed to open the pins for delete"
				)
			;
			DMibAssert(OurChangelist, !=, 0u);

			{
				DMibTestPath("UpToDateOtherwise");
				auto Result = co_await Checkout.f_Mib({"repo-commit"});
				DMibExpect(Result.m_ExitCode, !=, 0u)(Result.f_GetCombinedOut());
				DMibExpect(Result.f_GetCombinedOut().f_Find("Repos.MRepo' is opened for delete in Perforce"), >=, 0);
				auto Opened = co_await fOpened(OurChangelist);
				DMibExpect(Opened.m_Files, ==, TCVector<CStr>{DepotPins + " delete ours"});
				DMibExpect(Opened.m_nPending, ==, 1u);
			}

			{
				DMibTestPath("ForeignFile");
				co_await
					(
						g_Dispatch(fg_BlockingActor())
						/ [Connection, Workspace = Repo.m_Path, OurChangelist]()
						{
							NPerforce::CPerforceClientThrow Client(Connection);
							Client.f_Login(CStr());
							Client.f_OpenForEdit(Workspace / "Foreign.txt");
							Client.f_MoveToChangelist({"//Streams/Main/Foreign.txt"}, OurChangelist);
						}
						% "Failed to open the foreign file"
					)
				;

				auto Result = co_await Checkout.f_Mib({"repo-commit"});
				DMibExpect(Result.m_ExitCode, !=, 0u)(Result.f_GetCombinedOut());
				DMibExpect(Result.f_GetCombinedOut().f_Find("Repos.MRepo' is opened for delete in Perforce"), >=, 0);
				auto Opened = co_await fOpened(OurChangelist);
				DMibExpect(Opened.m_Files, ==, (TCVector<CStr>{"//Streams/Main/Foreign.txt edit ours", DepotPins + " delete ours"}));
				DMibExpect(Opened.m_nPending, ==, 1u);
			}

			{
				// The missing workspace snapshot from a pending delete still counts as a pending pin change.
				DMibTestPath("ListCommitsPendingDelete");
				co_await
					(
						g_Dispatch(fg_BlockingActor())
						/ [Connection, Workspace = Repo.m_Path]()
						{
							NPerforce::CPerforceClientThrow Client(Connection);
							Client.f_Login(CStr());
							Client.f_Revert(Workspace / "...");
							Client.f_Delete(Workspace / "Repos.MRepo");
						}
						% "Failed to delete the pins"
					)
				;

				DMibExpectFalse(CFile::fs_FileExists(Repo.m_Path / "Repos.MRepo"));
				auto Result = co_await Checkout.f_Mib({"list-commits"});
				DMibExpect(Result.m_ExitCode, ==, 0u)(Result.f_GetCombinedOut());
				DMibExpect(Result.f_GetCombinedOut().f_Find("Default changelist"), >=, 0);
			}

			co_return {};
		};
	}

	DMibTestRegister(CPerforceRepoCommit_Tests, Malterlib::Tool);
}
