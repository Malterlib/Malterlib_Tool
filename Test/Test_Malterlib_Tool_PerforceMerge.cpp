// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_TestHelpers.h"

#include <Mib/Concurrency/AsyncDestroy>

// The Perforce headers expect Malterlib's types in scope.
namespace NMib::NPerforce
{
	using namespace NMib::NStr;
	using namespace NMib::NContainer;
	using namespace NMib::NStorage;
	using namespace NMib::NFunction;
	using namespace NMib::NConcurrency;
	using namespace NMib::NEncoding;
}

#include <Mib/Perforce/TestServer>
#include <Mib/Perforce/Wrapper>

namespace NMib::NTool
{
	using namespace NTestHelpers;

	namespace
	{
		// Populate Dev from Main so the streams share a merge base.
		void fg_CreateDevelopmentStream(NPerforce::CPerforceClientThrow &_Client)
		{
			NPerforce::CPerforceClient::CStream Spec;
			Spec.m_Name = "Dev";
			Spec.m_Parent = "//Streams/Main";
			Spec.m_Type = "development";
			Spec.m_Description = "Created by the test.";
			Spec.m_Options = {"allsubmit", "unlocked", "toparent", "fromparent", "mergedown"};
			Spec.m_Paths = {"share ..."};
			_Client.f_SetStream("//Streams/Dev", Spec);
			_Client.f_PopulateStream("//Streams/Dev");
		}

		// Restrict the client to _Host to exercise host-specific workspace selection.
		void fg_CreateWorkspace(NPerforce::CPerforceClientThrow &_Client, CStr const &_Name, CStr const &_Stream, CStr const &_Root, CStr const &_Host)
		{
			NPerforce::CPerforceClient::CClient Spec;
			Spec.m_Root = _Root;
			Spec.m_Host = _Host;
			Spec.m_Description = "Perforce test workspace.";
			Spec.m_Options = {"allwrite", "clobber", "nocompress", "unlocked", "nomodtime", "rmdir"};
			Spec.m_Stream = _Stream;
			_Client.f_SetClient(_Name, Spec);
		}

		// Exclude the test server's submit workspaces.
		TCVector<CStr> fg_GetWorkspaces(NPerforce::CPerforceClientThrow &_Client)
		{
			TCVector<CStr> Workspaces;
			for (auto &Workspace : _Client.f_GetClients(CStr()))
			{
				if (!Workspace.f_StartsWith("PerforceTestServer_"))
					Workspaces.f_Insert(Workspace);
			}

			return Workspaces;
		}

		auto fg_RunToolWithStdInFromEmptyFile(CRepositoryFixture &_Repo, TCVector<CStr> _Params) -> TCUnsafeFuture<CProcessLaunchActor::CSimpleLaunchResult>
		{
			CFile::fs_WriteStringToFile(_Repo.m_Root / "StdIn.txt", "", false);
#ifdef DPlatformFamily_Windows
			_Repo.m_Environment["MSYS2_ARG_CONV_EXCL"] = "*"; // Keep Git for Windows from converting stream names to local paths.
#endif
			TCVector<CStr> ShellParams = {"-c", "\"$0\" \"$@\" < StdIn.txt", _Repo.m_ToolDirectory / ("MTool" + CFile::mc_ExecutableExtension)};
			ShellParams.f_Insert(fg_Move(_Params));

			co_return co_await _Repo.f_Run(_Repo.m_Shell, fg_Move(ShellParams), _Repo.m_Root);
		}

		enum class EPerforceSettings
		{
			mc_Environment      // P4PORT, P4USER and P4CLIENT in the environment
			, mc_ConfigFile     // P4PORT and P4USER in the config file, P4CLIENT in the environment
			, mc_ConfigFileOnly // P4PORT, P4USER and P4CLIENT in the config file
			, mc_NoWorkspace    // P4PORT and P4USER in the config file, P4CLIENT unset
		};

		struct CPerforceMergeOptions
		{
			CStr m_DevWorkspace = "DevWork";     // Empty leaves the destination workspace for PerforceMerge to create
			CStr m_User = "tester";
			EPerforceSettings m_Settings = EPerforceSettings::mc_Environment;
			TCVector<CStr> m_Params;
			CStr m_AskUser;                      // MTool_AskUser
			CStr m_StdIn;                        // Piped to PerforceMerge when m_bStdIn
			bool m_bStdIn = false;
			bool m_bStdInFromFile = false;       // Redirect stdin from an empty file.
			bool m_bOtherUserWorkspace = false;  // Another user's workspace on the destination stream and host
			bool m_bConfigUnset = false;         // Unset P4CONFIG in the tool's environment.
			CStr m_ConfigFileName = ".p4config"; // P4CONFIG in the environment and the name of the config file written
		};

		struct CPerforceMergeRun
		{
			CProcessLaunchActor::CSimpleLaunchResult m_Result;
			CStr m_DevRoot;
			CStr m_DevWorkspace;
			CStr m_Port;
			TCVector<CStr> m_Unresolved;  // Unresolved files in the destination workspace.
			TCVector<CStr> m_Opened;      // Opened files in the destination workspace.
			TCVector<CStr> m_OtherOpened; // Opened files in the other user's workspace.
			TCMap<CStr, CStr> m_Contents; // Destination file contents after the merge attempt.
			TCVector<CStr> m_Workspaces;
			bool m_bDevWorkspaceExists = false;
			bool m_bSubmitted = false;
		};

		// Both.txt has edits on separate lines in Main and Dev. Clash.txt has conflicting edits.
		// A safe resolve leaves both files open for manual resolution.
		// Include depot and stream names in the roots so PerforceMerge can derive the destination root.
		auto fg_RunPerforceMerge(CRepositoryFixture &_Repo, CPerforceMergeOptions _Options) -> TCUnsafeFuture<CPerforceMergeRun>
		{
			using namespace NPerforce;
			using CPerforceFile = CPerforceTestServer::CFile;

			CPerforceMergeRun Run;
			Run.m_DevRoot = _Repo.m_Root / "Streams/Dev";
			CStr MainRoot = _Repo.m_Root / "Streams/Main";
			CStr OtherRoot = _Repo.m_Root / "Other/Streams/Dev";
			CStr Host = "PerforceTestServer";
			// The workspace that PerforceMerge creates is named for the user, host, depot and stream.
			Run.m_DevWorkspace = _Options.m_DevWorkspace ? _Options.m_DevWorkspace : CStr("{}_{}_Streams_Dev"_f << _Options.m_User << Host);

			TCActor<CPerforceTestServer> Server = fg_Construct<CPerforceTestServer>();
			co_await Server(&CPerforceTestServer::f_Start, _Repo.m_Root / "Perforce", _Options.m_User);
			auto ServerCleanup = co_await fg_AsyncDestroy(Server);
			// PerforceMerge counts changes using integrations outside the stream views, which p4d disallows by default.
			co_await Server(&CPerforceTestServer::f_SetConfigurable, CStr("dm.integ.stream.allowdepotfilespec"), CStr("1"));
			CStr Port = co_await Server(&CPerforceTestServer::f_GetPort);
			co_await Server(&CPerforceTestServer::f_CreateStreamDepot, CStr("Streams"));
			co_await Server(&CPerforceTestServer::f_CreateMainlineStream, CStr("//Streams/Main"));
			co_await Server
				(
					&CPerforceTestServer::f_SubmitFiles
					, CStr("//Streams/Main")
					, TCVector<CPerforceFile>{{"Both.txt", "1\n2\n3\n4\n5\n"}, {"Clash.txt", "1\n2\n3\n"}, {"Theirs.txt", "a\nb\nc\n"}}
					, CStr("Add the files")
				)
			;

			auto Connection = co_await Server(&CPerforceTestServer::f_GetConnectionInfo, CStr());
			co_await
				(
					g_Dispatch(fg_BlockingActor())
					/ [Connection]
					{
						CPerforceClientThrow Client(Connection);
						Client.f_Login(CStr());
						fg_CreateDevelopmentStream(Client);
					}
					% "Failed to create the development stream"
				)
			;

			co_await Server
				(
					&CPerforceTestServer::f_SubmitFiles
					, CStr("//Streams/Dev")
					, TCVector<CPerforceFile>{{"Both.txt", "1 dev\n2\n3\n4\n5\n"}, {"Clash.txt", "1\n2 dev\n3\n"}}
					, CStr("Change the development stream")
				)
			;
			co_await Server
				(
					&CPerforceTestServer::f_SubmitFiles
					, CStr("//Streams/Main")
					, TCVector<CPerforceFile>{{"Both.txt", "1\n2\n3\n4\n5 main\n"}, {"Clash.txt", "1\n2 main\n3\n"}, {"Theirs.txt", "a\nb\nc main\n"}}
					, CStr("Change the mainline")
				)
			;

			// The destination client must belong to the configured user and host for PerforceMerge to find it.
			auto DevConnection = co_await Server(&CPerforceTestServer::f_GetConnectionInfo, Run.m_DevWorkspace);
			int64 DevHead = co_await
				(
					g_Dispatch(fg_BlockingActor()) / [Connection, DevConnection, Host, MainRoot, OtherRoot, DevRoot = Run.m_DevRoot, Options = _Options]() -> int64
					{
						CPerforceClientThrow Client(Connection);
						Client.f_Login(CStr());

						fg_CreateWorkspace(Client, "MainWork", "//Streams/Main", MainRoot, Host);
						if (Options.m_DevWorkspace)
						{
							fg_CreateWorkspace(Client, Options.m_DevWorkspace, "//Streams/Dev", DevRoot, Host);

							CPerforceClientThrow DevClient(DevConnection);
							DevClient.f_Login(CStr());
							DevClient.f_Sync(DevRoot / "...");
						}

						if (Options.m_bOtherUserWorkspace)
						{
							NPerforce::CPerforceClient::CClient Spec;
							Spec.m_Owner = "other";
							Spec.m_Root = OtherRoot;
							Spec.m_Host = Host;
							Spec.m_Description = "Another user's workspace.";
							Spec.m_Options = {"allwrite", "clobber", "nocompress", "unlocked", "nomodtime", "rmdir"};
							Spec.m_Stream = "//Streams/Dev";
							Client.f_SetClient("OtherDev", Spec);
						}

						return Client.f_GetHeadChangelist("//Streams/Dev/...");
					}
					% "Failed to create the workspaces"
				)
			;

			Run.m_Port = Port;
			_Repo.f_SetPerforceEnvironment();
			_Repo.m_Environment["P4CONFIG"] = _Options.m_ConfigFileName;
			switch (_Options.m_Settings)
			{
			case EPerforceSettings::mc_Environment:
				_Repo.m_Environment["P4PORT"] = Port;
				_Repo.m_Environment["P4USER"] = _Options.m_User;
				_Repo.m_Environment["P4CLIENT"] = "MainWork";
				break;
			case EPerforceSettings::mc_ConfigFile:
				CFile::fs_WriteStringToFile(_Repo.m_Root / _Options.m_ConfigFileName, "P4PORT={}\nP4USER={}\n"_f << Port << _Options.m_User, false);
				_Repo.m_Environment["P4CLIENT"] = "MainWork";
				break;
			case EPerforceSettings::mc_ConfigFileOnly:
				CFile::fs_WriteStringToFile(_Repo.m_Root / _Options.m_ConfigFileName, "P4PORT={}\nP4USER={}\nP4CLIENT=MainWork\n"_f << Port << _Options.m_User, false);
				break;
			case EPerforceSettings::mc_NoWorkspace:
				CFile::fs_WriteStringToFile(_Repo.m_Root / _Options.m_ConfigFileName, "P4PORT={}\nP4USER={}\n"_f << Port << _Options.m_User, false);
				break;
			}
			if (_Options.m_bConfigUnset)
				_Repo.m_Environment.f_Remove("P4CONFIG");
			_Repo.m_Environment["P4HOST"] = Host;
			_Repo.m_Environment["P4TICKETS"] = Connection.m_TicketFile;
			if (_Options.m_AskUser)
				_Repo.m_Environment["MTool_AskUser"] = _Options.m_AskUser;

			TCVector<CStr> Params = {"PerforceMerge", "Stream=//Streams/Main", "Direction=Child"};
			Params.f_Insert(_Options.m_Params);
			if (_Options.m_bStdIn)
				Run.m_Result = co_await _Repo.f_ToolWithStdIn(Params, _Options.m_StdIn);
			else if (_Options.m_bStdInFromFile)
				Run.m_Result = co_await fg_RunToolWithStdInFromEmptyFile(_Repo, Params);
			else
				Run.m_Result = co_await _Repo.f_Tool(Params);

			auto [bDevWorkspaceExists, Unresolved, Opened, OtherOpened, DevHeadAfter, Workspaces] = co_await
				(
					g_Dispatch(fg_BlockingActor()) / [Connection, DevConnection, Options = _Options]() -> TCTuple<bool, TCVector<CStr>, TCVector<CStr>, TCVector<CStr>, int64, TCVector<CStr>>
					{
						CPerforceClientThrow Client(Connection);
						Client.f_Login(CStr());

						int64 DevHeadAfter = Client.f_GetHeadChangelist("//Streams/Dev/...");
						TCVector<CStr> OtherOpened;
						if (Options.m_bOtherUserWorkspace)
							OtherOpened = Client.f_GetOpened(CStr(), "OtherDev");

						TCVector<CStr> Workspaces = fg_GetWorkspaces(Client);

						if (Client.f_GetClients(DevConnection.m_Client).f_IsEmpty())
							return {false, {}, {}, OtherOpened, DevHeadAfter, Workspaces};

						CPerforceClientThrow DevClient(DevConnection);
						DevClient.f_Login(CStr());

						return
							{
								true
								, DevClient.f_GetFileStatClientFiles({"-Ru", "//Streams/Dev/..."})
								, DevClient.f_GetOpened(CStr(), DevConnection.m_Client)
								, OtherOpened
								, DevHeadAfter
								, Workspaces
							}
						;
					}
					% "Failed to read the state of the destination workspace"
				)
			;

			Run.m_bDevWorkspaceExists = bDevWorkspaceExists;
			Run.m_Unresolved = fg_Move(Unresolved);
			Run.m_Opened = fg_Move(Opened);
			Run.m_OtherOpened = fg_Move(OtherOpened);
			Run.m_bSubmitted = DevHeadAfter != DevHead;
			Run.m_Workspaces = fg_Move(Workspaces);
			for (auto &pName : {"Both.txt", "Clash.txt", "Theirs.txt"})
			{
				if (CFile::fs_FileExists(Run.m_DevRoot / pName))
					Run.m_Contents[pName] = CFile::fs_ReadStringFromFile(Run.m_DevRoot / pName, true);
			}

			co_return fg_Move(Run);
		}

		void fg_CheckMergedNotSubmitted(CPerforceMergeRun const &_Run, CStr const &_Output)
		{
			using namespace NPerforce;

			DMibExpect(_Run.m_Result.m_ExitCode, ==, 0u);
			DMibExpectFalse(_Run.m_bSubmitted);
			DMibExpect(_Run.m_Unresolved, ==, (TCVector<CStr>{_Run.m_DevRoot / "Both.txt", _Run.m_DevRoot / "Clash.txt"}));
			DMibExpect(_Run.m_Contents.f_FindEqual("Both.txt") ? *_Run.m_Contents.f_FindEqual("Both.txt") : CStr(), ==, CPerforceTestServer::fs_WorkspaceText("1 dev\n2\n3\n4\n5\n"));
			DMibExpect(_Run.m_Contents.f_FindEqual("Theirs.txt") ? *_Run.m_Contents.f_FindEqual("Theirs.txt") : CStr(), ==, CPerforceTestServer::fs_WorkspaceText("a\nb\nc main\n"));
			DMibExpect(_Output.f_Find(_Run.m_DevRoot / "Both.txt"), >=, 0);
			DMibExpect(_Output.f_Find(_Run.m_DevRoot / "Clash.txt"), >=, 0);
			DMibExpect(_Output.f_Find(CStr("p4 -p '{}' -u tester -H PerforceTestServer -c {} resolve -c "_f << _Run.m_Port << _Run.m_DevWorkspace)), >=, 0);
		}

		struct CPerforceUnshelveRun
		{
			CProcessLaunchActor::CSimpleLaunchResult m_Result;
			CStr m_DevRoot;
			CStr m_Port;
			TCVector<CStr> m_Unresolved; // Unresolved files in Dev's workspace.
		};

		// The shelf and Dev edit different lines of Both.txt. It still needs manual resolution.
		// The .p4config and P4HOST select the connection and host-bound clients.
		auto fg_RunPerforceUnshelve(CRepositoryFixture &_Repo, CStr _Host) -> TCUnsafeFuture<CPerforceUnshelveRun>
		{
			using namespace NPerforce;
			using CPerforceFile = CPerforceTestServer::CFile;

			CPerforceUnshelveRun Run;
			Run.m_DevRoot = _Repo.m_Root / "Dev";
			CStr MainRoot = _Repo.m_Root / "Main";

			TCActor<CPerforceTestServer> Server = fg_Construct<CPerforceTestServer>();
			co_await Server(&CPerforceTestServer::f_Start, _Repo.m_Root / "Perforce", CStr("tester"));
			auto ServerCleanup = co_await fg_AsyncDestroy(Server);
			// p4d must allow integrations outside the stream views for the unshelve's branch mapping.
			co_await Server(&CPerforceTestServer::f_SetConfigurable, CStr("dm.integ.stream.allowdepotfilespec"), CStr("1"));
			Run.m_Port = co_await Server(&CPerforceTestServer::f_GetPort);
			co_await Server(&CPerforceTestServer::f_CreateStreamDepot, CStr("Streams"));
			co_await Server(&CPerforceTestServer::f_CreateMainlineStream, CStr("//Streams/Main"));
			co_await Server
				(
					&CPerforceTestServer::f_SubmitFiles
					, CStr("//Streams/Main")
					, TCVector<CPerforceFile>{{"Both.txt", "1\n2\n3\n4\n5\n"}, {"Theirs.txt", "a\nb\nc\n"}}
					, CStr("Add the files")
				)
			;

			auto Connection = co_await Server(&CPerforceTestServer::f_GetConnectionInfo, CStr());
			co_await
				(
					g_Dispatch(fg_BlockingActor())
					/ [Connection]
					{
						CPerforceClientThrow Client(Connection);
						Client.f_Login(CStr());
						fg_CreateDevelopmentStream(Client);
					}
					% "Failed to create the development stream"
				)
			;

			co_await Server(&CPerforceTestServer::f_SubmitFiles, CStr("//Streams/Dev"), TCVector<CPerforceFile>{{"Both.txt", "1 dev\n2\n3\n4\n5\n"}}, CStr("Change the development stream"));

			auto MainConnection = co_await Server(&CPerforceTestServer::f_GetConnectionInfo, CStr("MainWork"));
			MainConnection.m_Host = _Host;
			auto DevConnection = co_await Server(&CPerforceTestServer::f_GetConnectionInfo, CStr("DevWork"));
			DevConnection.m_Host = _Host;

			uint32 Shelved = co_await
				(
					g_Dispatch(fg_BlockingActor()) / [Connection, MainConnection, DevConnection, Host = _Host, MainRoot, DevRoot = Run.m_DevRoot]() -> uint32
					{
						CPerforceClientThrow Client(Connection);
						Client.f_Login(CStr());
						fg_CreateWorkspace(Client, "MainWork", "//Streams/Main", MainRoot, Host);
						fg_CreateWorkspace(Client, "DevWork", "//Streams/Dev", DevRoot, Host);

						CPerforceClientThrow MainClient(MainConnection);
						MainClient.f_Login(CStr());
						MainClient.f_Sync(MainRoot / "...");
						MainClient.f_OpenForEdit(MainRoot / "Both.txt");
						MainClient.f_OpenForEdit(MainRoot / "Theirs.txt");
						CFile::fs_WriteStringToFile(MainRoot / "Both.txt", "1\n2\n3\n4\n5 main\n", false);
						CFile::fs_WriteStringToFile(MainRoot / "Theirs.txt", "a\nb\nc main\n", false);
						TCVector<CStr> Files = {"//Streams/Main/Both.txt", "//Streams/Main/Theirs.txt"};
						uint32 Changelist = MainClient.f_CreateChangelist("Change the mainline", {}, Files);
						MainClient.f_ShelveChangelist(Changelist, false, false, Files);

						CPerforceClientThrow DevClient(DevConnection);
						DevClient.f_Login(CStr());
						DevClient.f_Sync(DevRoot / "...");

						return Changelist;
					}
					% "Failed to shelve the change"
				)
			;

			_Repo.f_SetPerforceEnvironment();
			CFile::fs_WriteStringToFile(_Repo.m_Root / ".p4config", "P4PORT={}\nP4USER=tester\nP4CLIENT=DevWork\n"_f << Run.m_Port, false);
			_Repo.m_Environment["P4HOST"] = _Host;
			_Repo.m_Environment["P4TICKETS"] = Connection.m_TicketFile;

			Run.m_Result = co_await _Repo.f_Tool({"PerforceUnshelveRelatedStream", "ChangeList={}"_f << Shelved});

			Run.m_Unresolved = co_await
				(
					g_Dispatch(fg_BlockingActor()) / [DevConnection]() -> TCVector<CStr>
					{
						CPerforceClientThrow Client(DevConnection);
						Client.f_Login(CStr());

						return Client.f_GetFileStatClientFiles({"-Ru", "//Streams/Dev/..."});
					}
					% "Failed to read the state of Dev's workspace"
				)
			;

			co_return fg_Move(Run);
		}

		struct CPerforceForceDeleteRun
		{
			CProcessLaunchActor::CSimpleLaunchResult m_Result;
			TCVector<NPerforce::CPerforceClient::CChangeList> m_Pending;
		};

		auto fg_RunPerforceForceDeleteChangelist(CRepositoryFixture &_Repo) -> TCUnsafeFuture<CPerforceForceDeleteRun>
		{
			using namespace NPerforce;
			using CPerforceFile = CPerforceTestServer::CFile;

			CPerforceForceDeleteRun Run;
			CStr MainRoot = _Repo.m_Root / "Main";

			TCActor<CPerforceTestServer> Server = fg_Construct<CPerforceTestServer>();
			co_await Server(&CPerforceTestServer::f_Start, _Repo.m_Root / "Perforce", CStr("tester"));
			auto ServerCleanup = co_await fg_AsyncDestroy(Server);
			CStr Port = co_await Server(&CPerforceTestServer::f_GetPort);
			co_await Server(&CPerforceTestServer::f_CreateStreamDepot, CStr("Streams"));
			co_await Server(&CPerforceTestServer::f_CreateMainlineStream, CStr("//Streams/Main"));
			co_await Server(&CPerforceTestServer::f_SubmitFiles, CStr("//Streams/Main"), TCVector<CPerforceFile>{{"File.txt", "1\n"}}, CStr("Add the file"));
			co_await Server(&CPerforceTestServer::f_CreateClient, CStr("MainWork"), CStr("//Streams/Main"), MainRoot);

			auto Connection = co_await Server(&CPerforceTestServer::f_GetConnectionInfo, CStr());
			auto MainConnection = co_await Server(&CPerforceTestServer::f_GetConnectionInfo, CStr("MainWork"));

			uint32 Shelved = co_await
				(
					g_Dispatch(fg_BlockingActor()) / [MainConnection, MainRoot]() -> uint32
					{
						CPerforceClientThrow MainClient(MainConnection);
						MainClient.f_Login(CStr());
						MainClient.f_Sync(MainRoot / "...");
						MainClient.f_OpenForEdit(MainRoot / "File.txt");
						CFile::fs_WriteStringToFile(MainRoot / "File.txt", "1 main\n", false);
						TCVector<CStr> Files = {"//Streams/Main/File.txt"};
						uint32 Changelist = MainClient.f_CreateChangelist("Change the file", {}, Files);
						MainClient.f_ShelveChangelist(Changelist, false, false, Files);
						// Leave the shelf as the only thing blocking deletion.
						MainClient.f_RevertChangelist(Changelist, false);

						return Changelist;
					}
					% "Failed to shelve the change"
				)
			;

			_Repo.f_SetPerforceEnvironment();
			_Repo.m_Environment["P4PORT"] = Port;
			_Repo.m_Environment["P4USER"] = "tester";
			_Repo.m_Environment["P4CLIENT"] = "MainWork";
			_Repo.m_Environment["P4HOST"] = MainConnection.m_Host;
			_Repo.m_Environment["P4TICKETS"] = Connection.m_TicketFile;

			Run.m_Result = co_await _Repo.f_ToolWithStdIn({"PerforceForceDeleteChangelist", "Changelist={}"_f << Shelved}, "y\n");

			Run.m_Pending = co_await
				(
					g_Dispatch(fg_BlockingActor()) / [Connection]() -> TCVector<CPerforceClient::CChangeList>
					{
						CPerforceClientThrow Client(Connection);
						Client.f_Login(CStr());

						return Client.f_GetChangelists(CStr(), false, CStr(), "pending");
					}
					% "Failed to read the pending changelists"
				)
			;

			co_return fg_Move(Run);
		}

		struct CPerforceCreateStreamRun
		{
			CProcessLaunchActor::CSimpleLaunchResult m_Result;
			bool m_bStreamExists = false;
			bool m_bPopulated = false;
		};

		auto fg_RunPerforceCreateStream(CRepositoryFixture &_Repo) -> TCUnsafeFuture<CPerforceCreateStreamRun>
		{
			using namespace NPerforce;
			using CPerforceFile = CPerforceTestServer::CFile;

			CPerforceCreateStreamRun Run;

			TCActor<CPerforceTestServer> Server = fg_Construct<CPerforceTestServer>();
			co_await Server(&CPerforceTestServer::f_Start, _Repo.m_Root / "Perforce", CStr("tester"));
			auto ServerCleanup = co_await fg_AsyncDestroy(Server);
			CStr Port = co_await Server(&CPerforceTestServer::f_GetPort);
			co_await Server(&CPerforceTestServer::f_CreateStreamDepot, CStr("Streams"));
			co_await Server(&CPerforceTestServer::f_CreateMainlineStream, CStr("//Streams/Main"));
			co_await Server(&CPerforceTestServer::f_SubmitFiles, CStr("//Streams/Main"), TCVector<CPerforceFile>{{"File.txt", "1\n"}}, CStr("Add the file"));
			co_await Server(&CPerforceTestServer::f_CreateClient, CStr("MainWork"), CStr("//Streams/Main"), _Repo.m_Root / "Main");

			auto Connection = co_await Server(&CPerforceTestServer::f_GetConnectionInfo, CStr());

			_Repo.f_SetPerforceEnvironment();
			_Repo.m_Environment["P4PORT"] = Port;
			_Repo.m_Environment["P4USER"] = "tester";
			_Repo.m_Environment["P4CLIENT"] = "MainWork";
			_Repo.m_Environment["P4HOST"] = Connection.m_Host;
			_Repo.m_Environment["P4TICKETS"] = Connection.m_TicketFile;

			Run.m_Result = co_await _Repo.f_ToolWithStdIn({"PerforceCreateStream", "Stream=//Streams/Main", "Type=Normal", "NewStreamName=Feature", "Quite=true"}, "");

			auto [bStreamExists, bPopulated] = co_await
				(
					g_Dispatch(fg_BlockingActor()) / [Connection]() -> TCTuple<bool, bool>
					{
						CPerforceClientThrow Client(Connection);
						Client.f_Login(CStr());

						bool bStreamExists = Client.f_StreamExists("//Streams/Feature");
						return {bStreamExists, bStreamExists && Client.f_FileExistsInDepot("//Streams/Feature/File.txt")};
					}
					% "Failed to read the created stream"
				)
			;

			Run.m_bStreamExists = bStreamExists;
			Run.m_bPopulated = bPopulated;

			co_return fg_Move(Run);
		}

		struct CPerforceSwitchRun
		{
			CProcessLaunchActor::CSimpleLaunchResult m_Result;
			CStr m_Root;
			CStr m_Stream;
			TCMap<CStr, CStr> m_Contents;
		};

		auto fg_RunPerforceSwitchWorkspaceTaskStream(CRepositoryFixture &_Repo) -> TCUnsafeFuture<CPerforceSwitchRun>
		{
			using namespace NPerforce;
			using CPerforceFile = CPerforceTestServer::CFile;

			CPerforceSwitchRun Run;
			Run.m_Root = _Repo.m_Root / "Work";
			CStr Host = "PerforceTestServer";

			TCActor<CPerforceTestServer> Server = fg_Construct<CPerforceTestServer>();
			co_await Server(&CPerforceTestServer::f_Start, _Repo.m_Root / "Perforce", CStr("tester"));
			auto ServerCleanup = co_await fg_AsyncDestroy(Server);
			CStr Port = co_await Server(&CPerforceTestServer::f_GetPort);
			co_await Server(&CPerforceTestServer::f_CreateStreamDepot, CStr("Streams"));
			co_await Server(&CPerforceTestServer::f_CreateMainlineStream, CStr("//Streams/Main"));
			co_await Server
				(
					&CPerforceTestServer::f_SubmitFiles
					, CStr("//Streams/Main")
					, TCVector<CPerforceFile>{{"A.txt", "a\n"}, {"B.txt", "b\n"}, {"C.txt", "c\n"}}
					, CStr("Add the files")
				)
			;

			auto Connection = co_await Server(&CPerforceTestServer::f_GetConnectionInfo, CStr());
			co_await
				(
					g_Dispatch(fg_BlockingActor())
					/ [Connection, Host, Root = Run.m_Root]
					{
						CPerforceClientThrow Client(Connection);
						Client.f_Login(CStr());

						NPerforce::CPerforceClient::CStream Spec;
						Spec.m_Name = "Task";
						Spec.m_Parent = "//Streams/Main";
						Spec.m_Type = "task";
						Spec.m_Description = "Created by the test.";
						Spec.m_Options = {"allsubmit", "unlocked", "toparent", "fromparent", "mergedown"};
						Spec.m_Paths = {"share ..."};
						Client.f_SetStream("//Streams/Task", Spec);

						fg_CreateWorkspace(Client, "TaskWork", "//Streams/Task", Root, Host);
					}
					% "Failed to create the task stream and its workspace"
				)
			;

			_Repo.f_SetPerforceEnvironment();
			_Repo.m_Environment["P4PORT"] = Port;
			_Repo.m_Environment["P4USER"] = "tester";
			_Repo.m_Environment["P4CLIENT"] = "TaskWork";
			_Repo.m_Environment["P4HOST"] = Host;
			_Repo.m_Environment["P4TICKETS"] = Connection.m_TicketFile;

			Run.m_Result = co_await fg_RunToolWithStdInFromEmptyFile(_Repo, {"PerforceSwitchWorkspaceTaskStream", "Stream=//Streams/Main"});

			auto ClientSpec = co_await Server(&CPerforceTestServer::f_GetClientSpec, CStr("TaskWork"));
			if (auto pStream = ClientSpec.f_GetMember("Stream"))
				Run.m_Stream = pStream->f_AsString();

			for (auto &pName : {"A.txt", "B.txt", "C.txt"})
			{
				if (CFile::fs_FileExists(Run.m_Root / pName))
					Run.m_Contents[pName] = CFile::fs_ReadStringFromFile(Run.m_Root / pName, true);
			}

			co_return fg_Move(Run);
		}
	}

	struct CPerforceMerge_Tests : CTest
	{
		void f_DoTests();
	};

	void CPerforceMerge_Tests::f_DoTests()
	{
		// Both.txt needs manual resolution even though the edits are on separate lines.
		DMibTestSuite("PerforceMerge") -> TCFuture<void>
		{
			if (NPerforce::CPerforceTestServer::fs_FindServerExecutable().f_IsEmpty())
			{
				DMibConOut("{}\n", "Skipping the Perforce merge tests: p4d was not found in PATH");
				co_return {};
			}

			DMibTestCategory("Submit") -> TCFuture<void>
			{
				CRepositoryFixture Repo;
				co_await Repo.f_Init();

				// Quotes and dollar signs in the user and client names exercise Bash quoting. Perforce client names cannot
				// contain whitespace.
				CPerforceMergeOptions Options;
				Options.m_DevWorkspace = "Dev$Work's";
				Options.m_User = "Merge$User's";
				Options.m_Settings = EPerforceSettings::mc_ConfigFile;
				Options.m_Params = {"Confirm=yes"};
				auto Run = co_await fg_RunPerforceMerge(Repo, fg_Move(Options));
				CStr Output = Run.m_Result.f_GetCombinedOut();
				if (Run.m_Result.m_ExitCode == 0 || Output.f_Find(Run.m_DevRoot / "Both.txt") < 0)
					DMibConOut("PerforceMerge output:\n{}\n", Output);

				DMibExpect(Run.m_Result.m_ExitCode, !=, 0u);
				DMibExpectFalse(Run.m_bSubmitted);
				DMibExpect(Run.m_Unresolved, ==, (TCVector<CStr>{Run.m_DevRoot / "Both.txt", Run.m_DevRoot / "Clash.txt"}));
				DMibExpect(Run.m_Contents["Both.txt"], ==, NPerforce::CPerforceTestServer::fs_WorkspaceText("1 dev\n2\n3\n4\n5\n"));
				DMibExpect(Run.m_Contents["Clash.txt"], ==, NPerforce::CPerforceTestServer::fs_WorkspaceText("1\n2 dev\n3\n"));
				DMibExpect(Run.m_Contents["Theirs.txt"], ==, NPerforce::CPerforceTestServer::fs_WorkspaceText("a\nb\nc main\n"));
				DMibExpect(Output.f_Find("Confirm=Yes"), >=, 0);
				DMibExpect(Output.f_Find(Run.m_DevRoot / "Both.txt"), >=, 0);
				DMibExpect(Output.f_Find(Run.m_DevRoot / "Clash.txt"), >=, 0);
				DMibExpect(Output.f_Find(Run.m_DevRoot / "Theirs.txt"), <, 0);
				CStr Connection = "p4 -p '{}' -u 'Merge$User'\\''s' -H PerforceTestServer -c 'Dev$Work'\\''s'"_f << Run.m_Port;
				DMibExpect(Output.f_Find(Connection + " resolve -c "), >=, 0);
				DMibExpect(Output.f_Find(Connection + " submit -c "), >=, 0);

				co_return {};
			};

			DMibTestCategory("NoSubmit") -> TCFuture<void>
			{
				CRepositoryFixture Repo;
				co_await Repo.f_Init();

				CPerforceMergeOptions Options;
				Options.m_Params = {"Confirm=NoSubmit"};
				auto Run = co_await fg_RunPerforceMerge(Repo, fg_Move(Options));
				CStr Output = Run.m_Result.f_GetCombinedOut();
				if (Run.m_Result.m_ExitCode != 0 || Output.f_Find(Run.m_DevRoot / "Both.txt") < 0)
					DMibConOut("PerforceMerge output:\n{}\n", Output);

				fg_CheckMergedNotSubmitted(Run, Output);
				DMibExpect(Output.f_Find("Confirm=NoSubmit"), >=, 0);

				co_return {};
			};

			DMibTestCategory("EmptyConfirm") -> TCFuture<void>
			{
				CRepositoryFixture Repo;
				co_await Repo.f_Init();

				CPerforceMergeOptions Options;
				Options.m_Params = {"Confirm="};
				Options.m_bStdIn = true;
				Options.m_StdIn = "NoSubmit\n";
				auto Run = co_await fg_RunPerforceMerge(Repo, fg_Move(Options));
				CStr Output = Run.m_Result.f_GetCombinedOut();
				if (Run.m_Result.m_ExitCode == 0 || Output.f_Find("Set Confirm to") < 0)
					DMibConOut("PerforceMerge output:\n{}\n", Output);

				DMibExpect(Run.m_Result.m_ExitCode, !=, 0u);
				DMibExpect(Output.f_Find("Set Confirm to Yes, No or NoSubmit."), >=, 0);
				DMibExpectFalse(Run.m_bSubmitted);
				DMibExpect(Run.m_Opened, ==, TCVector<CStr>());

				co_return {};
			};

			DMibTestCategory("AskUserEnvironment") -> TCFuture<void>
			{
				CRepositoryFixture Repo;
				co_await Repo.f_Init();

				CPerforceMergeOptions Options;
				Options.m_AskUser = "NoSubmit";
				auto Run = co_await fg_RunPerforceMerge(Repo, fg_Move(Options));
				CStr Output = Run.m_Result.f_GetCombinedOut();
				if (Run.m_Result.m_ExitCode != 0 || Output.f_Find(Run.m_DevRoot / "Both.txt") < 0)
					DMibConOut("PerforceMerge output:\n{}\n", Output);

				fg_CheckMergedNotSubmitted(Run, Output);

				co_return {};
			};

			co_return {};
		};

		DMibTestSuite("PerforceMergeSettings") -> TCFuture<void>
		{
			if (NPerforce::CPerforceTestServer::fs_FindServerExecutable().f_IsEmpty())
			{
				DMibConOut("{}\n", "Skipping the Perforce merge tests: p4d was not found in PATH");
				co_return {};
			}

			DMibTestCategory("ConfigFileOnly") -> TCFuture<void>
			{
				CRepositoryFixture Repo;
				co_await Repo.f_Init();

				CPerforceMergeOptions Options;
				Options.m_DevWorkspace = "";
				Options.m_Settings = EPerforceSettings::mc_ConfigFileOnly;
				Options.m_Params = {"Confirm=NoSubmit"};
				auto Run = co_await fg_RunPerforceMerge(Repo, fg_Move(Options));
				CStr Output = Run.m_Result.f_GetCombinedOut();
				if (Run.m_Result.m_ExitCode != 0 || Output.f_Find(Run.m_DevRoot / "Both.txt") < 0)
					DMibConOut("PerforceMerge output:\n{}\n", Output);

				DMibExpectTrue(Run.m_bDevWorkspaceExists);
				fg_CheckMergedNotSubmitted(Run, Output);
				DMibExpect(Output.f_Find(CStr("P4PORT={}\n"_f << Run.m_Port)), >=, 0);
				DMibExpect(Output.f_Find("P4USER=tester\n"), >=, 0);
				DMibExpect(Output.f_Find("P4CLIENT=MainWork\n"), >=, 0);

				co_return {};
			};

			DMibTestCategory("ConfigUnset") -> TCFuture<void>
			{
				CRepositoryFixture Repo;
				co_await Repo.f_Init();

				CPerforceMergeOptions Options;
				Options.m_Settings = EPerforceSettings::mc_ConfigFileOnly;
				Options.m_Params = {"Confirm=NoSubmit"};
				Options.m_bConfigUnset = true;
				auto Run = co_await fg_RunPerforceMerge(Repo, fg_Move(Options));
				CStr Output = Run.m_Result.f_GetCombinedOut();
				if (Run.m_Result.m_ExitCode != 0 || Output.f_Find(Run.m_DevRoot / "Both.txt") < 0)
					DMibConOut("PerforceMerge output:\n{}\n", Output);

				fg_CheckMergedNotSubmitted(Run, Output);
				DMibExpect(Output.f_Find("P4CLIENT=MainWork\n"), >=, 0);
#ifndef DPlatformFamily_Windows
				// On Windows, the client saves P4CONFIG in HKCU\Software\Perforce\Environment, outside the fixture.
				DMibExpect(Output.f_Find("Setting P4CONFIG to .p4config"), >=, 0);
				CStr EnviroFile = Repo.m_Root / "p4enviro";
				CStr Enviro = CFile::fs_FileExists(EnviroFile) ? CFile::fs_ReadStringFromFile(EnviroFile, true) : CStr();
				DMibExpect(Enviro.f_Find("P4CONFIG=.p4config\n"), >=, 0);
#endif

				co_return {};
			};

			DMibTestCategory("ConfigInEnvironment") -> TCFuture<void>
			{
				CRepositoryFixture Repo;
				co_await Repo.f_Init();

				CPerforceMergeOptions Options;
				Options.m_Settings = EPerforceSettings::mc_ConfigFileOnly;
				Options.m_Params = {"Confirm=NoSubmit"};
				Options.m_ConfigFileName = "project.p4config";
				auto Run = co_await fg_RunPerforceMerge(Repo, fg_Move(Options));
				CStr Output = Run.m_Result.f_GetCombinedOut();
				if (Run.m_Result.m_ExitCode != 0 || Output.f_Find(Run.m_DevRoot / "Both.txt") < 0)
					DMibConOut("PerforceMerge output:\n{}\n", Output);

				fg_CheckMergedNotSubmitted(Run, Output);
				DMibExpect(Output.f_Find("P4CLIENT=MainWork\n"), >=, 0);
				DMibExpect(Output.f_Find("Setting P4CONFIG"), <, 0);

				co_return {};
			};

			DMibTestCategory("ConfigEmptyInEnvironment") -> TCFuture<void>
			{
				CRepositoryFixture Repo;
				co_await Repo.f_Init();

				CPerforceMergeOptions Options;
				Options.m_Params = {"Confirm=NoSubmit"};
				Options.m_ConfigFileName = "";
				auto Run = co_await fg_RunPerforceMerge(Repo, fg_Move(Options));
				CStr Output = Run.m_Result.f_GetCombinedOut();
				if (Run.m_Result.m_ExitCode != 0 || Output.f_Find(Run.m_DevRoot / "Both.txt") < 0)
					DMibConOut("PerforceMerge output:\n{}\n", Output);

				fg_CheckMergedNotSubmitted(Run, Output);
				DMibExpect(Output.f_Find("Setting P4CONFIG"), <, 0);

				co_return {};
			};

			DMibTestCategory("OtherUserWorkspace") -> TCFuture<void>
			{
				CRepositoryFixture Repo;
				co_await Repo.f_Init();

				CPerforceMergeOptions Options;
				Options.m_Settings = EPerforceSettings::mc_ConfigFile;
				Options.m_Params = {"Confirm=NoSubmit"};
				Options.m_bOtherUserWorkspace = true;
				auto Run = co_await fg_RunPerforceMerge(Repo, fg_Move(Options));
				CStr Output = Run.m_Result.f_GetCombinedOut();
				if (Run.m_Result.m_ExitCode != 0 || Output.f_Find(Run.m_DevRoot / "Both.txt") < 0)
					DMibConOut("PerforceMerge output:\n{}\n", Output);

				fg_CheckMergedNotSubmitted(Run, Output);
				DMibExpect(Run.m_OtherOpened, ==, TCVector<CStr>());

				co_return {};
			};

			DMibTestCategory("NoWorkspaceInEffect") -> TCFuture<void>
			{
				CRepositoryFixture Repo;
				co_await Repo.f_Init();

				CPerforceMergeOptions Options;
				Options.m_DevWorkspace = "";
				Options.m_Settings = EPerforceSettings::mc_NoWorkspace;
				Options.m_Params = {"Confirm=NoSubmit"};
				auto Run = co_await fg_RunPerforceMerge(Repo, fg_Move(Options));
				CStr Output = Run.m_Result.f_GetCombinedOut();
				CStr Error = "There is no Perforce workspace named";
				if (Run.m_Result.m_ExitCode == 0 || Output.f_Find(Error) < 0)
					DMibConOut("PerforceMerge output:\n{}\n", Output);

				DMibExpect(Run.m_Result.m_ExitCode, !=, 0u);
				DMibExpect(Output.f_Find(Error), >=, 0);
				DMibExpect(Output.f_Find("Choose the workspace with P4CLIENT"), >=, 0);
				DMibExpect(Output.f_Find("Are you sure you want to do the merge?"), <, 0);
				DMibExpect(Output.f_Find("Confirm=NoSubmit"), <, 0);
				DMibExpectFalse(Run.m_bSubmitted);
				DMibExpect(Run.m_Workspaces, ==, TCVector<CStr>{"MainWork"});

				co_return {};
			};

			co_return {};
		};

		DMibTestSuite("PerforceMergeStandardInput") -> TCFuture<void>
		{
			if (NPerforce::CPerforceTestServer::fs_FindServerExecutable().f_IsEmpty())
			{
				DMibConOut("{}\n", "Skipping the Perforce merge tests: p4d was not found in PATH");
				co_return {};
			}

			DMibTestCategory("NoAnswer") -> TCFuture<void>
			{
				CRepositoryFixture Repo;
				co_await Repo.f_Init();

				CPerforceMergeOptions Options;
				Options.m_bStdIn = true;
				auto Run = co_await fg_RunPerforceMerge(Repo, fg_Move(Options));
				CStr Output = Run.m_Result.f_GetCombinedOut();
				CStr ConfirmHint = "Confirm=No to stop after the test merge or Confirm=NoSubmit to leave changes open.";
				if (Run.m_Result.m_ExitCode == 0 || Output.f_Find(ConfirmHint) < 0)
					DMibConOut("PerforceMerge output:\n{}\n", Output);

				DMibExpect(Run.m_Result.m_ExitCode, !=, 0u);
				DMibExpect(Output.f_Find(ConfirmHint), >=, 0);
				DMibExpectFalse(Run.m_bSubmitted);
				DMibExpect(Run.m_Opened, ==, TCVector<CStr>());

				co_return {};
			};

			// The only eligible child is selected automatically. Confirm=NoSubmit bypasses the Windows reader, which rejects redirected files.
			DMibTestCategory("AnswersAsOptions") -> TCFuture<void>
			{
				CRepositoryFixture Repo;
				co_await Repo.f_Init();

				CPerforceMergeOptions Options;
				Options.m_Params = {"Child=0", "Confirm=NoSubmit"};
				Options.m_bStdInFromFile = true;
				auto Run = co_await fg_RunPerforceMerge(Repo, fg_Move(Options));
				CStr Output = Run.m_Result.f_GetCombinedOut();
				if (Run.m_Result.m_ExitCode != 0 || Output.f_Find(Run.m_DevRoot / "Both.txt") < 0)
					DMibConOut("PerforceMerge output:\n{}\n", Output);

				fg_CheckMergedNotSubmitted(Run, Output);
				DMibExpect(Output.f_Find("Confirm=NoSubmit"), >=, 0);

				co_return {};
			};

			DMibTestCategory("PipedAnswer") -> TCFuture<void>
			{
				CRepositoryFixture Repo;
				co_await Repo.f_Init();

				CPerforceMergeOptions Options;
				Options.m_bStdIn = true;
				Options.m_StdIn = "NoSubmit\n";
				auto Run = co_await fg_RunPerforceMerge(Repo, fg_Move(Options));
				CStr Output = Run.m_Result.f_GetCombinedOut();
				if (Run.m_Result.m_ExitCode != 0 || Output.f_Find(Run.m_DevRoot / "Both.txt") < 0)
					DMibConOut("PerforceMerge output:\n{}\n", Output);

				fg_CheckMergedNotSubmitted(Run, Output);

				co_return {};
			};

			co_return {};
		};

		// Use .p4config and P4HOST values that differ from the fixture's connection to check the reported commands.
		DMibTestSuite("PerforceUnshelveRelatedStream") -> TCFuture<void>
		{
			if (NPerforce::CPerforceTestServer::fs_FindServerExecutable().f_IsEmpty())
			{
				DMibConOut("{}\n", "Skipping the Perforce unshelve tests: p4d was not found in PATH");
				co_return {};
			}

			CRepositoryFixture Repo;
			co_await Repo.f_Init();

			auto Run = co_await fg_RunPerforceUnshelve(Repo, "Unshelve$Host's");
			CStr Output = Run.m_Result.f_GetCombinedOut();
			CStr Connection = "p4 -p '{}' -u tester -H 'Unshelve$Host'\\''s' -c DevWork"_f << Run.m_Port;
			if (Run.m_Result.m_ExitCode != 0 || Output.f_Find(Connection) < 0)
				DMibConOut("PerforceUnshelveRelatedStream output:\n{}\n", Output);

			DMibExpect(Run.m_Result.m_ExitCode, ==, 0u);
			DMibExpect(Run.m_Unresolved, ==, TCVector<CStr>{Run.m_DevRoot / "Both.txt"});
			DMibExpect(Output.f_Find(Run.m_DevRoot / "Both.txt"), >=, 0);
			DMibExpect(Output.f_Find(Run.m_DevRoot / "Theirs.txt"), <, 0);
			DMibExpect(Output.f_Find(Connection + " resolve -c "), >=, 0);
			DMibExpect(Output.f_Find(Connection + " submit -c "), >=, 0);

			co_return {};
		};

		DMibTestSuite("PerforceForceDeleteChangelist") -> TCFuture<void>
		{
			if (NPerforce::CPerforceTestServer::fs_FindServerExecutable().f_IsEmpty())
			{
				DMibConOut("{}\n", "Skipping the Perforce force delete tests: p4d was not found in PATH");
				co_return {};
			}

			CRepositoryFixture Repo;
			co_await Repo.f_Init();

			auto Run = co_await fg_RunPerforceForceDeleteChangelist(Repo);
			CStr Output = Run.m_Result.f_GetCombinedOut();
			if (Run.m_Result.m_ExitCode != 0 || !Run.m_Pending.f_IsEmpty())
				DMibConOut("PerforceForceDeleteChangelist output:\n{}\n", Output);

			DMibExpect(Run.m_Result.m_ExitCode, ==, 0u);
			DMibExpectTrue(Run.m_Pending.f_IsEmpty());

			co_return {};
		};

		DMibTestSuite("PerforceCreateStream") -> TCFuture<void>
		{
			if (NPerforce::CPerforceTestServer::fs_FindServerExecutable().f_IsEmpty())
			{
				DMibConOut("{}\n", "Skipping the Perforce create stream tests: p4d was not found in PATH");
				co_return {};
			}

			CRepositoryFixture Repo;
			co_await Repo.f_Init();

			auto Run = co_await fg_RunPerforceCreateStream(Repo);
			CStr Output = Run.m_Result.f_GetCombinedOut();
			if (Run.m_Result.m_ExitCode != 0 || !Run.m_bPopulated)
				DMibConOut("PerforceCreateStream output:\n{}\n", Output);

			DMibExpect(Run.m_Result.m_ExitCode, ==, 0u);
			DMibExpectTrue(Run.m_bStreamExists);
			DMibExpectTrue(Run.m_bPopulated);

			co_return {};
		};

		// The switch must finish syncing when redirected stdin supplies no abort input.
		DMibTestSuite("PerforceSwitchWorkspaceTaskStream") -> TCFuture<void>
		{
			if (NPerforce::CPerforceTestServer::fs_FindServerExecutable().f_IsEmpty())
			{
				DMibConOut("{}\n", "Skipping the Perforce switch tests: p4d was not found in PATH");
				co_return {};
			}

			CRepositoryFixture Repo;
			co_await Repo.f_Init();

			auto Run = co_await fg_RunPerforceSwitchWorkspaceTaskStream(Repo);
			CStr Output = Run.m_Result.f_GetCombinedOut();
			if (Run.m_Result.m_ExitCode != 0 || Run.m_Contents.f_GetLen() != 3)
				DMibConOut("PerforceSwitchWorkspaceTaskStream output:\n{}\n", Output);

			using NPerforce::CPerforceTestServer;

			DMibExpect(Run.m_Result.m_ExitCode, ==, 0u);
			DMibExpect(Run.m_Stream, ==, "//Streams/Main");
			DMibExpect
				(
					Run.m_Contents
					, ==
					,
					(
						TCMap<CStr, CStr>
						{
							{"A.txt", CPerforceTestServer::fs_WorkspaceText("a\n")}
							, {"B.txt", CPerforceTestServer::fs_WorkspaceText("b\n")}
							, {"C.txt", CPerforceTestServer::fs_WorkspaceText("c\n")}
						}
					)
				)
			;

			co_return {};
		};
	}

	DMibTestRegister(CPerforceMerge_Tests, Malterlib::Tool);
}
