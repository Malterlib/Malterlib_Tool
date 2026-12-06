// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_TestHelpers.h"

namespace NMib::NTool
{
	using namespace NTestHelpers;

	struct CManualCheckout_Tests : CTest
	{
		void f_DoTests();
	};

	void CManualCheckout_Tests::f_DoTests()
	{
		DMibTestSuite("ManualCheckout") -> TCFuture<void>
		{
			CRepositoryFixture Repo;
			co_await Repo.f_Init();

			CCheckoutFixture Checkout(Repo);
			co_await Checkout.f_Init({"A", "B", "C"});

			CStr PinA = co_await Checkout.f_GitIn(Repo.m_Root / "work/A", {"rev-parse", "HEAD"});
			CStr PinB = co_await Checkout.f_GitIn(Repo.m_Root / "work/B", {"rev-parse", "HEAD"});
			CStr PinC = co_await Checkout.f_GitIn(Repo.m_Root / "work/C", {"rev-parse", "HEAD"});
			{
				CEJsonSorted Pins;
				Pins["Repos/A"]["Hash"] = PinA;
				Pins["Repos/B"]["Hash"] = PinB;
				Pins["Repos/C"]["Hash"] = PinC;
				Repo.f_Write("Repos.MRepo", Pins.f_ToString());
			}

			CStr RepoA = Checkout.f_Repository("A");
			CStr RepoB = Checkout.f_Repository("B");
			CStr RepoC = Checkout.f_Repository("C");

			auto fRecordIn = [&](CStr const &_DataDir) -> CStr
				{
					CStr File = _DataDir / "MalterlibBranch";
					if (!CFile::fs_FileExists(File))
						return {};

					return CFile::fs_ReadStringFromFile(File, true).f_Trim();
				}
			;

			auto fRecord = [&](CStr const &_Repository) -> CStr
				{
					return fRecordIn(_Repository / ".git");
				}
			;

			DMibTestCategory("Initial") -> TCFuture<void>
			{
				co_await Checkout.f_MibSucceeds({"update-repos"});

				DMibExpect(co_await Checkout.f_GitIn(RepoA, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "main");
				DMibExpect(fRecord(RepoA), ==, "main");
				DMibExpect(fRecord(RepoB), ==, "main");
				DMibExpect(fRecord(RepoC), ==, "main");

				co_return {};
			};

			DMibTestCategory("RootSwitch") -> TCFuture<void>
			{
				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "-b", "feature"});
				co_await Checkout.f_MibSucceeds({"update-repos"});
				DMibExpect(co_await Checkout.f_GitIn(RepoA, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "feature");
				DMibExpect(co_await Checkout.f_GitIn(RepoC, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "feature");
				DMibExpect(fRecord(RepoA), ==, "feature");
				DMibExpect(fRecord(RepoC), ==, "feature");

				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "main"});
				co_await Checkout.f_MibSucceeds({"update-repos"});
				DMibExpect(co_await Checkout.f_GitIn(RepoB, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "main");
				DMibExpect(fRecord(RepoB), ==, "main");

				co_return {};
			};

			DMibTestCategory("ManualBranch") -> TCFuture<void>
			{
				co_await Checkout.f_GitIn(RepoA, {"checkout", "-q", "-b", "manual"});
				CFile::fs_WriteStringToFile(RepoA / "Local.txt", "Local\n", false);
				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "feature"});

				auto Result = co_await Checkout.f_Mib({"update-repos"});
				CStr Output = Result.f_GetCombinedOut();
				DMibExpect(Result.m_ExitCode, !=, 0);
				DMibExpect(Output.f_Find("Branch switch to 'feature' refused: it is on 'manual', not on 'main' where mib left it"), >=, 0);
				DMibExpect(Output.f_Find("Repos/A"), >=, 0);
				DMibExpect(Output.f_Find("--reconcile-checkout"), >=, 0);

				DMibExpect(co_await Checkout.f_GitIn(RepoA, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "manual");
				DMibExpectTrue(CFile::fs_FileExists(RepoA / "Local.txt"));
				DMibExpect(co_await Checkout.f_GitIn(RepoA, {"stash", "list"}), ==, "");

				DMibExpect(co_await Checkout.f_GitIn(RepoB, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "feature");
				DMibExpect(fRecord(RepoB), ==, "feature");
				DMibExpect(fRecord(RepoC), ==, "feature");

				// Status updates repositories by default.
				auto Status = co_await Checkout.f_Mib({"status"});
				DMibExpect(Status.m_ExitCode, !=, 0);
				DMibExpect(Status.f_GetCombinedOut().f_Find("refused"), >=, 0);

				auto SkipUpdate = co_await Checkout.f_Mib({"status", "--skip-update"});
				DMibExpect(SkipUpdate.f_GetCombinedOut().f_Find("refused"), <, 0);
				CStr AfterStatus = co_await Checkout.f_GitIn(RepoA, {"rev-parse", "--abbrev-ref", "HEAD"});
				DMibExpect(AfterStatus, ==, "manual");

				co_await Checkout.f_GitIn(RepoA, {"checkout", "-q", "feature"});
				co_await Checkout.f_MibSucceeds({"update-repos"});
				DMibExpect(fRecord(RepoA), ==, "feature");
				CFile::fs_DeleteFile(RepoA / "Local.txt");

				co_return {};
			};

			CStr DetachedCommit;

			DMibTestCategory("Detached") -> TCFuture<void>
			{
				co_await Checkout.f_GitIn(RepoA, {"checkout", "-q", "--detach"});
				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "main"});

				auto Result = co_await Checkout.f_Mib({"update-repos"});
				DMibExpect(Result.m_ExitCode, !=, 0);
				DMibExpect(Result.f_GetCombinedOut().f_Find(CStr("Branch switch to 'main' refused: it is detached at {}, not on 'feature' where mib left it"_f << PinA)), >=, 0);
				DMibExpect(co_await Checkout.f_GitIn(RepoA, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "HEAD");
				DMibExpect(co_await Checkout.f_GitIn(RepoB, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "main");

				// No branch points to this commit once HEAD moves.
				DetachedCommit = co_await Checkout.f_CommitIn(RepoA, "Detached");
				auto WithCommit = co_await Checkout.f_Mib({"update-repos"});
				DMibExpect(WithCommit.m_ExitCode, !=, 0);
				DMibExpect(WithCommit.f_GetCombinedOut().f_Find("refused"), >=, 0);
				CStr HeadWithCommit = co_await Checkout.f_GitIn(RepoA, {"rev-parse", "HEAD"});
				DMibExpect(HeadWithCommit, ==, DetachedCommit);

				auto Auto = co_await Checkout.f_Mib({"update-repos", "--reconcile=*:auto"});
				DMibExpect(Auto.m_ExitCode, !=, 0);
				DMibExpect(Auto.f_GetCombinedOut().f_Find("refused"), >=, 0);
				CStr HeadAfterAuto = co_await Checkout.f_GitIn(RepoA, {"rev-parse", "HEAD"});
				DMibExpect(HeadAfterAuto, ==, DetachedCommit);

				co_return {};
			};

			DMibTestCategory("Switch") -> TCFuture<void>
			{
				CFile::fs_WriteStringToFile(RepoA / "Initial.txt", "Changed\n", false);
				CStr Short = co_await Checkout.f_GitIn(RepoA, {"rev-parse", "--short", "HEAD"});

				// Bootstrap retries discard reconciliation approvals for the previous repository state.
				Repo.m_Environment["Malterlib_ReconcileNoOptions"] = "true";
				auto NoOptions = co_await Checkout.f_Mib({"update-repos", "--reconcile-checkout=Repos/A:switch"});
				Repo.m_Environment.f_Remove("Malterlib_ReconcileNoOptions");
				DMibExpect(NoOptions.m_ExitCode, !=, 0);
				DMibExpect(NoOptions.f_GetCombinedOut().f_Find("refused"), >=, 0);
				DMibExpect(co_await Checkout.f_GitIn(RepoA, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "HEAD");

				CStr Output = co_await Checkout.f_MibSucceeds({"update-repos", "--reconcile-checkout=Repos/A:switch"});
				DMibExpect(Output.f_Find(DetachedCommit), >=, 0);
				DMibExpect(co_await Checkout.f_GitIn(RepoA, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "main");
				DMibExpect(co_await Checkout.f_GitIn(RepoA, {"rev-parse", "HEAD"}), ==, PinA);
				DMibExpect(fRecord(RepoA), ==, "main");
				DMibExpect(CFile::fs_ReadStringFromFile(RepoA / "Initial.txt", true), ==, "Initial\n");

				CStr Stashes = co_await Checkout.f_GitIn(RepoA, {"stash", "list"});
				DMibExpect(Stashes.f_Find(CStr("mib-branch-switch:Repos/A:detached-{}:"_f << Short)), >=, 0);

				co_return {};
			};

			DMibTestCategory("SwitchWithReconcile") -> TCFuture<void>
			{
				// B's target branch is one commit ahead of its pin, so switching also requires pin reconciliation.
				co_await Checkout.f_GitIn(RepoB, {"checkout", "-q", "-b", "manual"});
				CStr ManualCommit = co_await Checkout.f_CommitIn(RepoB, "Manual");
				co_await Checkout.f_GitIn(RepoB, {"branch", "-f", "feature", ManualCommit});
				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "feature"});

				auto Refused = co_await Checkout.f_Mib({"update-repos"});
				DMibExpect(Refused.m_ExitCode, !=, 0);
				DMibExpect(Refused.f_GetCombinedOut().f_Find("Branch switch to 'feature' refused: it is on 'manual', not on 'main' where mib left it"), >=, 0);

				auto NotReconciled = co_await Checkout.f_Mib({"update-repos", "--reconcile-checkout=Repos/B:switch"});
				DMibExpect(NotReconciled.m_ExitCode, !=, 0);
				DMibExpect(NotReconciled.f_GetCombinedOut().f_Find("recommended for"), >=, 0);
				DMibExpect(co_await Checkout.f_GitIn(RepoB, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "manual");

				co_await Checkout.f_MibSucceeds({"update-repos", "--reconcile-checkout=Repos/B:switch", "--reconcile=Repos/B:reset"});
				DMibExpect(co_await Checkout.f_GitIn(RepoB, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "feature");
				DMibExpect(co_await Checkout.f_GitIn(RepoB, {"rev-parse", "HEAD"}), ==, PinB);
				DMibExpect(fRecord(RepoB), ==, "feature");

				co_return {};
			};

			DMibTestCategory("NoRecord") -> TCFuture<void>
			{
				CFile::fs_DeleteFile(RepoC / ".git/MalterlibBranch");
				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "main"});
				co_await Checkout.f_MibSucceeds({"update-repos"});
				DMibExpect(co_await Checkout.f_GitIn(RepoC, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "main");
				DMibExpect(fRecord(RepoC), ==, "main");

				CFile::fs_DeleteFile(RepoC / ".git/MalterlibBranch");
				co_await Checkout.f_GitIn(RepoC, {"checkout", "-q", "--detach"});
				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "feature"});
				auto Detached = co_await Checkout.f_Mib({"update-repos"});
				DMibExpect(Detached.m_ExitCode, !=, 0);
				DMibExpect(Detached.f_GetCombinedOut().f_Find(CStr("Branch switch to 'feature' refused: it is detached at {}"_f << PinC)), >=, 0);
				DMibExpect(Detached.f_GetCombinedOut().f_Find(CStr("detached at {}, not on"_f << PinC)), <, 0);
				DMibExpect(co_await Checkout.f_GitIn(RepoC, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "HEAD");

				co_await Checkout.f_GitIn(RepoC, {"checkout", "-q", "feature"});
				co_await Checkout.f_MibSucceeds({"update-repos"});
				DMibExpect(fRecord(RepoC), ==, "feature");

				co_return {};
			};

			DMibTestCategory("DetachedRoot") -> TCFuture<void>
			{
				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "--detach"});
				auto Result = co_await Checkout.f_Mib({"update-repos"});
				DMibExpect(Result.m_ExitCode, !=, 0);
				DMibExpect(Result.f_GetCombinedOut().f_Find("The root repository is detached at"), >=, 0);
				DMibExpect(co_await Checkout.f_GitIn(RepoA, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "feature");

				auto SkipUpdate = co_await Checkout.f_Mib({"update-repos", "--skip-update"});
				DMibExpect(SkipUpdate.m_ExitCode, ==, 0);

				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "feature"});

				co_return {};
			};

			DMibTestCategory("BranchForce") -> TCFuture<void>
			{
				co_await Checkout.f_MibSucceeds({"branch", "-f", "topic"});
				DMibExpect(co_await Checkout.f_GitIn(RepoA, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "topic");
				DMibExpect(fRecord(RepoA), ==, "topic");
				DMibExpect(fRecord(RepoB), ==, "topic");

				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "feature"});
				co_await Checkout.f_MibSucceeds({"update-repos"});
				DMibExpect(co_await Checkout.f_GitIn(RepoB, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "feature");
				DMibExpect(fRecord(RepoB), ==, "feature");

				co_return {};
			};

			DMibTestCategory("RebaseConflict") -> TCFuture<void>
			{
				co_await Checkout.f_GitIn(RepoB, {"checkout", "-q", "-b", "pin"});
				CFile::fs_WriteStringToFile(RepoB / "Initial.txt", "Pin\n", false);
				CStr PinCommit = co_await Checkout.f_CommitIn(RepoB, "Pin");
				co_await Checkout.f_GitIn(RepoB, {"checkout", "-q", "-b", "conflict", PinB});
				CFile::fs_WriteStringToFile(RepoB / "Initial.txt", "Conflict\n", false);
				co_await Checkout.f_CommitIn(RepoB, "Conflict");
				co_await Checkout.f_GitIn(RepoB, {"checkout", "-q", "feature"});

				CStr PinsFile = Repo.m_Path / "Repos.MRepo";
				CStr Pins = CFile::fs_ReadStringFromFile(PinsFile, true);
				CEJsonSorted ConflictPins = CEJsonSorted::fs_FromString(Pins);
				ConflictPins["Repos/B"]["Hash"] = PinCommit;
				Repo.f_Write("Repos.MRepo", ConflictPins.f_ToString());
				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "-b", "conflict"});

				auto Result = co_await Checkout.f_Mib({"update-repos", "--reconcile=Repos/B:rebase"});
				DMibExpect(Result.m_ExitCode, !=, 0);
				DMibExpect(Result.f_GetCombinedOut().f_Find("Failed to automatically resolve rebase conflicts"), >=, 0);

				// The record tracks the checkout even when the subsequent rebase fails.
				DMibExpect(fRecord(RepoB), ==, "conflict");

				co_await Checkout.f_GitIn(RepoB, {"rebase", "--abort"});
				DMibExpect(co_await Checkout.f_GitIn(RepoB, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "conflict");

				Repo.f_Write("Repos.MRepo", Pins);
				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "feature"});
				co_await Checkout.f_MibSucceeds({"update-repos"});
				DMibExpect(co_await Checkout.f_GitIn(RepoB, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "feature");
				DMibExpect(fRecord(RepoB), ==, "feature");

				co_return {};
			};

			DMibTestCategory("HookFailure") -> TCFuture<void>
			{
				// Git moves HEAD before running the post-checkout hook.
				CStr Hook = RepoC / ".git/hooks/post-checkout";
				CFile::fs_CreateDirectory(CFile::fs_GetPath(Hook));
				CFile::fs_WriteStringToFile(Hook, "#!/bin/sh\nexit 1\n", false);
				CFile::fs_SetAttributes(Hook, CFile::fs_GetAttributes(Hook) | EFileAttrib_Executable);
				co_await Checkout.f_GitIn(RepoC, {"config", "core.hooksPath", CFile::fs_GetPath(Hook)});
				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "main"});

				auto Result = co_await Checkout.f_Mib({"update-repos"});
				DMibExpect(Result.m_ExitCode, !=, 0);
				DMibExpect(co_await Checkout.f_GitIn(RepoC, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "main");
				DMibExpect(fRecord(RepoC), ==, "main");

				co_await Checkout.f_GitIn(RepoC, {"config", "--unset", "core.hooksPath"});
				CFile::fs_DeleteFile(Hook);
				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "feature"});
				co_await Checkout.f_MibSucceeds({"update-repos"});
				DMibExpect(co_await Checkout.f_GitIn(RepoC, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "feature");
				DMibExpect(fRecord(RepoC), ==, "feature");

				co_return {};
			};

			DMibTestCategory("HardReset") -> TCFuture<void>
			{
				co_await Checkout.f_GitIn(RepoA, {"checkout", "-q", "-b", "manual2"});
				co_await Checkout.f_CommitIn(RepoA, "Manual2");
				co_await Checkout.f_GitIn(RepoC, {"checkout", "-q", "--detach"});
				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "main"});

				Repo.m_Environment["MalterlibRepositoryHardReset"] = "true";
				// Bootstrap retries still honor an explicit hard reset.
				Repo.m_Environment["Malterlib_ReconcileNoOptions"] = "true";
				auto Result = co_await Checkout.f_Mib({"update-repos"});
				Repo.m_Environment.f_Remove("Malterlib_ReconcileNoOptions");

				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "--detach"});
				auto DetachedRoot = co_await Checkout.f_Mib({"update-repos"});
				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "main"});
				Repo.m_Environment.f_Remove("MalterlibRepositoryHardReset");

				DMibExpect(Result.m_ExitCode, ==, 0);
				DMibExpect(co_await Checkout.f_GitIn(RepoA, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "main");
				DMibExpect(co_await Checkout.f_GitIn(RepoA, {"rev-parse", "HEAD"}), ==, PinA);
				DMibExpect(fRecord(RepoA), ==, "main");
				DMibExpect(DetachedRoot.m_ExitCode, ==, 0);

				// B and C already match their pins and still need to switch branches.
				DMibExpect(co_await Checkout.f_GitIn(RepoB, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "main");
				DMibExpect(fRecord(RepoB), ==, "main");
				DMibExpect(co_await Checkout.f_GitIn(RepoC, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "main");
				DMibExpect(co_await Checkout.f_GitIn(RepoC, {"rev-parse", "HEAD"}), ==, PinC);
				DMibExpect(fRecord(RepoC), ==, "main");

				co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "feature"});
				co_await Checkout.f_MibSucceeds({"update-repos"});
				DMibExpect(co_await Checkout.f_GitIn(RepoC, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "feature");
				DMibExpect(fRecord(RepoC), ==, "feature");

				co_return {};
			};

			DMibTestCategory("OlderMTool") -> TCFuture<void>
			{
				// Simulate a checkout that leaves the recorded branch stale.
				auto fOlderSwitch = [&]() -> TCUnsafeFuture<void>
					{
						co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "-B", "older"});
						co_await Checkout.f_GitIn(RepoA, {"checkout", "-q", "-B", "older"});
						co_await Checkout.f_GitIn(RepoC, {"checkout", "-q", "-B", "older"});

						co_return {};
					}
				;

				auto fSwitchesBack = [&]() -> TCUnsafeFuture<void>
					{
						DMibTestPath("SwitchesBack");
						co_await Checkout.f_MibSucceeds({"update-repos"});
						DMibExpect(co_await Checkout.f_GitIn(RepoA, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "feature");
						DMibExpect(co_await Checkout.f_GitIn(RepoC, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "feature");
						DMibExpect(fRecord(RepoA), ==, "feature");
						DMibExpect(fRecord(RepoC), ==, "feature");

						co_return {};
					}
				;

				{
					DMibTestPath("BranchTheRootDoesNotHave");
					co_await fOlderSwitch();
					co_await Checkout.f_GitIn(RepoB, {"checkout", "-q", "-b", "unrelated"});
					DMibExpect(fRecord(RepoA), ==, "feature");

					co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "feature"});
					auto Result = co_await Checkout.f_Mib({"update-repos"});
					CStr Output = Result.f_GetCombinedOut();
					DMibExpect(Result.m_ExitCode, !=, 0);
					DMibExpect(Output.f_Find("Branch switch to 'feature' refused: it is on 'unrelated', not on 'feature' where mib left it"), >=, 0);
					DMibExpect(Output.f_Find("it is on 'older'"), <, 0);
					DMibExpect(co_await Checkout.f_GitIn(RepoB, {"rev-parse", "--abbrev-ref", "HEAD"}), ==, "unrelated");

					co_await Checkout.f_GitIn(RepoB, {"checkout", "-q", "feature"});
					co_await fSwitchesBack();
				}
				{
					DMibTestPath("TagWithTheBranchName");
					co_await fOlderSwitch();
					co_await Checkout.f_GitIn(Repo.m_Path, {"tag", "older"});
					co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "feature"});
					co_await fSwitchesBack();
					co_await Checkout.f_GitIn(Repo.m_Path, {"tag", "-d", "older"});
				}
				{
					DMibTestPath("RepeatedSwitch");
					co_await fOlderSwitch();
					co_await Checkout.f_GitIn(Repo.m_Path, {"switch", "-q", "feature"});
					co_await Checkout.f_GitIn(Repo.m_Path, {"switch", "-q", "feature"});
					co_await fSwitchesBack();
				}
				{
					DMibTestPath("DetachedInBetween");
					co_await fOlderSwitch();
					co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "--detach"});
					co_await Checkout.f_GitIn(Repo.m_Path, {"checkout", "-q", "feature"});
					co_await fSwitchesBack();
				}

				co_return {};
			};

			DMibTestCategory("WorktreeTransfer") -> TCFuture<void>
			{
				// Each worktree keeps its own branch record when A's git directory moves between them.
				CStr Worktree = Repo.m_Root / "worktree";
				CStr WorktreeA = Worktree / "Repos/A";
				co_await Repo.f_Git({"worktree", "add", "-q", "-b", "worktree", Worktree});
				CFile::fs_CopyFile(Repo.m_Path / "Repos.MRepo", Worktree / "Repos.MRepo");
				CFile::fs_DeleteDirectoryRecursive(RepoA, true);

				auto WorktreeUpdate = co_await Repo.f_Run
					(
						Repo.m_ToolDirectory / ("MTool" + CFile::mc_ExecutableExtension)
						,
						{
							"update-repos"
							, "--no-color"
							, "--build-system"
							, Worktree / "Test.MBuildSystem"
							, "--output-directory"
							, Worktree / "BuildSystem/Default"
							, "--no-use-user-settings"
							, "--no-use-cached-environment"
						}
						, Worktree
						, true
					)
				;
				DMibAssert(WorktreeUpdate.m_ExitCode, ==, 0);
				DMibAssertTrue(CFile::fs_FileExists(WorktreeA / ".git", EFileAttrib_Directory));
				DMibExpect(fRecord(WorktreeA), ==, "worktree");

				{
					DMibTestPath("ToCheckout");
					co_await Checkout.f_MibSucceeds({"update-repos"});
					DMibAssertTrue(CFile::fs_FileExists(WorktreeA / ".git", EFileAttrib_File));
					CStr WorktreeDataDir = co_await Checkout.f_GitIn(WorktreeA, {"rev-parse", "--absolute-git-dir"});
					DMibExpect(fRecordIn(WorktreeDataDir), ==, "worktree");
					DMibExpect(fRecord(RepoA), ==, "feature");
				}
				{
					DMibTestPath("ToWorktree");
					Repo.f_Write("Test.MBuildSystem", Checkout.f_Configuration({"B", "C"}, "", {}));
					co_await Checkout.f_MibSucceeds({"update-repos", "--reconcile-removed=Repos/A:delete"});
					DMibAssertTrue(CFile::fs_FileExists(WorktreeA / ".git", EFileAttrib_Directory));
					DMibExpect(fRecord(WorktreeA), ==, "worktree");
				}

				co_return {};
			};

			co_return {};
		};
	}

	DMibTestRegister(CManualCheckout_Tests, Malterlib::Tool);
}
