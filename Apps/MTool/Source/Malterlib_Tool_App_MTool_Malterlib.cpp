// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_App_MTool_Main.h"
#include "Malterlib_Tool_App_MTool_Malterlib.h"

CStr CTool_Malterlib::fs_GetLogicalCurrentDirectory()
{
	CStr CurrentDirectory = CFile::fs_GetCurrentDirectory();

	// The platform reports the physical directory, with every symbolic link traversed to reach it already
	// resolved. Shells keep the path that was actually used in PWD, so prefer that when it still names the
	// same directory - otherwise a symlinked source root ends up rewritten to its target in everything we generate.
	CStr LogicalDirectory = fg_GetSys()->f_GetEnvironmentVariable("PWD");

	if (LogicalDirectory.f_IsEmpty() || LogicalDirectory == CurrentDirectory)
		return CurrentDirectory;

	// Only symbolic links may differ between the two, so anything not already canonical is not trusted.
	if (!CFile::fs_IsPathAbsolute(LogicalDirectory) || CFile::fs_GetExpandedPath(LogicalDirectory) != LogicalDirectory)
		return CurrentDirectory;

	if (!CFile::fs_FileExists(LogicalDirectory, EFileAttrib_Directory))
		return CurrentDirectory;

	// PWD is inherited and can be stale, so make sure it still names the directory we are actually in.
	if (CFile::fs_GetUniqueIdentifier(LogicalDirectory) != CFile::fs_GetUniqueIdentifier(CurrentDirectory))
		return CurrentDirectory;

	return LogicalDirectory;
}

CStr CTool_Malterlib::fs_GetFileNameOrEmpty(NEncoding::CEJsonSorted const &_Param, CStr const &_CurrentDirectory)
{
	CStr FileName = _Param.f_String();
	if (!FileName)
		return FileName;
	return CFile::fs_GetExpandedPath(FileName, _CurrentDirectory);
}

CStr CTool_Malterlib::fs_DefaultVisualStudioVersion(CStr const &_RootPath)
{
#ifdef DPlatformFamily_Windows
	CStr RepoConfigFile = _RootPath / "Repo.conf";

	CStr Errors;
	auto Versions = CBuildSystem::fs_GetVisualStudioVersions(Errors);

	CStr Version;
	if (Versions.f_FindEqual(18u))
		Version = "2026";
	else
		Version = "2022";

	if (CFile::fs_FileExists(RepoConfigFile))
	{
		for (auto Line : CFile::fs_ReadStringFromFile(RepoConfigFile).f_SplitLine<true>())
		{
			CStr Key = fg_GetStrSep(Line, " ");
			if (Key == "VisualStudioVersion")
				Version = Line;
		}
	}

	return Version;
#else
	return "2022";
#endif
}

CGenerateOptions CTool_Malterlib::fs_ParseSharedOptions(NEncoding::CEJsonSorted const &_Params)
{
	CStr CurrentDirectory = _Params["CurrentDirectory"].f_String();

	CGenerateOptions GenerateOptions;
	auto &GenerateSettings = GenerateOptions.m_Settings;
	GenerateSettings.m_SourceFile = fs_GetFileNameOrEmpty(_Params["BuildSystem"], CurrentDirectory);
	GenerateSettings.m_BaseDirectory = fs_GetFileNameOrEmpty(_Params["BaseDirectory"], CurrentDirectory);
	GenerateSettings.m_OutputDir = fs_GetFileNameOrEmpty(_Params["OutputDirectory"], CurrentDirectory);
	GenerateSettings.m_Generator = _Params["Generator"].f_String();
	if (GenerateSettings.m_Generator.f_IsEmpty())
		GenerateSettings.m_Generator = gc_Str<"Ninja">;

	// If using Ninja generator and MalterlibVisualStudioVersion is not set, determine it from installed VS versions
	if (GenerateSettings.m_Generator.f_StartsWith("Ninja") && !GenerateSettings.m_Environment.f_FindEqual("MalterlibVisualStudioVersion"))
		GenerateSettings.m_Environment["MalterlibVisualStudioVersion"] = fs_DefaultVisualStudioVersion(GenerateSettings.f_BaseDirectory());

	if (GenerateSettings.m_SourceFile.f_IsEmpty())
		DMibError("You must specify a valid build sytem file with --build-system");

	if (_Params["AbsoluteFilePaths"].f_Boolean())
		GenerateSettings.m_GenerationFlags |= EGenerationFlag_AbsoluteFilePaths;
	if (_Params["SingleThreaded"].f_Boolean())
		GenerateSettings.m_GenerationFlags |= EGenerationFlag_SingleThreaded;
	if (_Params["UseCachedEnvironment"].f_Boolean())
		GenerateSettings.m_GenerationFlags |= EGenerationFlag_UseCachedEnvironment;
	if (!_Params["UseUserSettings"].f_Boolean())
		GenerateSettings.m_GenerationFlags |= EGenerationFlag_DisableUserSettings;

	GenerateOptions.m_GitFetchTimeout = _Params["GitFetchTimeout"].f_Integer();

	GenerateOptions.m_bSkipUpdate = _Params["SkipUpdate"].f_Boolean();
	GenerateOptions.m_bForceUpdateRemotes = _Params["ForceUpdateRemotes"].f_Boolean();
	GenerateOptions.m_bForceUpdateHooks = _Params["ForceUpdateHooks"].f_Boolean();
	GenerateOptions.f_ParseReconcileActions(_Params);
	GenerateOptions.m_bIgnoreLeave = _Params["IgnoreLeave"].f_Boolean();

	auto &DetailedPositions = _Params["DetailedPositions"];
	if (DetailedPositions.f_IsString() && DetailedPositions.f_String() == "OnDemand")
		GenerateOptions.m_DetailedPositions = EDetailedPositions_OnDemand;
	else if (DetailedPositions.f_IsBoolean())
	{
		if (DetailedPositions.f_Boolean())
			GenerateOptions.m_DetailedPositions = EDetailedPositions_Enable;
		else
			GenerateOptions.m_DetailedPositions = EDetailedPositions_Disable;
	}

	GenerateOptions.m_bDetailedValues = _Params["DetailedValues"].f_Boolean();

	GenerateOptions.m_LockSettings.m_Timeout = _Params["LockTimeout"].f_AsFloat();
	if (_Params["WaitForLock"].f_Boolean() || GenerateOptions.m_LockSettings.m_Timeout >= 0.0)
		GenerateOptions.m_LockSettings.m_Wait = EBuildSystemLockWait::mc_Wait;

	if (auto *pBaseBranch = _Params.f_GetMember("BaseBranch"))
	{
		if (pBaseBranch->f_String().f_IsEmpty())
			DMibError("--base-branch requires a nonempty branch name");

		GenerateOptions.m_BaseBranch = pBaseBranch->f_String();
	}

	GenerateOptions.m_bStash = _Params["Stash"].f_Boolean();
	GenerateOptions.m_bShowProgress = _Params["ShowRepoProgress"].f_Boolean();

	return GenerateOptions;
}

CEJsonOrdered::CKeyValue CTool_Malterlib::fs_CachedEnvironmentOption(bool _bDefault)
{
	return "UseCachedEnvironment?"_o=
		{
			"Names"_o= _o["--use-cached-environment"]
			, "Default"_o= fg_GetSys()->f_GetEnvironmentVariable("Malterlib_UseCachedEnvironment", _bDefault ? "true" : "false") == "true"
			, "Description"_o= "Use the cached environment instead of current environment."
		}
	;
}

CEJsonOrdered::CKeyValue CTool_Malterlib::fs_RepoNameFilterOption()
{
	return "RepoName?"_o=
		{
			"Names"_o= _o["--repo-name", "-n"]
			, "Type"_o= _o[""]
			, "Default"_o= _o["*"]
			, "Description"_o= "Only run command on repositories whose name matches one of these wildcards, as -n 'SharedPackages/*,.'; '*' by default.\n"
			"The name is the repository's path relative to the root, and '.' for the root itself.\n"
			"Takes a wildcard, or several separated by commas, where a backslash escapes the next character, as '\\,' for a comma of a wildcard.\n"
			"A JSON array of wildcards works too, with the wildcards as JSON strings, where a comma needs no escape.\n"
			"When the option is repeated, the last one is used. An empty filter, such as '' or '[]', matches no repository.\n"
		}
	;
}

// Runs the command on the build system, which runs to completion
auto CTool_Malterlib::f_RunBuildSystem
	(
		NFunction::TCFunctionMovable<TCFuture<CBuildSystem::ERetry> (CBuildSystem *_pBuildSystem)> _fCommand
		, NStorage::TCSharedPointer<CCommandLineControl> _pCommandLine
		, CGenerateOptions _GenerateOptions
		, bool _bOutputToStdErr
	)
	-> TCFuture<uint32>
{
	CFile::CSetAttributeEmulationScope DisableAttributeEmulationScope(false);

	// _bOutputToStdErr leaves stdout to what the command writes there itself, such as JSON
	auto RetryResult = co_await CBuildSystem::fs_RunBuildSystem
		(
			fg_Move(_fCommand)
			, _pCommandLine
			, [_pCommandLine, _bOutputToStdErr](NStr::CStr const &_Output, bool _bError)
			{
				if (_bError || _bOutputToStdErr)
					*_pCommandLine %= _Output;
				else
					*_pCommandLine += _Output;
			}
			, _GenerateOptions
		)
		.f_Wrap()
	;

	if (!RetryResult)
	{
		auto AnsiEncoding = _pCommandLine->f_AnsiEncoding();

		*_pCommandLine %=
			"\n"
			"{}Errors:{}\n"
			"{}\n"_f
			<< AnsiEncoding.f_StatusError()
			<< AnsiEncoding.f_Default()
			<< RetryResult.f_GetExceptionStr()
		;

		co_return 1;
	}

	CBuildSystem::ERetry Retry = *RetryResult;

	if (Retry == CBuildSystem::ERetry_Relaunch)
		co_return 3;
	else if (Retry == CBuildSystem::ERetry_Relaunch_NoReconcileOptions)
		co_return 4;

	co_return 0;
}

void CTool_Malterlib::f_Register
	(
		TCActor<CDistributedToolAppActor> const &_ToolActor
		, CDistributedAppCommandLineSpecification::CSection &o_ToolsSection
		, CDistributedAppCommandLineSpecification &o_CommandLine
		, NStr::CStr const &_ClassName
	)
{
	if (!fg_IsMalterlib())
		return;

	auto UtilitiesSection = o_CommandLine.f_AddSection("Utilities", "Various utilities.", "Default");
	f_Register_DummyCommands(UtilitiesSection);
	f_Register_UpdateAgents(UtilitiesSection);
	f_Register_InstallP4VTools(UtilitiesSection);

	f_Register_SharedOptions(o_ToolsSection);
	f_Register_LfsReleaseStore(o_CommandLine);
	f_Register_RepositoryManagement(o_ToolsSection);
	f_Register_CheckLicense(o_ToolsSection);
	f_Register_Core(o_ToolsSection);
	f_Register_SetupWindows(o_ToolsSection);
}

DMibRuntimeClass(NMib::NConcurrency::CDistributedTool, CTool_Malterlib);
