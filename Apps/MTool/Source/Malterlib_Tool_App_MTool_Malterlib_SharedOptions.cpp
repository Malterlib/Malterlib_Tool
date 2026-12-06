// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_App_MTool_Main.h"
#include "Malterlib_Tool_App_MTool_Malterlib.h"

void CTool_Malterlib::f_Register_SharedOptions(CDistributedAppCommandLineSpecification::CSection &o_ToolsSection)
{
	CStr CurrentDirectory = fs_GetLogicalCurrentDirectory();
	auto BuildSystemFiles = CFile::fs_FindFiles(CurrentDirectory / "*.MBuildSystem");

	CEJsonOrdered DetailedPositionsDefault;
	{
		auto DetailedPositionsEnv = fg_GetSys()->f_GetEnvironmentVariable("Malterlib_UseDetailedPositions", "OnDemand");
		if (DetailedPositionsEnv == "true")
			DetailedPositionsDefault = true;
		else if (DetailedPositionsEnv == "false")
			DetailedPositionsDefault = false;
		else
			DetailedPositionsDefault = DetailedPositionsEnv;
	}

	bool bShowProgressDefault = fg_GetSys()->f_GetEnvironmentVariable("RunningCI", "") != "true" && fg_GetSys()->f_GetEnvironmentVariable("BUILDSERVER", "").f_LowerCase() != "true";

	o_ToolsSection.f_RegisterSectionOptions
		(
			{
				"CurrentDirectory?"_o=
				{
					"Names"_o= _o["--current-directory", "-C"]
					, "Default"_o= CurrentDirectory
					, "Description"_o= "The current directory to interpret other path options in relation to."
				}
				, "BuildSystem?"_o=
				{
					"Names"_o= _o["--build-system"]
					, "Default"_o= fg_GetSys()->f_GetEnvironmentVariable("Malterlib_BuildSystem", BuildSystemFiles.f_GetLen() == 1 ? BuildSystemFiles[0] : CStr())
					, "Description"_o= "The root build system file."
				}
				, "BaseDirectory?"_o=
				{
					"Names"_o= _o["--base-directory"]
					, "Default"_o= fg_GetSys()->f_GetEnvironmentVariable("Malterlib_BaseDirectory", "")
					, "Description"_o= "The base directory of the build system, which its files build source paths from.\n"
					"Leave empty for the directory of the build system file.\n"
				}
				, "Generator?"_o=
				{
					"Names"_o= _o["--generator"]
					, "Default"_o= fg_GetSys()->f_GetEnvironmentVariable("Malterlib_Generator", "")
					, "Description"_o= "The generator to use to generate the build system.\n"
					"Leave empty to use the default generator (Ninja) or the generator specified in Repo.conf\n"
				}
				, "OutputDirectory?"_o=
				{
					"Names"_o= _o["--output-directory"]
					, "Default"_o= fg_GetSys()->f_GetEnvironmentVariable("Malterlib_OutputDirectory", CurrentDirectory / "BuildSystem/Default")
					, "Description"_o= "Where to output the generated build system."
				}
				, "AbsoluteFilePaths?"_o=
				{
					"Names"_o= _o["--absolute-file-paths"]
					, "Default"_o= fg_GetSys()->f_GetEnvironmentVariable("Malterlib_AbsoluteFilePaths", "true") == "true"
					, "Description"_o= "Use absolute file paths when generating."
				}
				, "SingleThreaded?"_o=
				{
					"Names"_o= _o["--single-threaded"]
					, "Default"_o= fg_GetSys()->f_GetEnvironmentVariable("Malterlib_SingleThreaded", "false") == "true"
					, "Description"_o= "Only use a single thread when generating."
				}
				, "UseUserSettings?"_o=
				{
					"Names"_o= _o["--use-user-settings"]
					, "Default"_o= fg_GetSys()->f_GetEnvironmentVariable("Malterlib_UseUserSettings", "true") == "true"
					, "Description"_o= "Use user settings."
				}
				, "SkipUpdate?"_o=
				{
					"Names"_o= _o["--skip-update"]
					, "Default"_o= fg_GetSys()->f_GetEnvironmentVariable("Malterlib_SkipUpdate", "false") == "true"
					, "Description"_o= "Skip repository updates."
				}
				, "ForceUpdateRemotes?"_o=
				{
					"Names"_o= _o["--force-update-remotes"]
					, "Default"_o= true
					, "Description"_o= "Force update local tags when updating remotes.\n"
				}
				, "ForceUpdateHooks?"_o=
				{
					"Names"_o= _o["--force-update-hooks"]
					, "Default"_o= false
					, "Description"_o= "Force re-checking and updating of managed repository hooks.\n"
				}
				, "GitFetchTimeout?"_o=
				{
					"Names"_o= _o["--fetch-timeout"]
					, "Default"_o= fg_GetSys()->f_GetEnvironmentVariable("Malterlib_GitFetchTimeout", "5").f_ToInt()
					, "Description"_o= "The number of seconds to wait before timing out git fetches."
				}
				, "Reconcile?"_o=
				{
					"Names"_o= _o["--reconcile"]
					, "Default"_o= ""
					, "Description"_o= "Options for how to reconcile repository updates.\n"
					"Format: Wildcard:Action[,Wildcard:Action]...\n"
					"Valid actions\r"
					"@Indent=12\r"
					"   auto:         Accept recommended actions\r"
					"   rebase:       Rebase repositories\r"
					"   reset:        Reset repositories (WARNING changes can be lost)\r"
					"   leave:        Leave repositories as is, no action taken\r"
					"   fork-remote:  Fork from a configured remote on a supported hosting provider into the missing origin (when origin is missing)\r"
					"   clone-remote: Clone from a configured non-origin remote into the missing origin (when origin is missing)\r"
					"   init:         Initialize a missing repository locally with a placeholder commit (when no remote has it yet)\r"
				}
				, "ReconcileRemoved?"_o=
				{
					"Names"_o= _o["--reconcile-removed"]
					, "Default"_o= ""
					, "Description"_o= "Options for how to reconcile repositories that are no longer referenced.\n"
					"Format: Wildcard:Action[,Wildcard:Action]...\n"
					"Valid actions\r"
					"@Indent=12\r"
					"   leave:   Leave removed repositories on disk\r"
					"   delete:  Delete removed repositories from disk (WARNING repository and all unpushed history will be deleted permanently)\r"
				}
				, "ReconcileCheckout?"_o=
				{
					"Names"_o= _o["--reconcile-checkout"]
					, "Default"_o= ""
					, "Description"_o= "Authorize branch switches that mib refuses after a manual checkout or on a detached HEAD.\n"
					"Format: Wildcard:Action[,Wildcard:Action]...\n"
					"Valid actions\r"
					"@Indent=12\r"
					"   switch:  Switch to the expected branch. Stashes use the branch being left or detached-<Commit>.\r"
				}
				, "IgnoreLeave?"_o=
				{
					"Names"_o= _o["--ignore-leave"]
					, "Default"_o= false
					, "Description"_o= "Reconcile removed repositories as if none set Repository.ReconcileRemoved \"Leave\". The repositories that were left on"
					" disk are removed repositories again, and --reconcile-removed decides what happens to them. Without it, the command lists them and"
					" stops.\n"
				}
				, "ReconcileForce?"_o=
				{
					"Names"_o= _o["--reconcile-force"]
					, "Default"_o= false
					, "Description"_o= "Force reconcile options to apply to all wildcards, even for repositories that you have not seen recommended actions for.\n"
				}
				, "ReconcileNoOptions?"_o=
				{
					"Names"_o= _o["--reconcile-no-options"]
					, "Default"_o= fg_GetSys()->f_GetEnvironmentVariable("Malterlib_ReconcileNoOptions", "false") == "true"
					, "Hidden"_o= true
					, "Description"_o= "[INTERNAL] Ignore reconcile options for this run. mib.sh passes this option when relaunching after MTool exits with code 4. "
					"Defaults to true when Malterlib_ReconcileNoOptions=true, which mib sets on a bootstrap retry unless --reconcile-force is given.\n"
				}
				, "Stash?"_o=
				{
					"Names"_o= _o["--stash"]
					, "Default"_o= true
					, "Description"_o= "Stash local changes before switching branches during repository update.\n"
					"Changes are stashed with a predetermined name and restored when switching back.\n"
				}
				, "DetailedPositions?"_o=
				{
					"Names"_o= _o["--detailed-positions"]
					, "Type"_o= COneOf{true, false, "OnDemand"}
					, "Default"_o= fg_Move(DetailedPositionsDefault)
					, "Description"_o= "Use detailed positions.\n"
					"Enabling detailed positions is going to significantly affect performance. The default is OnDemand which will re-run the command"
					" with detailed positions in case of an error."
				}
				, "DetailedValues?"_o=
				{
					"Names"_o= _o["--detailed-values"]
					, "Default"_o= false
					, "Description"_o= "Show values for contributing positions.\n"
					"Enabling detailed values is going to significantly affect performance"
				}
				, "WaitForLock?"_o=
				{
					"Names"_o= _o["--wait-for-lock"]
					, "Default"_o= fg_GetSys()->f_GetEnvironmentVariable("MalterlibBuildLockWait", "false") == "true"
					, "Description"_o= "Wait for another generation of the same build system to finish, instead of refusing to generate.\n"
				}
				, "LockTimeout?"_o=
				{
					"Names"_o= _o["--lock-timeout"]
					, "Default"_o= fg_GetSys()->f_GetEnvironmentVariable("MalterlibBuildLockTimeout", "-1").f_ToFloat(fp64(-1.0))
					, "Description"_o= "Wait for a lock of the build system for at most this many seconds. Zero or more implies --wait-for-lock, and"
					" negative sets no limit.\n"
				}
				, "ShowRepoProgress?"_o=
				{
					"Names"_o= _o["--show-repo-progress"]
					, "Default"_o= fg_GetSys()->f_GetEnvironmentVariable("Malterlib_ShowRepoProgress", bShowProgressDefault ? "true" : "") == "true"
					, "Description"_o= "Show progress while repository operations are ongoing."
				}
			}
		)
	;
}
