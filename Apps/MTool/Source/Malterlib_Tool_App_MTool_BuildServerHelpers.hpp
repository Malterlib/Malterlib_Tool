// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

namespace NMib::NTool
{
	// Pass the original path. The comparison key uses '/' separators and retains a trailing separator only for the root "/".
	// The key can omit syntax a tool needs, such as the slash in C:/. Use fg_ProtectedDirectoryForwardPath to prepare a tool argument.
	// With _bWin32PathNames, expansion repeats after removing any extended-length prefix. For ordinary drive and UNC paths,
	// the file API uses extended-length form when the expanded path reaches MAX_PATH UTF-16 code units, including any remaining
	// trailing separators. The key keeps those names literal to match the path the file API opens. For shorter paths, UNC server
	// and share names stay literal. Other components lose their final period if they end in exactly one period. If the expanded
	// path ends in a name outside the UNC root, that name loses all trailing periods and spaces.
	inline NStr::CStr fg_ProtectedDirectoryComparePath(NStr::CStr const &_Path, bool _bWin32PathNames)
	{
		constexpr umint c_WindowsMaxPath = 260;

		auto fRemoveTrailingSeparators = [](NStr::CStr &o_Path)
			{
				while (o_Path.f_GetLen() > 1 && o_Path.f_EndsWith("/"))
					o_Path = o_Path.f_Left(o_Path.f_GetLen() - 1);
			}
		;

		NStr::CStr Path = NFile::CFile::fs_GetExpandedPath(_Path, true);

		if (!_bWin32PathNames)
		{
			fRemoveTrailingSeparators(Path);
			return Path;
		}

		if (Path.f_CmpNoCase("//?/UNC/", 8) == 0)
			Path = NFile::CFile::fs_GetExpandedPath("//" + Path.f_Extract(8), false);
		else if (Path.f_Cmp("//?/", 4) == 0)
			Path = NFile::CFile::fs_GetExpandedPath(Path.f_Extract(4), false);

		// Expansion can change the trailing separators. Trimming of the final name depends on whether the expanded path ends in a separator.
		bool bEndsWithSeparator = Path.f_GetLen() > 1 && Path.f_EndsWith("/");
		bool bLongPath = NStr::CWStr(Path).f_GetLen() >= c_WindowsMaxPath;
		fRemoveTrailingSeparators(Path);

		if (bLongPath)
			return Path;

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

	// Pass a path with '/' separators. After "//?/", the ProtectedDirs check accepts case-insensitive "UNC/" followed by a byte other than '/', or any byte followed by ":/".
	// A malformed entry can produce an empty comparison key. The resulting '/' prefix matches argument keys that start with '/'.
	inline bool fg_IsMalformedExtendedLengthPath(NStr::CStr const &_Path)
	{
		if (_Path.f_Cmp("//?/", 4) != 0)
			return false;

		NStr::CStr Rest = _Path.f_Extract(4);
		if (Rest.f_CmpNoCase("UNC/", 4) == 0)
			return Rest.f_GetLen() == 4 || fg_Const(Rest)[4] == '/';

		return !(Rest.f_GetLen() > 2 && fg_Const(Rest)[1] == ':' && fg_Const(Rest)[2] == '/');
	}

	// Pass the original argument and validate extended-length entries with fg_IsMalformedExtendedLengthPath first.
	// Matches use path components and ASCII case folding, without resolving symbolic links. Entries can end in a separator.
	// Relative entries and drive-relative arguments such as C: or C:Shared are ignored.
	inline bool fg_IsInProtectedDirectory(NStr::CStr const &_Path, NContainer::TCVector<NStr::CStr> const &_ProtectedDirectories, bool _bWin32PathNames)
	{
		// The drive root C:/ has the same key as C:, which names the working directory on that drive.
		bool bDriveRelative = _Path.f_GetLen() > 1 && fg_Const(_Path)[1] == ':' && (_Path.f_GetLen() == 2 || (fg_Const(_Path)[2] != '/' && fg_Const(_Path)[2] != '\\'));
		if (bDriveRelative)
			return false;

		NStr::CStr Path = fg_ProtectedDirectoryComparePath(_Path, _bWin32PathNames);

		for (auto const &ProtectedDirectory : _ProtectedDirectories)
		{
			// On Windows, an entry beginning with a single slash uses the drive or UNC server of the client's working directory.
			bool bDriveRoot
				= ProtectedDirectory.f_GetLen() > 2 && fg_Const(ProtectedDirectory)[1] == ':' && (fg_Const(ProtectedDirectory)[2] == '/' || fg_Const(ProtectedDirectory)[2] == '\\')
			;
			if (!ProtectedDirectory.f_StartsWith("/") && !bDriveRoot)
				continue;

			NStr::CStr Directory = fg_ProtectedDirectoryComparePath(ProtectedDirectory, _bWin32PathNames);

			// This comparison assumes that sibling directory names on build volumes are distinct even after ASCII case folding.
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

	// Pass the original argument. The server runs the tool in its own working directory, so the path is expanded on the client.
	// Expansion resolves ".." by name as the protection check does. On Windows, a single leading slash uses the drive or UNC server
	// of the client's working directory.
	// With _bWin32PathNames, apply Win32 name trimming before the server can open the path in extended-length form and preserve
	// the untrimmed names. Keep an existing extended-length prefix when the names stay the same.
	// An empty or slash-only expanded path is returned unchanged. For other paths, either _bWindowsPaths or _bWin32PathNames
	// selects backslashes, so Windows builds using DMibAlwaysUseLongWindowsPaths use backslashes with literal names.
	inline NStr::CStr fg_ProtectedDirectoryForwardPath(NStr::CStr const &_Param, bool _bWin32PathNames, bool _bWindowsPaths)
	{
		NStr::CStr Expanded = NFile::CFile::fs_GetExpandedPath(_Param, true);
		NStr::CStr Path = Expanded.f_TrimRight("/");

		if (Path.f_IsEmpty())
			return Expanded;

		if (_bWin32PathNames)
		{
			NStr::CStr Win32Path = fg_ProtectedDirectoryComparePath(_Param, true);
			NStr::CStr LiteralPath = fg_ProtectedDirectoryComparePath(_Param, false);
			if (Win32Path != LiteralPath)
			{
				NStr::CStr LiteralNames;
				if (LiteralPath.f_CmpNoCase("//?/UNC/", 8) == 0)
					LiteralNames = "//" + LiteralPath.f_Extract(8);
				else if (LiteralPath.f_Cmp("//?/", 4) == 0)
					LiteralNames = LiteralPath.f_Extract(4);

				if (LiteralNames != Win32Path)
					Path = Win32Path;
			}
		}

		// A drive root needs its separator because Windows reads a bare C: as the working directory on drive C.
		if ((Path.f_GetLen() == 2 && fg_Const(Path)[1] == ':') || _Param.f_EndsWith("/") || _Param.f_EndsWith("\\"))
			Path += "/";

		// Extended-length Win32 paths require backslashes as separators. Commands in cmd.exe can read a forward slash as an option prefix.
		if (_bWin32PathNames || _bWindowsPaths)
			NStr::fg_StrReplaceChar(Path, '/', '\\');

		return Path;
	}
}
