// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_App_MTool_Main.h"
#include "Malterlib_Tool_App_MTool_Malterlib.h"

void CTool_Malterlib::f_Register_SetupWindows(CDistributedAppCommandLineSpecification::CSection &o_ToolsSection)
{
	o_ToolsSection.f_RegisterCommand
		(
			{
				"Names"_o= _o["setup-windows"]
				, "Description"_o= "Set up the MSVC and Windows SDK files that Windows builds need, and those of the Windows Driver Kit with MalterlibWindowsSetup_WDK true.\n"
				"Downloads the packages that the build system lists in MalterlibWindowsSetup_Packages from Microsoft, verifies them and unpacks"
				" them to MalterlibWindowsSetup_Directory. Packages that are already there and haven't changed are left alone.\n"
				, "Category"_o= "Core"
				, "Options"_o=
				{
					"AcceptLicenses?"_o=
					{
						"Names"_o= _o["--accept-licenses"]
						, "Default"_o= false
						, "Description"_o= "Accept Microsoft's licenses for the files. When there is something to install and one of the licenses hasn't been accepted for the"
						" directory, the command lists the licenses and stops without this.\n"
						, "CanNegate"_o= false
					}
					, "Pretend?"_o=
					{
						"Names"_o= _o["--pretend", "-p"]
						, "Default"_o= false
						, "Description"_o= "List the packages that would be installed, without installing them.\n"
						, "CanNegate"_o= false
					}
					, fs_CachedEnvironmentOption(false)
				}
			}
			, [=, this](NEncoding::CEJsonSorted const _Params, NStorage::TCSharedPointer<CCommandLineControl> _pCommandLine) -> TCFuture<uint32>
			{
				co_await ECoroutineFlag_CaptureExceptions;

				CBuildSystem::CWindowsSetupOptions Options;
				Options.m_bAcceptLicenses = _Params["AcceptLicenses"].f_Boolean();
				Options.m_bPretend = _Params["Pretend"].f_Boolean();

				auto GenerateOptions = fs_ParseSharedOptions(_Params);
				co_return co_await f_RunBuildSystem
					(
						[=](NBuildSystem::CBuildSystem *_pBuildSystem) -> TCUnsafeFuture<CBuildSystem::ERetry>
						{
							co_return co_await _pBuildSystem->f_Action_SetupWindows(GenerateOptions, Options);
						}
						, _pCommandLine
						, GenerateOptions
					)
				;
			}
		)
	;
}
