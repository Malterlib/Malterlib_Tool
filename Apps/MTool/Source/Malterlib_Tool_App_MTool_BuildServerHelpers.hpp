// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

namespace NMib::NTool
{
	// Pass the original path. Use the result only for comparison because expansion can turn a drive root such as "C:/" into "C:".
	// When the local Windows converter selects extended-length syntax by length, it measures ordinary drive and UNC paths after removing
	// the extended-length prefix and expanding again. The converter restores the slash on a drive root, which stays below MAX_PATH either way.
	inline NStr::CStr fg_ProtectedDirectoryComparePath(NStr::CStr const &_Path, bool _bWin32PathNames, bool _bWindowsPaths)
	{
		constexpr umint c_WindowsMaxPath = 260;

		auto fRemoveTrailingSeparators = [](NStr::CStr &o_Path)
			{
				while (o_Path.f_GetLen() > 1 && o_Path.f_EndsWith("/"))
					o_Path = o_Path.f_Left(o_Path.f_GetLen() - 1);
			}
		;

		NStr::CStr Path = NFile::CFile::fs_GetExpandedPath(_Path, true);

		if (_bWin32PathNames || _bWindowsPaths)
		{
			if (Path.f_CmpNoCase("//?/UNC/", 8) == 0)
				Path = NFile::CFile::fs_GetExpandedPath("//" + Path.f_Extract(8), false);
			else if (Path.f_Cmp("//?/", 4) == 0)
				Path = NFile::CFile::fs_GetExpandedPath(Path.f_Extract(4), false);
		}

		if (!_bWin32PathNames)
		{
			fRemoveTrailingSeparators(Path);
			return Path;
		}

		// Count any separators left by expansion toward MAX_PATH. A final separator also changes how Win32 trims the preceding name.
		bool bEndsWithSeparator = Path.f_GetLen() > 1 && Path.f_EndsWith("/");
		bool bLongPath = NStr::CWStr(Path).f_GetLen() >= c_WindowsMaxPath;
		fRemoveTrailingSeparators(Path);

		if (bLongPath)
			return Path;

		// For UNC paths, leave the server and share names intact.
		umint RootLength = 0;
		if (Path.f_Cmp("//", 2) == 0 && Path.f_Cmp("//./", 4) != 0)
		{
			ch8 const *pRootEnd = Path.f_GetStr() + 2;
			for (umint iRootName = 0; iRootName < 2 && *pRootEnd; ++iRootName)
			{
				if (iRootName)
					++pRootEnd;

				while (*pRootEnd && *pRootEnd != '/')
					++pRootEnd;
			}

			RootLength = pRootEnd - Path.f_GetStr();
		}

		NStr::CStr Normalized = Path.f_Left(RootLength);
		NStr::CStr Name;
		// Before a separator, "dir." matches "dir" but "dir.." stays distinct. At the end of the path, both match "dir".
		auto fAddName = [&](bool _bLastName)
			{
				bool bRelative = Name == "." || Name == "..";
				if (!bRelative && Name.f_EndsWith(".") && !Name.f_EndsWith(".."))
					Name = Name.f_Left(Name.f_GetLen() - 1);

				if (_bLastName && !bEndsWithSeparator && !bRelative)
				{
					umint Length = Name.f_GetLen();
					while (Length > 0 && (fg_Const(Name)[Length - 1] == '.' || fg_Const(Name)[Length - 1] == ' '))
						--Length;

					Name = Name.f_Left(Length);
				}

				Normalized += Name;
				Name.f_Clear();
			}
		;

		for (ch8 const *pParse = Path.f_GetStr() + RootLength; *pParse; ++pParse)
		{
			if (*pParse == '/')
			{
				fAddName(false);
				Normalized.f_AddChar('/');
			}
			else
				Name.f_AddChar(*pParse);
		}

		fAddName(true);
		fRemoveTrailingSeparators(Normalized);

		return Normalized;
	}

	// Pass an entry with '/' separators before expansion. Win32 name trimming can reduce "//?/..." to an empty entry key.
	// The matcher would then use '/' as a prefix and accept any comparison key starting with '/'. The check accepts
	// any byte before ":/" and does not validate the server name after "UNC/".
	inline bool fg_IsMalformedExtendedLengthPath(NStr::CStr const &_Path)
	{
		if (_Path.f_Cmp("//?/", 4) != 0)
			return false;

		NStr::CStr Rest = _Path.f_Extract(4);
		if (Rest.f_CmpNoCase("UNC/", 4) == 0)
			return Rest.f_GetLen() == 4 || fg_Const(Rest)[4] == '/';

		return !(Rest.f_GetLen() > 2 && fg_Const(Rest)[1] == ':' && fg_Const(Rest)[2] == '/');
	}

	// Pass the original argument and check extended-length entries with fg_IsMalformedExtendedLengthPath first.
	// Compare expanded paths for equality or a prefix at a directory boundary, ignoring ASCII case even on case-sensitive volumes.
	// Expansion resolves ".." by name and leaves symbolic links and Windows short names unresolved. On POSIX, "/dir" and "//dir" remain distinct.
	// On Windows, a single leading slash inherits the current drive or UNC server. Include the share name for a UNC path.
	inline bool fg_IsInProtectedDirectory(NStr::CStr const &_Path, NContainer::TCVector<NStr::CStr> const &_ProtectedDirectories, bool _bWin32PathNames, bool _bWindowsPaths)
	{
		// Treat "C:" as the drive root in both arguments and entries because the upload searches "C:/*".
		bool bBareDrive = _Path.f_GetLen() == 2 && fg_Const(_Path)[1] == ':';
		bool bDriveRelative = _Path.f_GetLen() > 2 && fg_Const(_Path)[1] == ':' && fg_Const(_Path)[2] != '/' && fg_Const(_Path)[2] != '\\';
		// The client cannot resolve "Z:Symbols" against the runner's working directory on drive Z.
		// The drive check also excludes POSIX arguments such as "/:Symbols" because the second byte is a colon.
		if (bDriveRelative)
			return false;

		NStr::CStr Path = fg_ProtectedDirectoryComparePath(bBareDrive ? _Path + "/" : _Path, _bWin32PathNames, _bWindowsPaths);

		for (auto const &ProtectedDirectory : _ProtectedDirectories)
		{
			bool bDriveRoot
				= ProtectedDirectory.f_GetLen() > 2 && fg_Const(ProtectedDirectory)[1] == ':' && (fg_Const(ProtectedDirectory)[2] == '/' || fg_Const(ProtectedDirectory)[2] == '\\')
			;
			bool bBareDrive = ProtectedDirectory.f_GetLen() == 2 && fg_Const(ProtectedDirectory)[1] == ':';
			if (!ProtectedDirectory.f_StartsWith("/") && !bDriveRoot && !bBareDrive)
				continue;

			NStr::CStr Directory = fg_ProtectedDirectoryComparePath(bBareDrive ? ProtectedDirectory + "/" : ProtectedDirectory, _bWin32PathNames, _bWindowsPaths);

			if (Path.f_CmpNoCase(Directory) == 0)
				return true;

			NStr::CStr Prefix = Directory;
			if (!Prefix.f_EndsWith("/"))
				Prefix += "/";

			if (Path.f_StartsWithNoCase(Prefix))
				return true;
		}

		return false;
	}
}
