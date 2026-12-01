// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>
#include <Mib/Test/Test>

#include "../Apps/MTool/Source/Malterlib_Tool_App_MTool_BuildServerHelpers.h"

namespace NMib::NTool
{
	using namespace NMib::NStr;
	using namespace NMib::NContainer;
	using namespace NMib::NTest;

	struct CBuildServerHelpers_Tests : CTest
	{
		void f_DoTests();
	};

	void CBuildServerHelpers_Tests::f_DoTests()
	{
		DMibTestSuite("ProtectedDirs")
		{
			TCVector<CStr> ProtectedDirectories = {"/Build/Shared", "/Build/Tools/"};

			auto fCheck = [&](CStr const &_Case, CStr const &_Path, bool _bExpected)
				{
					DMibTestPath(_Case);
					DMibExpect(fg_IsInProtectedDirectory(_Path, ProtectedDirectories), ==, _bExpected);
				}
			;

			fCheck("Directory", "/Build/Shared", true);
			fCheck("Below", "/Build/Shared/Libraries/Lib", true);
			fCheck("OtherCase", "/build/SHARED/Libraries", true);
			fCheck("EntryWithSeparator", "/Build/Tools", true);
			fCheck("BelowEntryWithSeparator", "/Build/Tools/Compiler", true);
			fCheck("SharedNamePrefix", "/Build/SharedOther", false);
			fCheck("SharedNamePrefixBelow", "/Build/SharedOther/Libraries", false);
			fCheck("Parent", "/Build", false);
			fCheck("Unrelated", "/Source/Shared", false);

			DMibTestCategory("Win32PathNames")
			{
				TCVector<CStr> WindowsDirectories = {"C:/Build/Shared", "C:/Build/Tools./"};

				auto fCheckWin32 = [&](CStr const &_Case, CStr const &_Path, bool _bWin32PathNames, bool _bExpected)
					{
						DMibTestPath(_Case);
						DMibExpect(fg_IsInProtectedDirectory(_Path, WindowsDirectories, _bWin32PathNames), ==, _bExpected);
					}
				;

				fCheckWin32("TrailingPeriod", "C:/Build/Shared.", true, true);
				fCheckWin32("TrailingPeriodsAndSpaces", "C:/Build/Shared. .", true, true);
				fCheckWin32("EntryWithTrailingPeriod", "C:/Build/Tools", true, true);
				fCheckWin32("SharedNamePrefix", "C:/Build/Shared.Other", true, false);
				fCheckWin32("IntermediateTrailingPeriod", "C:/Build./Shared/Libraries", true, true);
				fCheckWin32("IntermediateTwoTrailingPeriods", "C:/Build../Shared", true, false);
				fCheckWin32("IntermediateThreeTrailingPeriods", "C:/Build.../Shared", true, false);
				fCheckWin32("IntermediateOnlyPeriods", "C:/.../Build/Shared", true, false);
				fCheckWin32("IntermediateTrailingSpace", "C:/Build /Shared", true, false);
				fCheckWin32("LastNameTwoTrailingPeriods", "C:/Build/Shared..", true, true);
				fCheckWin32("LastNamePeriodAndSpace", "C:/Build/Shared. ", true, true);
				fCheckWin32("LastNameOnlyPeriodAndSpace", "C:/Build/Shared/. ", true, true);
				fCheckWin32("LastNameOnlyPeriodsIsParent", "C:/Build/...", true, false);
				fCheckWin32("RepeatedTrailingSeparatorsAreExpandedAway", "C:/Build/Shared //", true, true);
				fCheckWin32("SingleTrailingSeparatorIsExpandedAway", "C:/Build/Shared /", true, true);
				fCheckWin32("TrailingSeparatorSinglePeriod", "C:/Build/Shared./", true, true);
				fCheckWin32("PeriodIsNameOnPosix", "C:/Build/Shared.", false, false);
				fCheckWin32("IntermediatePeriodIsNameOnPosix", "C:/Build./Shared", false, false);
				fCheckWin32("ExtendedLengthKeepsPeriods", "C:/Build/Tools./Bin", false, true);
			};

			DMibTestCategory("ExtendedLengthPaths")
			{
				CStr LongName;
				LongName.f_AddChars('L', 260);

				auto fCheckLong = [&](CStr const &_Case, CStr const &_Path, CStr const &_ProtectedDirectory, bool _bExpected)
					{
						DMibTestPath(_Case);
						DMibExpect(fg_IsInProtectedDirectory(_Path, {_ProtectedDirectory}, true), ==, _bExpected);
					}
				;

				fCheckLong("LongPathBelowWin32Directory", "C:/Build/Shared/" + LongName, "C:/Build/Shared.", true);
				fCheckLong("LongPathPeriodIsName", "C:/Build/Shared./" + LongName, "C:/Build/Shared", false);
				fCheckLong("LongDirectoryKeepsPeriods", "C:/Build/" + LongName + "../Bin", "C:/Build/" + LongName + "..", true);
				fCheckLong("LongDirectoryPeriodsAreName", "C:/Build/" + LongName + "/Bin", "C:/Build/" + LongName + "..", false);

				// Expansion removes both appended separators. The path stays below the Win32 length limit, so its trailing period is trimmed.
				CStr Base = "C:/Build/";
				Base.f_AddChars('S', 259 - 8 - Base.f_GetLen());
				Base += "Symbols.";
				DMibAssert(Base.f_GetLen(), ==, 259);
				fCheckLong("TrailingSeparatorsDontMakeLong", Base.f_Left(258), Base + "//", true);
				fCheckLong("ExpandedBeforeMeasuring", "C:/Build/Shared", "C:/Build/./Shared.", true);
			};

			DMibTestCategory("ExtendedLengthPrefix")
			{
				CStr Name;
				Name.f_AddChars('N', 243);
				CStr Directory = "C:/Build/" + Name;

				auto fCheckPrefixed = [&](CStr const &_Case, CStr const &_Path, CStr const &_ProtectedDirectory, bool _bExpected)
					{
						DMibTestPath(_Case);
						DMibExpect(fg_IsInProtectedDirectory(_Path, {_ProtectedDirectory}, true), ==, _bExpected);
					}
				;

				fCheckPrefixed("ShortAfterPrefixTrimsPeriod", "//?/" + Directory + "./Bin", "//?/" + Directory, true);
				fCheckPrefixed("PrefixMatchesUnprefixed", "//?/" + Directory + "/Bin", Directory, true);
				fCheckPrefixed("PrefixedUncMatchesUnc", "//?/UNC/server/Shared/Cache./Job", "//server/Shared/Cache", true);
				fCheckPrefixed("LongAfterPrefixKeepsPeriod", "//?/" + Directory + Name + "./Bin", "//?/" + Directory + Name, false);
				fCheckPrefixed("ExpandedAgainAfterPrefix", "//?/C:/Build/Shared //", "//?/C:/Build/Shared", true);
				fCheckPrefixed("UncExpandedAgainAfterPrefix", "//?/UNC/server/Shared/Cache //", "//server/Shared/Cache", true);
			};

			DMibTestCategory("ExtendedLengthPrefixLiteralWindowsNames")
			{
				auto fCheckLiteral = [&](CStr const &_Case, CStr const &_Path, CStr const &_ProtectedDirectory, bool _bWindowsPaths, bool _bExpected)
					{
						DMibTestPath(_Case);
						DMibExpect(fg_IsInProtectedDirectory(_Path, {_ProtectedDirectory}, false, _bWindowsPaths), ==, _bExpected);
					}
				;

				fCheckLiteral("PrefixedPathMatchesEntry", "//?/C:/Build/Symbols", "C:/Build/Symbols", true, true);
				fCheckLiteral("PrefixedEntryMatchesPath", "C:/Build/Symbols/Job", "//?/C:/Build/Symbols", true, true);
				fCheckLiteral("PrefixedUncMatchesUnc", "//?/UNC/server/Shared/Cache/Job", "//server/Shared/Cache", true, true);
				fCheckLiteral("PeriodStaysName", "//?/C:/Build/Symbols./Job", "C:/Build/Symbols", true, false);
				fCheckLiteral("PosixPrefixIsLiteral", "//?/C:/Build/Symbols", "C:/Build/Symbols", false, false);
			};

			DMibTestCategory("UncRoot")
			{
				auto fCheckUnc = [&](CStr const &_Case, CStr const &_Path, bool _bExpected)
					{
						DMibTestPath(_Case);
						DMibExpect(fg_IsInProtectedDirectory(_Path, {"//server/Shared/Cache"}, true), ==, _bExpected);
					}
				;

				fCheckUnc("Below", "//server/Shared/Cache/Job", true);
				fCheckUnc("DirectoryTrailingPeriod", "//server/Shared/Cache./Job", true);
				fCheckUnc("SharePeriodIsName", "//server/Shared./Cache/Job", false);
				fCheckUnc("ServerPeriodIsName", "//server./Shared/Cache/Job", false);
				fCheckUnc("ShareOnlyPeriodIsName", "//server/Shared.", false);
				DMibExpectTrue(fg_IsInProtectedDirectory("//server/Shared./Job", {"//server/Shared."}, true));
			};

			{
				DMibTestPath("Root");
				DMibExpectTrue(fg_IsInProtectedDirectory("/Source", {"/"}));
			}

			{
				DMibTestPath("RelativeEntry");
				CStr CurrentDirectory = NFile::CFile::fs_GetCurrentDirectory();
				DMibExpectFalse(fg_IsInProtectedDirectory(CurrentDirectory / "Symbols", {"Symbols"}, true));
				DMibExpectFalse(fg_IsInProtectedDirectory(CurrentDirectory / "Symbols", {"Symbols"}, false));
				DMibExpectFalse(fg_IsInProtectedDirectory(CurrentDirectory / "Symbols", {"./Symbols"}, true));
			}

			{
				DMibTestPath("ArgumentExpandedOnce");
				DMibExpectTrue(fg_IsInProtectedDirectory("C:/Build/Shared //", {"C:/Build/Shared"}, true));
				DMibExpectTrue(fg_IsInProtectedDirectory("C:/Build/Shared //", {"C:/Build/Shared //"}, true));
				DMibExpectTrue(fg_IsInProtectedDirectory("Symbols", {NFile::CFile::fs_GetCurrentDirectory() / "Symbols/"}, false));
				DMibExpectTrue(fg_IsInProtectedDirectory("Symbols/Job", {NFile::CFile::fs_GetCurrentDirectory() / "Symbols/"}, true));
			}

			{
				DMibTestPath("EntryTrailingSeparatorExpandedAway");
				DMibExpectFalse(fg_IsInProtectedDirectory("C:/Build/Shared /Job", {"C:/Build/Shared ./"}, true));
				DMibExpectTrue(fg_IsInProtectedDirectory("C:/Build/Shared/Job", {"C:/Build/Shared ./"}, true));
			}

			{
				DMibTestPath("DriveRelativeEntry");
				DMibExpectFalse(fg_IsInProtectedDirectory("C:Work/Shared", {"C:Work/Shared/"}, true));
				DMibExpectFalse(fg_IsInProtectedDirectory("C:Work/Shared/Job", {"C:Work/Shared"}, true));
				DMibExpectTrue(fg_IsInProtectedDirectory("C:/Work/Shared/Job", {"C:\\Work\\Shared"}, true));
			}

			{
				DMibTestPath("BareDriveEntry");
				DMibExpectTrue(fg_IsInProtectedDirectory("Z:/Symbols", {"Z:"}, true));
				DMibExpectTrue(fg_IsInProtectedDirectory("Z:/Symbols", {"Z:"}, false));
				DMibExpectTrue(fg_IsInProtectedDirectory("Z:\\Symbols\\Job", {"Z:"}, true));
				DMibExpectTrue(fg_IsInProtectedDirectory("Z:/", {"Z:"}, true));
				DMibExpectFalse(fg_IsInProtectedDirectory("Y:/Symbols", {"Z:"}, true));
				DMibExpectFalse(fg_IsInProtectedDirectory("Z:Symbols", {"Z:"}, true));
			}

			{
				DMibTestPath("BareDriveArgument");
				DMibExpectTrue(fg_IsInProtectedDirectory("C:", {"C:/"}, true));
				DMibExpectTrue(fg_IsInProtectedDirectory("C:", {"C:/"}, false));
				DMibExpectTrue(fg_IsInProtectedDirectory("Z:", {"Z:"}, true));
				DMibExpectFalse(fg_IsInProtectedDirectory("Y:", {"Z:"}, true));
				DMibExpectFalse(fg_IsInProtectedDirectory("Z:", {"Z:/Symbols"}, true));
			}

			{
				DMibTestPath("DriveRelativeArgument");
				DMibExpectFalse(fg_IsInProtectedDirectory("C:.", {"C:/"}, true));
				DMibExpectFalse(fg_IsInProtectedDirectory("C:Shared", {"C:/"}, true));
				DMibExpectTrue(fg_IsInProtectedDirectory("C:/", {"C:/"}, true));
				DMibExpectTrue(fg_IsInProtectedDirectory("C:\\", {"C:/"}, true));
				DMibExpectTrue(fg_IsInProtectedDirectory("C:/Build/..", {"C:/"}, true));
				DMibExpectTrue(fg_IsInProtectedDirectory("C:/Shared", {"C:/"}, true));
			}

			{
				DMibTestPath("EmptyEntry");
				DMibExpectFalse(fg_IsInProtectedDirectory("/Source", {""}));
			}

			{
				DMibTestPath("MalformedExtendedLengthEntry");
				DMibExpectTrue(fg_IsMalformedExtendedLengthPath("//?/"));
				DMibExpectTrue(fg_IsMalformedExtendedLengthPath("//?/..."));
				DMibExpectTrue(fg_IsMalformedExtendedLengthPath("//?/Symbols"));
				DMibExpectTrue(fg_IsMalformedExtendedLengthPath("//?/C:"));
				DMibExpectTrue(fg_IsMalformedExtendedLengthPath("//?/UNC/"));
				DMibExpectTrue(fg_IsMalformedExtendedLengthPath("//?/UNC//Shared"));
				DMibExpectFalse(fg_IsMalformedExtendedLengthPath("//?/C:/Build"));
				DMibExpectFalse(fg_IsMalformedExtendedLengthPath("//?/UNC/server/Shared"));
				DMibExpectFalse(fg_IsMalformedExtendedLengthPath("//server/Shared"));
				DMibExpectFalse(fg_IsMalformedExtendedLengthPath("C:/Build"));
				DMibExpectFalse(fg_IsMalformedExtendedLengthPath("/Build"));
			}

			DMibTestCategory("ForwardPath")
			{
				auto fCheckForward = [&](CStr const &_Case, CStr const &_Param, bool _bWin32PathNames, CStr const &_Expected)
					{
						DMibTestPath(_Case);
						// The default separator mode on Windows would emit backslashes even in cases that disable Win32 name trimming.
						DMibExpect(fg_ProtectedDirectoryForwardPath(_Param, _bWin32PathNames, false), ==, _Expected);
					}
				;

				auto fNativeSeparators = [](CStr const &_Path)
					{
						CStr Path = _Path;
						NStr::fg_StrReplaceChar(Path, '/', '\\');
						return Path;
					}
				;

				CStr CurrentDirectory = NFile::CFile::fs_GetCurrentDirectory();
				// On Windows, a leading slash takes its drive or UNC server from the working directory. On POSIX, the prefix is empty.
				CStr Drive = NFile::CFile::fs_GetExpandedPath(CStr("/"), true).f_TrimRight("/");

				fCheckForward("Win32ChangesNames", "C:/Build./Symbols", true, "C:\\Build\\Symbols");
				fCheckForward("Win32KeepsNames", "C:/Build/Symbols", true, "C:\\Build\\Symbols");
				fCheckForward("Win32NativeSeparators", "C:\\Build\\Symbols", true, "C:\\Build\\Symbols");
				fCheckForward("Win32RelativeIsAbsolute", "Symbols", true, fNativeSeparators(CurrentDirectory / "Symbols"));
				fCheckForward("RelativeIsAbsolute", "Symbols", false, CurrentDirectory / "Symbols");
				fCheckForward("RelativeTrailingSeparator", "Symbols/", false, (CurrentDirectory / "Symbols") + "/");
				fCheckForward("Win32RelativeTrailingSeparator", "Symbols/", true, fNativeSeparators((CurrentDirectory / "Symbols") + "/"));
				fCheckForward("RelativeComponentsResolved", "/Build/./Tools/../Symbols", false, Drive + "/Build/Symbols");
				fCheckForward("PosixNamesAreLiteral", "/Build./Symbols", false, Drive + "/Build./Symbols");
#ifndef DPlatformFamily_Windows
				fCheckForward("Root", "/", false, "/");
#endif
				fCheckForward("DriveRoot", "C:/", true, "C:\\");
				fCheckForward("BareDriveIsRoot", "Z:", true, "Z:\\");
				fCheckForward("DriveRootFromParent", "C:/Build/..", true, "C:\\");
				fCheckForward("DriveRootFromParentPosixNames", "C:/Build/..", false, "C:/");
				fCheckForward("ExtendedLengthKeepsPrefix", "//?/C:/Build/Shared", true, "\\\\?\\C:\\Build\\Shared");
				fCheckForward("ExtendedLengthNativeSeparators", "\\\\?\\C:\\Build\\Shared", true, "\\\\?\\C:\\Build\\Shared");
				fCheckForward("ExtendedLengthUNCKeepsPrefix", "//?/UNC/server/share/Build", true, "\\\\?\\UNC\\server\\share\\Build");
				fCheckForward("ExtendedLengthPosixNamesAreLiteral", "//?/C:/Build/Shared", false, "//?/C:/Build/Shared");
				{
					DMibTestPath("ExtendedLengthLiteralWindowsNamesKeepPrefix");
					DMibExpect(fg_ProtectedDirectoryForwardPath("//?/C:/Build/Shared", false, true), ==, "\\\\?\\C:\\Build\\Shared");
					DMibExpect(fg_ProtectedDirectoryForwardPath("//?/C:/Build/Shared./Job", false, true), ==, "\\\\?\\C:\\Build\\Shared.\\Job");
				}
				{
					DMibTestPath("WindowsPathsNativeSeparators");
					DMibExpect(fg_ProtectedDirectoryForwardPath("C:/Build/Symbols", false, true), ==, "C:\\Build\\Symbols");
					DMibExpect(fg_ProtectedDirectoryForwardPath("C:/", false, true), ==, "C:\\");
				}
				fCheckForward("ExtendedLengthChangedNamesLosePrefix", "//?/C:/Build./Shared", true, "C:\\Build\\Shared");
				fCheckForward("ExtendedLengthDriveRootFromParent", "//?/C:/Build/..", true, "\\\\?\\C:\\");
				{
					DMibTestPath("ExtendedLengthDriveRootFromParentLiteralWindowsNames");
					DMibExpect(fg_ProtectedDirectoryForwardPath("//?/C:/Build/..", false, true), ==, "\\\\?\\C:\\");
				}
				fCheckForward("TrailingSeparatorsForwardedAsOne", "C:/Build./Shared//", true, "C:\\Build\\Shared\\");
				fCheckForward("ContentsSuffixKept", "/Build/Tools/../Assets/.", false, Drive + "/Build/Assets/.");
				fCheckForward("ContentsSuffixBeforeSeparatorKept", "/Build/Assets/./", false, Drive + "/Build/Assets/.");
				fCheckForward("WorkingDirectoryContents", ".", false, CurrentDirectory + "/.");
				fCheckForward("WorkingDirectoryContentsWithSeparator", "./", false, CurrentDirectory + "/.");
				fCheckForward("Win32ContentsSuffixKept", "C:\\Build.\\Assets\\.", true, "C:\\Build\\Assets\\.");

				for
				(
					auto const &Param :
					{
						CStr("/Build/./Symbols/")
						, CStr("//?/C:/Build/Shared")
						, CStr("//?/C:/Build./Shared")
						, CStr("\\\\?\\C:\\Build\\Shared")
						, CStr("//?/UNC/server/share/Build")
						, CStr("C:/Build/..")
					}
				)
				{
					DMibTestPath(Param);
					CStr Forwarded = fg_ProtectedDirectoryForwardPath(Param, true);
					DMibExpect(fg_ProtectedDirectoryComparePath(Forwarded, true), ==, fg_ProtectedDirectoryComparePath(Param, true));
				}
			};
		};
	}

	DMibTestRegister(CBuildServerHelpers_Tests, Malterlib::Tool);
}
