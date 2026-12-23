// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "Malterlib_Tool_App_MTool_Main.h"

#include <Mib/BuildSystem/BuildSystem>
#include <Mib/Encoding/EJson>
#include <Mib/CommandLine/AnsiEncoding>

struct CTool_Malterlib : public CDistributedTool, public CAllowUnsafeThis
{
	static CStr fs_GetLogicalCurrentDirectory();
	static CStr fs_GetFileNameOrEmpty(CEJsonSorted const &_Param, CStr const &_CurrentDirectory);
	static CStr fs_DefaultVisualStudioVersion(CStr const &_RootPath);
	static CGenerateOptions fs_ParseSharedOptions(CEJsonSorted const &_Params);
	static CEJsonOrdered::CKeyValue fs_CachedEnvironmentOption(bool _bDefault);
	static CEJsonOrdered::CKeyValue fs_RepoNameFilterOption();

	DMibRunsToCompletionEntry static TCFuture<void> fs_InstallBinaries(NStorage::TCSharedPointer<CCommandLineControl> _pCommandLine);

	DMibRunsToCompletionEntry TCFuture<uint32> f_RunBuildSystem
		(
			NFunction::TCFunctionMovable<TCFuture<CBuildSystem::ERetry> (CBuildSystem *_pBuildSystem)> _fCommand
			, NStorage::TCSharedPointer<CCommandLineControl> _pCommandLine
			, CGenerateOptions _GenerateOptions
			, bool _bOutputToStdErr = false
		)
	;

	void f_Register_SharedOptions(CDistributedAppCommandLineSpecification::CSection &o_ToolsSection);
	void f_Register_DummyCommands(CDistributedAppCommandLineSpecification::CSection &o_UtilitiesSection);
	void f_Register_Core(CDistributedAppCommandLineSpecification::CSection &o_ToolsSection);
	void f_Register_RepositoryManagement(CDistributedAppCommandLineSpecification::CSection &o_ToolsSection);
	void f_Register_LfsReleaseStore(CDistributedAppCommandLineSpecification &o_CommandLine);
	void f_Register_CheckLicense(CDistributedAppCommandLineSpecification::CSection &o_ToolsSection);
	void f_Register_SetupWindows(CDistributedAppCommandLineSpecification::CSection &o_ToolsSection);
	void f_Register_UpdateAgents(CDistributedAppCommandLineSpecification::CSection &o_UtilitiesSection);
	void f_Register_InstallP4VTools(CDistributedAppCommandLineSpecification::CSection &o_UtilitiesSection);

	void f_Register
		(
			TCActor<CDistributedToolAppActor> const &_ToolActor
			, CDistributedAppCommandLineSpecification::CSection &o_ToolsSection
			, CDistributedAppCommandLineSpecification &o_CommandLine
			, NStr::CStr const &_ClassName
		)
		override
	;
};
