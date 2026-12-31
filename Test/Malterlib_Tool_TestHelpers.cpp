// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_TestHelpers.h"

#include <Mib/Concurrency/AsyncDestroy>
#include <Mib/Cryptography/UUID>
#include <Mib/File/ExeFS>
#include <Mib/File/VirtualFSs/MalterlibFS>
#include <Mib/Stream/Streams/Vector>

#include <Mib/Perforce/TestServer>

#ifdef DPlatformFamily_Windows
#	include <Mib/Core/PlatformSpecific/WindowsRegistry>
#else
#	include <fcntl.h>
#	include <unistd.h>
#endif

namespace NMib::NTool::NTestHelpers
{
	CStr fg_Repeat(CStr const &_Text, umint _Count)
	{
		CStr Result;
		for (umint iRepeat = 0; iRepeat < _Count; ++iRepeat)
			Result += _Text;

		return Result;
	}

	// Encode the UTF-16 code units in the requested byte order. Include a BOM only if _Text starts with one.
	CByteVector fg_EncodeUTF16(CStr const &_Text, EEndian _Endian)
	{
		CWStr Units = _Text;
		NStream::TCBinaryStreamMemory<> Stream;
		NStream::fg_FeedEndianArrayToStream(Stream, Units.f_GetStr(), Units.f_GetLen(), _Endian);

		return Stream.f_MoveVector();
	}

#ifndef DPlatformFamily_Windows
	// Use native file calls so a backslash in the name stays a literal character.
	bool fg_WriteNativeFile(CStr const &_Path, CStr const &_Contents)
	{
		int File = open(_Path.f_GetStr(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (File < 0)
			return false;

		auto CloseFile = g_OnScopeExit / [&]
			{
				close(File);
			}
		;

		return write(File, _Contents.f_GetStr(), _Contents.f_GetLen()) == ssize_t(_Contents.f_GetLen());
	}
#endif

	CByteVector fg_ReadEmbedded(CStr const &_Name)
	{
		CExeFS ExeFS;
		if (!fg_OpenExeFS(ExeFS))
			DMibError("Could not open ExeFS");

		CFileSystemInterface_VirtualFS Embedded(ExeFS.m_FileSystem);

		return Embedded.f_ReadFile(_Name);
	}

	// The files in MalterlibBootstrapSignatureCAs, MalterlibBootstrapPostQuantumCAs or MalterlibBootstrapTimestampCAs
	TCVector<CByteVector> fg_ReadBootstrapRoots(CStr const &_Type)
	{
		CExeFS ExeFS;
		if (!fg_OpenExeFS(ExeFS))
			DMibError("Could not open ExeFS");

		CFileSystemInterface_VirtualFS Embedded(ExeFS.m_FileSystem);
		TCVector<CByteVector> Roots;
		CStr Directory = CStr("BootstrapRoots") / _Type;
		if (Embedded.f_FileExists(Directory, EFileAttrib_Directory))
		{
			for (auto const &File : Embedded.f_FindFiles(Directory / "*", EFileAttrib_File))
			{
				auto Data = Embedded.f_ReadFile(File);
				CStr Root = CStr((ch8 const *)Data.f_GetArray(), Data.f_GetLen()).f_Replace("\r\n", "\n").f_TrimRight("\n") + "\n";
				Roots.f_InsertLast(CByteVector((uint8 const *)Root.f_GetStr(), Root.f_GetLen()));
			}
		}

		return Roots;
	}

	TCVector<CByteVector> fg_GetTimestampRoots()
	{
		return fg_ReadBootstrapRoots("Timestamp");
	}

	CChain fg_CreateChain(NCryptography::CPublicKeySetting const &_RootKey, NCryptography::CPublicKeySetting const &_SigningKey)
	{
		using namespace NCryptography;

		CChain Chain;
		CSecureByteVector RootKey;
		CCertificateOptions RootOptions;
		RootOptions.m_CommonName = "Test Bootstrap Root";
		RootOptions.m_KeySetting = _RootKey;
		RootOptions.f_MakeCA();
		CCertificate::fs_GenerateSelfSignedCertAndKey(RootOptions, Chain.m_Root, RootKey, {});

		CCertificateOptions Options;
		Options.m_CommonName = "Test Bootstrap Signing";
		Options.m_KeySetting = _SigningKey;
		Options.f_AddExtension_BasicConstraints(false);
		Options.f_AddExtension_KeyUsage(EKeyUsage_DigitalSignature);
		Options.f_AddExtension_ExtendedKeyUsage(EExtendedKeyUsage_CodeSigning);
		CByteVector Request;
		CCertificate::fs_GenerateClientCertificateRequest(Options, Request, Chain.m_PrivateKey);

		CCertificateSignOptions SignOptions;
		SignOptions.m_Serial = 2;
		CCertificate::fs_SignClientCertificate(Chain.m_Root, RootKey, Request, Chain.m_Certificate, SignOptions);

		return Chain;
	}

	CRepositoryFixture::CRepositoryFixture()
		: m_Root(CFile::fs_GetProgramDirectory() / "MToolTests" / fg_TestGetCurrentPath().f_RemovePrefix("Malterlib/Tool/"))
		, m_Path(m_Root / "repo")
		, m_Environment(fg_GetSys()->f_Environment())
	{
		DMibRequire(fg_TestGetCurrentPath().f_StartsWith("Malterlib/Tool/"));
		if (CFile::fs_FileExists(m_Root))
			CFile::fs_DeleteDirectoryRecursive(m_Root);
		fg_TestAddCleanupPath(m_Root);

		CFile::fs_CreateDirectory(m_Path);
		for (auto pName : {"GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_PREFIX", "GIT_ATTR_SOURCE"})
			m_Environment.f_Remove(pName);

		m_Environment["MToolIsMalterlib"] = "false";
		m_Environment["MalterlibUserDirectory"] = m_Root / "malterlib-user";
		m_Environment["MToolRootDirectory"] = m_Root / "mtool";
		CFile::fs_CreateDirectory(m_Root / "tmp");
		for (auto pName : {"TMPDIR", "TMP", "TEMP", "TEMPDIR"})
			m_Environment[pName] = m_Root / "tmp";

		m_Environment["GIT_CONFIG_GLOBAL"] = m_Root / "gitconfig";
		CFile::fs_WriteStringToFile
			(
				m_Root / "gitconfig"
				, "[user]\n\tname = MTool Test\n\temail = mtool-test@example.invalid\n"
				"[commit]\n\tgpgsign = false\n[core]\n\tautocrlf = false\n\thooksPath = no-hooks\n"
				, false
			)
		;

		m_ToolDirectory = CFile::fs_GetProgramDirectory() / "TestApps/MTool";
	}

	CRepositoryFixture::~CRepositoryFixture()
	{
#ifdef DPlatformFamily_Windows
		if (!m_PerforceRegistryKey)
			return;

		// Registry cleanup is best effort. This key belongs only to the fixture.
		try
		{
			NMib::NPlatform::CWin32_Registry UserRegistry(NMib::NPlatform::CWin32_Registry::ERegRoot_CurrentUser);
			if (UserRegistry.f_KeyExists(m_PerforceRegistryKey))
				UserRegistry.f_DeleteKey(m_PerforceRegistryKey);
		}
		catch (NException::CException const &)
		{
		}
#endif
	}

	TCFuture<void> CRepositoryFixture::f_Init()
	{
		auto Capture = co_await (g_CaptureExceptions % "Initializing test repository");
		if (!CFile::fs_FileExists(m_ToolDirectory / ("MTool" + CFile::mc_ExecutableExtension)))
			co_return DMibErrorInstance("MTool test executable is missing from '{}'; build and deploy Com_Test_Malterlib_Tool"_f << m_ToolDirectory);

		co_await f_Git({"init", "-q", "-b", "main"});
		f_Write(".editorconfig", "root = true\n\n[*]\nmax_line_length = 190\ntab_width = 4\n");

#ifdef DPlatformFamily_Windows
		// The sh of Git for Windows, a few directories above its exec path, such as <Git>/mingw64/libexec/git-core
		CStr Directory = (co_await f_Git({"--exec-path"})).f_Trim();
		for (umint iLevel = 0; iLevel < 5 && m_Shell.f_IsEmpty(); ++iLevel)
		{
			for (auto *pCandidate : {"usr/bin/sh.exe", "bin/sh.exe"})
			{
				if (CFile::fs_FileExists(Directory / pCandidate))
				{
					m_Shell = Directory / pCandidate;
					break;
				}
			}
			Directory = CFile::fs_GetPath(Directory);
		}
		if (m_Shell.f_IsEmpty())
			co_return DMibErrorInstance("Found no sh of Git for Windows above '{}'"_f << (co_await f_Git({"--exec-path"})).f_Trim());

		// The scripts use the POSIX tools next to the shell, which a Windows PATH doesn't have, where find and sort are others
		auto &Path = m_Environment["PATH"];
		Path = CFile::fs_GetPath(m_Shell).f_Replace("/", "\\") + ";" + Path;

		m_Environment["MalterlibTestShell"] = m_Shell;
#else
		m_Shell = "/bin/sh";
#endif

		co_return {};
	}

	// Makes a shell script that stands in for a tool runnable as one, and returns the path to run. Windows only starts
	// executables, so there a copy of the shell shim next to the script runs it.
	CStr CRepositoryFixture::f_ShellScriptTool(CStr const &_Script) const
	{
#ifdef DPlatformFamily_Windows
		CStr Shim = _Script + CFile::mc_ExecutableExtension;
		if (!CFile::fs_FileExists(Shim))
			CFile::fs_CopyFile(CFile::fs_GetProgramDirectory() / "TestApps/TestShellShim/TestShellShim.exe", Shim);
		return Shim;
#else
		CFile::fs_SetAttributes(_Script, CFile::fs_GetAttributes(_Script) | EFileAttrib_Executable);
		return _Script;
#endif
	}

	void CRepositoryFixture::f_Write(CStr const &_Name, CStr const &_Contents) const
	{
		CStr Path = m_Path / _Name;
		CFile::fs_CreateDirectoryForFile(Path);
		CFile::fs_WriteStringToFile(Path, _Contents, false);
	}

	// Use the platform's local Perforce line endings. On Windows an LF-only file would make p4 diff report every line
	// changed.
	void CRepositoryFixture::f_WriteWorkspaceText(CStr const &_Name, CStr const &_Contents) const
	{
		f_Write(_Name, NPerforce::CPerforceTestServer::fs_WorkspaceText(_Contents));
	}

	void CRepositoryFixture::f_WriteBinary(CStr const &_Name) const
	{
		CByteVector Data;
		Data.f_SetLen(501);
		for (auto &Byte : Data)
			Byte = 'X';

		Data[0] = 0;
		CFile::fs_WriteFile(m_Path / _Name, Data);
	}

	TCFuture<void> CRepositoryFixture::f_Stage()
	{
		co_await f_Git({"add", "--all"});

		co_return {};
	}

	TCFuture<void> CRepositoryFixture::f_Commit()
	{
		co_await f_Stage();
		co_await f_Git({"-c", "core.hooksPath=" + (m_Root / "no-hooks"), "commit", "-qm", "fixture"});

		co_return {};
	}

	TCFuture<CProcessLaunchActor::CSimpleLaunchResult> CRepositoryFixture::f_Run(CStr _Executable, TCVector<CStr> _Params, CStr _Directory, bool _bMib)
	{
		auto Capture = co_await (g_CaptureExceptions % ("Launching test command '{}'"_f << _Executable));
		CProcessLaunchActor::CSimpleLaunch Params{_Executable, _Params, _Directory, CProcessLaunchActor::ESimpleLaunchFlag_None};
		Params.m_Params.m_Environment = m_Environment;
		Params.m_Params.m_bMergeEnvironment = false;
		if (_bMib)
			Params.m_Params.m_Environment["MToolIsMalterlib"] = "true";

		TCActor<CProcessLaunchActor> Process = fg_Construct();
		auto Destroy = co_await fg_AsyncDestroy(Process);

		co_return co_await Process(&CProcessLaunchActor::f_LaunchSimple, fg_Move(Params));
	}

	TCFuture<CStr> CRepositoryFixture::f_Git(TCVector<CStr> _Params)
	{
		auto Capture = co_await (g_CaptureExceptions % "Running Git in test repository");
		auto Result = co_await f_Run("git", fg_Move(_Params), m_Path);
		if (Result.m_ExitCode)
			co_return DMibErrorInstance("Git failed: {}"_f << Result.f_GetCombinedOut());

		co_return Result.f_GetStdOut();
	}

	TCFuture<CProcessLaunchActor::CSimpleLaunchResult> CRepositoryFixture::f_Tool(TCVector<CStr> _Params, bool _bMib)
	{
		co_return co_await f_Run(m_ToolDirectory / ("MTool" + CFile::mc_ExecutableExtension), fg_Move(_Params), m_Root, _bMib);
	}

	TCFuture<CProcessLaunchActor::CSimpleLaunchResult> CRepositoryFixture::f_ToolWithStdIn(TCVector<CStr> _Params, CStr _Input)
	{
		return f_RunWithStdIn(m_ToolDirectory / ("MTool" + CFile::mc_ExecutableExtension), fg_Move(_Params), m_Root, fg_Move(_Input));
	}

	// Close stdin after sending the input so the child sees EOF.
	TCFuture<CProcessLaunchActor::CSimpleLaunchResult> CRepositoryFixture::f_RunWithStdIn(CStr _Executable, TCVector<CStr> _Params, CStr _Directory, CStr _Input)
	{
		auto Capture = co_await (g_CaptureExceptions % ("Launching '{}' with stdin"_f << _Executable));

		struct CState
		{
			CProcessLaunchActor::CSimpleLaunchResult m_Result;
			TCPromise<void> m_Launched;
			TCPromise<void> m_Exited;
		};

		NStorage::TCSharedPointer<CState> pState = fg_Construct();
		CProcessLaunchActor::CSimpleLaunch Launch{_Executable, fg_Move(_Params), _Directory, CProcessLaunchActor::ESimpleLaunchFlag_None};
		Launch.m_Params.m_Environment = m_Environment;
		Launch.m_Params.m_bMergeEnvironment = false;
		Launch.m_bWholeLineOutput = false;
		Launch.m_Params.m_fOnOutput = [pState](EProcessLaunchOutputType _Type, CStr const &_Output)
			{
				auto &Output = pState->m_Result.m_Output.f_Insert();
				Output.m_Type = _Type;
				Output.m_Output = _Output;
			}
		;
		Launch.m_Params.m_fOnStateChange = [pState](CProcessLaunchStateChangeVariant const &_State, fp64 _TimeSinceStart)
			{
				switch (_State.f_GetTypeID())
				{
				case EProcessLaunchState_Launched: pState->m_Launched.f_SetResult(); break;
				case EProcessLaunchState_LaunchFailed: pState->m_Launched.f_SetException(DMibErrorInstance(_State.f_Get<EProcessLaunchState_LaunchFailed>())); break;
				case EProcessLaunchState_Exited:
					pState->m_Result.m_ExitCode = _State.f_Get<EProcessLaunchState_Exited>();
					pState->m_Exited.f_SetResult();

					break;
				}
			}
		;

		TCActor<CProcessLaunchActor> Process = fg_Construct();
		auto Destroy = co_await fg_AsyncDestroy(Process);
		auto Launched = pState->m_Launched.f_Future();
		auto Exited = pState->m_Exited.f_Future();
		auto Subscription = co_await Process(&CProcessLaunchActor::f_Launch, fg_Move(Launch), fg_CurrentActor());
		co_await fg_Move(Launched);
		co_await Process(&CProcessLaunchActor::f_SendStdIn, _Input);
		co_await Process(&CProcessLaunchActor::f_CloseStdIn);
		co_await fg_Move(Exited);

		co_return pState->m_Result;
	}

	// _TextSeen is resolved when the output of the tool contains _Text, and fails when the tool exits without it.
	TCFuture<CProcessLaunchActor::CSimpleLaunchResult> CRepositoryFixture::f_ToolWatchingOutput(TCVector<CStr> _Params, bool _bMib, CStr _Text, TCPromise<void> _TextSeen)
	{
		auto Capture = co_await (g_CaptureExceptions % "Launching MTool watching its output");

		struct CState
		{
			CProcessLaunchActor::CSimpleLaunchResult m_Result;
			CStr m_Output;
			CStr m_Text;
			TCPromise<void> m_TextSeen;
			TCPromise<void> m_Exited;
			bool m_bTextSeen = false;
		};

		NStorage::TCSharedPointer<CState> pState = fg_Construct();
		pState->m_Text = _Text;
		pState->m_TextSeen = _TextSeen;

		CProcessLaunchActor::CSimpleLaunch Launch
			{
				m_ToolDirectory / ("MTool" + CFile::mc_ExecutableExtension)
				, fg_Move(_Params)
				, m_Root
				, CProcessLaunchActor::ESimpleLaunchFlag_None
			}
		;
		Launch.m_Params.m_Environment = m_Environment;
		Launch.m_Params.m_bMergeEnvironment = false;
		if (_bMib)
			Launch.m_Params.m_Environment["MToolIsMalterlib"] = "true";
		Launch.m_bWholeLineOutput = false;
		Launch.m_Params.m_fOnOutput = [pState](EProcessLaunchOutputType _Type, CStr const &_Output)
			{
				auto &Output = pState->m_Result.m_Output.f_Insert();
				Output.m_Type = _Type;
				Output.m_Output = _Output;

				pState->m_Output += _Output;
				if (!pState->m_bTextSeen && pState->m_Output.f_Find(pState->m_Text) >= 0)
				{
					pState->m_bTextSeen = true;
					pState->m_TextSeen.f_SetResult();
				}
			}
		;
		Launch.m_Params.m_fOnStateChange = [pState](CProcessLaunchStateChangeVariant const &_State, fp64 _TimeSinceStart)
			{
				switch (_State.f_GetTypeID())
				{
				case EProcessLaunchState_Launched: break;
				case EProcessLaunchState_LaunchFailed: pState->m_Exited.f_SetException(DMibErrorInstance(_State.f_Get<EProcessLaunchState_LaunchFailed>())); break;
				case EProcessLaunchState_Exited:
					pState->m_Result.m_ExitCode = _State.f_Get<EProcessLaunchState_Exited>();
					pState->m_Exited.f_SetResult();

					break;
				}
			}
		;

		TCActor<CProcessLaunchActor> Process = fg_Construct();
		auto Destroy = co_await fg_AsyncDestroy(Process);
		auto Exited = pState->m_Exited.f_Future();
		auto Subscription = co_await Process(&CProcessLaunchActor::f_Launch, fg_Move(Launch), fg_CurrentActor());
		auto ExitResult = co_await fg_Move(Exited).f_Wrap();

		if (!pState->m_bTextSeen)
		{
			pState->m_bTextSeen = true;
			pState->m_TextSeen.f_SetException(DMibErrorInstance("MTool exited without writing '{}': {}"_f << _Text << pState->m_Output));
		}

		if (!ExitResult)
			co_return ExitResult.f_GetException();

		co_return pState->m_Result;
	}

	CCheckoutFixture::CCheckoutFixture(CRepositoryFixture &_Repo)
		: m_Repo(_Repo)
		, m_Remotes(_Repo.m_Root / "remotes")
	{
		// CI sets it, and it resets repositories instead of keeping their branches and changes
		m_Repo.m_Environment.f_Remove("MalterlibRepositoryHardReset");
	}

	CStr CCheckoutFixture::f_Remote(CStr const &_Name) const
	{
		return m_Remotes / (_Name + ".git");
	}

	CStr CCheckoutFixture::f_Repository(CStr const &_Name) const
	{
		return m_Repo.m_Path / "Repos" / _Name;
	}

	CStr CCheckoutFixture::f_Configuration(TCVector<CStr> const &_Repositories, CStr const &_Extra, TCMap<CStr, CStr> const &_RepositoryProperties) const
	{
		CStr Configuration = "%Repository \"Root\"\n{\n\tRepository\n\t{\n\t\tType \"Root\"\n\t\tDefaultBranch \"main\"\n";
		Configuration += "\t\tURL " + CEJsonSorted(f_Remote("Root")).f_ToString() + "\n";
		Configuration += "\t\tLocation \".\"->MakeAbsolute()\n\t}\n}\n";
		for (auto &Name : _Repositories)
		{
			Configuration += "%Repository \"" + Name + "\"\n{\n\tRepository\n\t{\n\t\tDefaultBranch \"main\"\n";
			Configuration += "\t\tURL " + CEJsonSorted(f_Remote(Name)).f_ToString() + "\n";
			Configuration += "\t\tLocation \"Repos/" + Name + "\"->MakeAbsolute()\n";
			Configuration += "\t\tConfigFile \"Repos.MRepo\"->MakeAbsolute()\n";
			Configuration += "\t\tStateFile \"Repos.MRepoState\"->MakeAbsolute()\n";
			if (auto *pProperties = _RepositoryProperties.f_FindEqual(Name))
				Configuration += *pProperties;
			Configuration += "\t}\n}\n";
		}

		return Configuration + _Extra;
	}

	// Each sub-repository starts with one commit on main, and the root with the build system, both pushed. _RepositoryProperties
	// adds lines to the Repository block of each sub-repository named, and _ExtraConfiguration to the build system file.
	TCFuture<void> CCheckoutFixture::f_Init(TCVector<CStr> _Repositories, CStr _ExtraConfiguration, TCMap<CStr, CStr> _RepositoryProperties)
	{
		auto Capture = co_await (g_CaptureExceptions % "Initializing test checkout");

		CFile::fs_CreateDirectory(f_Remote("Root"));
		co_await m_Repo.f_Run("git", {"init", "-q", "--bare", "-b", "main"}, f_Remote("Root"));

		for (auto &Name : _Repositories)
			co_await f_CreateRemote(Name);

		m_Repo.f_Write("Test.MBuildSystem", f_Configuration(_Repositories, _ExtraConfiguration, _RepositoryProperties));
		m_Repo.f_Write(".gitignore", "/BuildSystem/\n/Repos/\n/Repos.MRepoState\n");
		co_await m_Repo.f_Commit();
		co_await m_Repo.f_Git({"remote", "add", "origin", f_Remote("Root")});
		co_await m_Repo.f_Git({"push", "-q", "-u", "origin", "main"});

		co_return {};
	}

	// A bare repository with one commit on main, pushed from a work clone in work/<Name>. Returns the commit.
	TCFuture<CStr> CCheckoutFixture::f_CreateRemote(CStr _Name)
	{
		CStr Remote = f_Remote(_Name);
		CStr Work = m_Repo.m_Root / "work" / _Name;
		CFile::fs_CreateDirectory(Remote);
		CFile::fs_CreateDirectory(Work);
		co_await m_Repo.f_Run("git", {"init", "-q", "--bare", "-b", "main"}, Remote);
		co_await m_Repo.f_Run("git", {"init", "-q", "-b", "main"}, Work);
		CStr Commit = co_await f_CommitIn(Work, "Initial");
		co_await f_GitIn(Work, {"push", "-q", Remote, "main"});

		co_return Commit;
	}

	TCFuture<CProcessLaunchActor::CSimpleLaunchResult> CCheckoutFixture::f_Mib(TCVector<CStr> _Params)
	{
		CStr Command = _Params[0];
		_Params.f_Remove(0);

		TCVector<CStr> Params =
			{
				Command
				, "--no-color"
				, "--build-system"
				, m_Repo.m_Path / "Test.MBuildSystem"
				, "--output-directory"
				, m_Repo.m_Path / "BuildSystem/Default"
				, "--no-use-cached-environment"
			}
		;
		// Explicit both ways, as CI turns user settings off by default through Malterlib_UseUserSettings
		Params.f_Insert(m_bUseUserSettings ? "--use-user-settings" : "--no-use-user-settings");
		Params.f_Insert(fg_Move(_Params));

		// The home directory on macOS doesn't come from HOME, so a run that reads user settings would read and write the real
		// global file
		if (m_bUseUserSettings)
			m_Repo.m_Environment["MalterlibDisableGlobalUserSettings"] = "true";

		return m_Repo.f_Run(m_Repo.m_ToolDirectory / ("MTool" + CFile::mc_ExecutableExtension), fg_Move(Params), m_Repo.m_Path, true);
	}

	// The combined output of an MTool command that has to succeed
	TCFuture<CStr> CCheckoutFixture::f_MibSucceeds(TCVector<CStr> _Params)
	{
		CStr Command = CStr::fs_Join(_Params, " ");
		auto Result = co_await f_Mib(fg_Move(_Params));
		if (Result.m_ExitCode)
			co_return DMibErrorInstance("'{}' failed: {}"_f << Command << Result.f_GetCombinedOut());

		co_return Result.f_GetCombinedOut();
	}

	TCFuture<CStr> CCheckoutFixture::f_GitIn(CStr _Directory, TCVector<CStr> _Params)
	{
		auto Result = co_await m_Repo.f_Run("git", fg_Move(_Params), _Directory);
		if (Result.m_ExitCode)
			co_return DMibErrorInstance("Git failed in '{}': {}"_f << _Directory << Result.f_GetCombinedOut());

		co_return Result.f_GetStdOut().f_Trim();
	}

	// Commits a new file named after the commit, and returns the commit
	TCFuture<CStr> CCheckoutFixture::f_CommitIn(CStr _Directory, CStr _Name)
	{
		CFile::fs_WriteStringToFile(_Directory / (_Name + ".txt"), _Name + "\n", false);
		co_await f_GitIn(_Directory, {"add", "-A"});
		co_await f_GitIn(_Directory, {"-c", "core.hooksPath=" + (m_Repo.m_Root / "no-hooks"), "commit", "-qm", _Name});

		co_return co_await f_GitIn(_Directory, {"rev-parse", "HEAD"});
	}

	void CRepositoryFixture::f_MakePerforceRoot(CStr const &_Config)
	{
		if (CFile::fs_FileExists(m_Path / ".git"))
			CFile::fs_DeleteDirectoryRecursive(m_Path / ".git");

		f_SetPerforceEnvironment();
		f_Write(".p4config", _Config);
	}

	// Apply the same write protection as Perforce does for an unopened file.
	void CRepositoryFixture::f_MakeReadOnly(CStr const &_Name) const
	{
		CStr Path = m_Path / _Name;
#ifdef DPlatformFamily_Windows
		CFile::fs_SetAttributes(Path, CFile::fs_GetAttributes(Path) | EFileAttrib_ReadOnly);
#else
		CFile::fs_SetAttributes(Path, EFileAttrib_UnixAttributesValid | EFileAttrib_UserRead | EFileAttrib_GroupRead | EFileAttrib_EveryoneRead);
#endif
	}

	// Isolate the child tools from the user's Perforce environment, enviro file and Windows registry settings.
	// P4CONFIG=.p4config makes p4 read the same config files as MTool.
	void CRepositoryFixture::f_SetPerforceEnvironment()
	{
		for (auto pName : {"P4PORT", "P4USER", "P4CLIENT", "P4PASSWD", "P4HOST", "P4CHARSET"})
			m_Environment.f_Remove(pName);

		m_Environment["P4CONFIG"] = ".p4config";
		m_Environment["P4IGNORE"] = ".p4ignore";
		m_Environment["P4ENVIRO"] = m_Root / "p4enviro";
		m_Environment["P4TICKETS"] = m_Root / "p4tickets";
#ifdef DPlatformFamily_Windows
		if (!m_PerforceRegistryKey)
		{
			m_PerforceRegistryKey
				= "Software\\MalterlibTestPerforce-{}"_f
				<< NCryptography::CUniversallyUniqueIdentifier(NCryptography::EUniversallyUniqueIdentifierGenerate_Random)
				.f_GetAsString(NCryptography::EUniversallyUniqueIdentifierFormat_AlphaNum)
			;
		}
		m_Environment["P4TEST_REGISTRY_PATH_T4_TEST"] = m_PerforceRegistryKey;
#endif
	}

#ifdef DPlatformFamily_Windows
	// Set a string in the fixture's registry key. An empty value removes it, as in p4 set.
	void CRepositoryFixture::f_SetPerforceRegistryValue(CStr const &_Name, CStr const &_Value) const
	{
		DMibTestPath("{}={}"_f << _Name << _Value);
		DMibAssertFalse(m_PerforceRegistryKey.f_IsEmpty());

		NMib::NPlatform::CWin32_Registry UserRegistry(NMib::NPlatform::CWin32_Registry::ERegRoot_CurrentUser);
		if (!_Value.f_IsEmpty())
			UserRegistry.f_Write(m_PerforceRegistryKey, _Name, _Value);
		else if (UserRegistry.f_ValueExists(m_PerforceRegistryKey, _Name))
			UserRegistry.f_DeleteValue(m_PerforceRegistryKey, _Name);
	}
#endif

	bool CRepositoryFixture::f_HasTemporaryAttributes() const
	{
		// The fixture points MToolRootDirectory at m_Root / "mtool".
		return !CFile::fs_FindFiles(m_Root / "mtool" / "Validate" / "*", EFileAttrib_Directory).f_IsEmpty();
	}

	TCFuture<CStr> CRepositoryFixture::f_Validate(CStr _Case, uint32 _Expected, bool _bStaged, CStr _Base)
	{
		auto Capture = co_await (g_CaptureExceptions % "Validating test repository");
		DMibTestPath(_Case);

		TCVector<CStr> Params = {"Validate", "--no-color", "-C", m_Path};
		if (_Base)
			Params.f_Insert({"--base", _Base});
		else if (_bStaged)
			Params.f_Insert("--staged");

		auto Result = co_await f_Tool(fg_Move(Params));
		auto Output = Result.f_GetCombinedOut();
		DMibExpect(Result.m_ExitCode, ==, _Expected);
		if (Result.m_ExitCode != _Expected)
			co_return DMibErrorInstance(Output);

		DMibExpect(Output.f_Find("Time: "), >=, 0);
		if (Output.f_Find("Time: ") < 0)
			co_return DMibErrorInstance("Validation exited without a summary: {}"_f << Output);

		DMibExpect(Output.f_Find(" s."), >=, 0);

		bool bAbsolutePaths = true;
		for (auto const &Line : Output.f_SplitLine())
		{
			auto iMessage = Line.f_Find(": line length ");
			if (iMessage < 0)
				continue;

			auto pStart = Line.f_GetStr();
			auto pParse = pStart + iMessage;
			while (pParse != pStart && *(pParse - 1) != ':')
				--pParse;

			if (pParse == pStart)
			{
				bAbsolutePaths = false;
				continue;
			}

			CStr File(pStart, pParse - pStart - 1);
			auto Relative = CFile::fs_MakePathRelative(File, m_Path);
			bAbsolutePaths &= CFile::fs_IsPathAbsolute(File) && !CFile::fs_IsPathAbsolute(Relative) && !Relative.f_StartsWith("..");
		}

		DMibExpect(bAbsolutePaths, ==, true);
		DMibExpect(f_HasTemporaryAttributes(), ==, false);

		co_return Output;
	}
}
