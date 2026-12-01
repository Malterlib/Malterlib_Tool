// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

namespace NMib::NTool
{
	// Pass the original path. The comparison key uses '/' separators and retains a trailing separator only for the root "/".
	// The key can omit syntax a tool needs, such as the slash in C:/, so it is only for comparison. The tool gets the original argument.
	// With _bWin32PathNames or _bWindowsPaths, expansion repeats after removing any extended-length prefix, since the file API opens a path with
	// and without the prefix as the same file. Without _bWin32PathNames, names stay literal. With it, for ordinary drive and UNC paths,
	// the file API uses extended-length form when the expanded path reaches MAX_PATH UTF-16 code units, including any remaining
	// trailing separators. The key keeps those names literal to match the path the file API opens. For shorter paths, UNC server
	// and share names stay literal. Other components lose their final period if they end in exactly one period. If the expanded
	// path ends in a name outside the UNC root, that name loses all trailing periods and spaces.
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
	// The operator writes the ProtectedDirs entries, so an entry whose server name is not a real server, such as //?/UNC/../Share, is not supported.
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
	// Relative entries and drive-relative arguments such as C:Shared are ignored. A bare drive entry or argument such as C: names the drive root.
	// A leading "//" stays a UNC prefix on every platform, so arguments for a POSIX runner must start with a single slash to match an entry.
	// On Windows, a path with a single leading separator expands with the drive or UNC server of the working directory,
	// so with a UNC working directory, arguments and entries in a protected directory name their share in full.
	inline bool fg_IsInProtectedDirectory(NStr::CStr const &_Path, NContainer::TCVector<NStr::CStr> const &_ProtectedDirectories, bool _bWin32PathNames, bool _bWindowsPaths)
	{
		// The upload of a directory argument appends "/*", so it reads a bare C: as the drive root.
		bool bBareDrive = _Path.f_GetLen() == 2 && fg_Const(_Path)[1] == ':';
		bool bDriveRelative = _Path.f_GetLen() > 2 && fg_Const(_Path)[1] == ':' && fg_Const(_Path)[2] != '/' && fg_Const(_Path)[2] != '\\';
		// The client can't tell which directory the runner's working directory on that drive is. Tool arguments are absolute or
		// relative to the working directory, so a drive-relative argument such as Z:Symbols is not supported in a protected directory.
		// Any character before the colon reads as a drive, so a POSIX directory whose name at the root starts with a colon, such as /:Symbols,
		// is not supported in ProtectedDirs.
		if (bDriveRelative)
			return false;

		NStr::CStr Path = fg_ProtectedDirectoryComparePath(bBareDrive ? _Path + "/" : _Path, _bWin32PathNames, _bWindowsPaths);

		for (auto const &ProtectedDirectory : _ProtectedDirectories)
		{
			// On Windows, an entry beginning with a single slash uses the drive or UNC server of the client's working directory.
			bool bDriveRoot
				= ProtectedDirectory.f_GetLen() > 2 && fg_Const(ProtectedDirectory)[1] == ':' && (fg_Const(ProtectedDirectory)[2] == '/' || fg_Const(ProtectedDirectory)[2] == '\\')
			;
			// An entry names an absolute directory, so a bare drive such as Z: is its root rather than the working directory on that drive.
			bool bBareDrive = ProtectedDirectory.f_GetLen() == 2 && fg_Const(ProtectedDirectory)[1] == ':';
			if (!ProtectedDirectory.f_StartsWith("/") && !bDriveRoot && !bBareDrive)
				continue;

			NStr::CStr Directory = fg_ProtectedDirectoryComparePath(bBareDrive ? ProtectedDirectory + "/" : ProtectedDirectory, _bWin32PathNames, _bWindowsPaths);

			// Entries match without their trailing separators and with ASCII case folding, so sibling directory names on build volumes must be
			// distinct after case folding, also on case-sensitive volumes.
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
