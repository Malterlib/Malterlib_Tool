// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_App_MTool_Main.h"

#include "zlib.h"
#include "contrib/minizip/ioapi.h"
#include "contrib/minizip/unzip.h"

#include <Mib/Encoding/EJson>
#include <Mib/Encoding/JsonShortcuts>
#include <Mib/Container/Regions>
#include <Mib/Cryptography/RandomID>

#include "Malterlib_Tool_App_MTool_WindowsSymbols.h"

namespace
{
	struct CBinaryStreamMiniZipAdaptor
	{
		CBinaryStreamMiniZipAdaptor();
		void f_SetFunctions(zlib_filefunc_def *_pFileFunc);
		void f_SetFunctions(zlib_filefunc64_def *_pFileFunc);

	private:
		static voidpf ZCALLBACK fsp_FOpenFunc(voidpf _pOpaque, char const *_pFileName, int _Mode);
		static voidpf ZCALLBACK fsp_FOpen64Func(voidpf _pOpaque, void const *_pFileName, int _Mode);
		static uLong ZCALLBACK fsp_FReadFunc(voidpf _pOpaque, voidpf _pStream, void *_pBuffer, uLong _Size);
		static uLong ZCALLBACK fsp_FWriteFunc(voidpf _pOpaque, voidpf _pStream, void const *_pBuffer, uLong _Size);
		static long ZCALLBACK fsp_FTellFunc(voidpf _pOpaque, voidpf _pStream);
		static ZPOS64_T ZCALLBACK fsp_FTell64Func(voidpf _pOpaque, voidpf _pStream);
		static long ZCALLBACK fsp_FSeekFunc(voidpf _pOpaque, voidpf _pStream, uLong _Offset, int _Origin);
		static long ZCALLBACK fsp_FSeek64Func(voidpf _pOpaque, voidpf _pStream, ZPOS64_T _Offset, int _Origin);
		static int ZCALLBACK fsp_FCloseFunc(voidpf _pOpaque, voidpf _pStream);
		static int ZCALLBACK fsp_FErrorFunc(voidpf _pOpaque, voidpf _pStream);
	};

	CBinaryStreamMiniZipAdaptor::CBinaryStreamMiniZipAdaptor()
	{
	}

	void CBinaryStreamMiniZipAdaptor::f_SetFunctions(zlib_filefunc_def *_pFileFunc)
	{
		_pFileFunc->zopen_file = fsp_FOpenFunc;
		_pFileFunc->zread_file = fsp_FReadFunc;
		_pFileFunc->zwrite_file = fsp_FWriteFunc;
		_pFileFunc->ztell_file = fsp_FTellFunc;
		_pFileFunc->zseek_file = fsp_FSeekFunc;
		_pFileFunc->zclose_file = fsp_FCloseFunc;
		_pFileFunc->zerror_file = fsp_FErrorFunc;
		_pFileFunc->opaque = this;
	}

	void CBinaryStreamMiniZipAdaptor::f_SetFunctions(zlib_filefunc64_def *_pFileFunc)
	{
		_pFileFunc->zopen64_file = fsp_FOpen64Func;
		_pFileFunc->zread_file = fsp_FReadFunc;
		_pFileFunc->zwrite_file = fsp_FWriteFunc;
		_pFileFunc->ztell64_file = fsp_FTell64Func;
		_pFileFunc->zseek64_file = fsp_FSeek64Func;
		_pFileFunc->zclose_file = fsp_FCloseFunc;
		_pFileFunc->zerror_file = fsp_FErrorFunc;
		_pFileFunc->opaque = this;
	}

	voidpf ZCALLBACK CBinaryStreamMiniZipAdaptor::fsp_FOpenFunc(voidpf _pOpaque, char const *_pFileName, int _Mode)
	{
		CFile *pFile = DNew CFile;
		if (pFile == nullptr)
			return nullptr;

		CStr FileName(_pFileName);

		EFileOpen OpenMode = EFileOpen_None;

		if (_Mode & ZLIB_FILEFUNC_MODE_READ)
			OpenMode |= EFileOpen_Read;
		if (_Mode & ZLIB_FILEFUNC_MODE_WRITE)
			OpenMode |= EFileOpen_Write;

		if (_Mode & ZLIB_FILEFUNC_MODE_EXISTING)
			OpenMode |= EFileOpen_DontTruncate;
		else
			OpenMode |= EFileOpen_DontOpenExisting;

		if (!(_Mode & ZLIB_FILEFUNC_MODE_CREATE))
			OpenMode |= EFileOpen_DontCreate;

		try
		{
			pFile->f_Open(FileName, OpenMode);
		}
		catch (CException const &_Exception)
		{
			DConErrOut("Exception opening zip file: {}", _Exception);
		}

		return pFile;
	}

	voidpf ZCALLBACK CBinaryStreamMiniZipAdaptor::fsp_FOpen64Func(voidpf _pOpaque, void const *_pFileName, int _Mode)
	{
		return fsp_FOpenFunc(_pOpaque, (ch8 const *)_pFileName, _Mode);
	}

	uLong ZCALLBACK CBinaryStreamMiniZipAdaptor::fsp_FReadFunc(voidpf _pOpaque, voidpf _pStream, void *_pBuffer, uLong _Size)
	{
		CFile *pFile = (CFile *)_pStream;

		pFile->f_Read(_pBuffer, _Size);
		return _Size;
	}

	uLong ZCALLBACK CBinaryStreamMiniZipAdaptor::fsp_FWriteFunc(voidpf _pOpaque, voidpf _pStream, void const *_pBuffer, uLong _Size)
	{
		CFile *pFile = (CFile *)_pStream;

		pFile->f_Write(_pBuffer, _Size);
		return _Size;
	}

	long ZCALLBACK CBinaryStreamMiniZipAdaptor::fsp_FTellFunc(voidpf _pOpaque, voidpf _pStream)
	{
		CFile *pFile = (CFile *)_pStream;

		return pFile->f_GetPosition();
	}

	ZPOS64_T ZCALLBACK CBinaryStreamMiniZipAdaptor::fsp_FTell64Func(voidpf _pOpaque, voidpf _pStream)
	{
		CFile *pFile = (CFile *)_pStream;

		return pFile->f_GetPosition();
	}

	long ZCALLBACK CBinaryStreamMiniZipAdaptor::fsp_FSeekFunc(voidpf _pOpaque, voidpf _pStream, uLong _Offset, int _Origin)
	{
		CFile *pFile = (CFile *)_pStream;

		switch (_Origin)
		{
		case ZLIB_FILEFUNC_SEEK_CUR: pFile->f_AddPosition(_Offset); break;
		case ZLIB_FILEFUNC_SEEK_END: pFile->f_SetPositionFromEnd(_Offset); break;
		case ZLIB_FILEFUNC_SEEK_SET: pFile->f_SetPosition(_Offset); break;
		default: return -1;
		}

		return 0;
	}

	long ZCALLBACK CBinaryStreamMiniZipAdaptor::fsp_FSeek64Func(voidpf _pOpaque, voidpf _pStream, ZPOS64_T _Offset, int _Origin)
	{
		CFile *pFile = (CFile *)_pStream;

		switch (_Origin)
		{
		case ZLIB_FILEFUNC_SEEK_CUR: pFile->f_AddPosition(_Offset); break;
		case ZLIB_FILEFUNC_SEEK_END: pFile->f_SetPositionFromEnd(_Offset); break;
		case ZLIB_FILEFUNC_SEEK_SET: pFile->f_SetPosition(_Offset); break;
		default: return -1;
		}

		return 0;
	}

	int ZCALLBACK CBinaryStreamMiniZipAdaptor::fsp_FCloseFunc(voidpf _pOpaque, voidpf _pStream)
	{
		CFile *pFile = (CFile *)_pStream;

		pFile->f_Close();
		delete pFile;
		return 0;
	}

	int ZCALLBACK CBinaryStreamMiniZipAdaptor::fsp_FErrorFunc(voidpf _pOpaque, voidpf _pStream)
	{
		/* We never return errors */
		return 0;
	}
}

struct CTool_SymbolExtractor : public CTool2
{
	struct CParams
	{
		CParams(DMibKeepsArgument TCMap<CStr, CStr> const &_Params);
		CStr const &operator [] (CStr const &_Key) const;
		CStr f_GetValue(CStr const &_Key, CStr const &_DefaultValue) const;

		TCMap<CStr, CStr> const &m_Params;
	};

	struct CDatabase
	{
		struct CSymbolFile
		{
			auto operator <=> (CSymbolFile const &_Right) const noexcept = default;

			CStr m_BasePath;
			CStr m_FileName;
		};

		void f_Read(CStr const &_FileName);
		void f_Write(CStr const &_FileName) const;

		TCRegions<CTime> m_SourceTimes;
		TCMap<CTime, TCSet<CStr>> m_SourceFilesByTime;

		TCMap<CTime, TCSet<CSymbolFile>> m_SymbolFilesByTime;
		TCMap<CStr, CTime> m_PDBTimestamps;
		TCMap<CStr, CSymbolFile> m_OutstandingPDPFiles;
	};

	CTime f_GetExecutableTimestamp(CStr const &_Path, CStr &o_PDBFile);
	static void fs_CheckUnzipError(int _Error, CStr const &_File);
	CTime f_GetZipTimestamp(CStr const &_Path);
	aint f_Run(TCVector<CStr> const &_Files, TCMap<CStr, CStr> const &_Params) override;
};

CTool_SymbolExtractor::CParams::CParams(DMibKeepsArgument TCMap<CStr, CStr> const &_Params)
	: m_Params(_Params)
{
}

CStr const &CTool_SymbolExtractor::CParams::operator [] (CStr const &_Key) const
{
	if (auto *pParam = m_Params.f_FindEqual(_Key))
		return *pParam;

	DError(fg_Format("Missing param: {}=", _Key));
}

CStr CTool_SymbolExtractor::CParams::f_GetValue(CStr const &_Key, CStr const &_DefaultValue) const
{
	if (auto *pParam = m_Params.f_FindEqual(_Key))
		return *pParam;
	return _DefaultValue;
}

void CTool_SymbolExtractor::CDatabase::f_Read(CStr const &_FileName)
{
	CEJsonSorted Database;

	if (CFile::fs_FileExists(_FileName))
		Database = CEJsonSorted::fs_FromString(CFile::fs_ReadStringFromFile(_FileName, true), _FileName);
	else
		return;

	for (auto &Region : Database["SourceRegions"].f_Array())
	{
		auto &Start = Region["Start"].f_Date();
		m_SourceTimes.f_MakeRegion(Start, Region["End"].f_Date());
	}

	for (auto &File : Database["SourceFiles"].f_Array())
		m_SourceFilesByTime[File["Time"].f_Date()][File["FileName"].f_String()];

	for (auto &File : Database["SymbolFiles"].f_Array())
		m_SymbolFilesByTime[File["Time"].f_Date()][CDatabase::CSymbolFile{File["BasePath"].f_String(), File["FileName"].f_String()}];

	for (auto &Timestamp : Database["PDBTimeStamps"].f_Object())
		m_PDBTimestamps[Timestamp.f_Name()] = Timestamp.f_Value().f_Date();

	for (auto &File : Database["OutstandingPDBFiles"].f_Object())
		m_OutstandingPDPFiles[File.f_Name()] = CDatabase::CSymbolFile{File.f_Value()["BasePath"].f_String(), File.f_Value()["FileName"].f_String()};
}

void CTool_SymbolExtractor::CDatabase::f_Write(CStr const &_FileName) const
{
	CEJsonSorted Database;

	{
		auto &OutRegions = Database["SourceRegions"] = EJsonType_Array;

		for (auto &Time : m_SourceTimes)
		{
			CEJsonSorted TimeData = {"Start"_= Time.f_Start(), "End"_= Time.f_End()};

			auto &Files = TimeData["Files"] = EJsonType_Array;

			TCSet<CStr> FileNames;
			auto iFiles = m_SourceFilesByTime.f_GetIterator_SmallestGreaterThanEqual(Time.f_Start());
			for (; iFiles && iFiles.f_GetKey() <= Time.f_End(); ++iFiles)
			{
				for (auto &FileName : *iFiles)
					FileNames[FileName];
			}

			for (auto &FileName : FileNames)
				Files.f_Insert(FileName);

			OutRegions.f_Insert(fg_Move(TimeData));
		}
	}

	{
		auto &OutFiles = Database["SourceFiles"] = EJsonType_Array;

		for (auto &Files : m_SourceFilesByTime)
		{
			for (auto &File : Files)
			{
				CEJsonSorted FileData = {"Time"_= m_SourceFilesByTime.fs_GetKey(Files), "FileName"_= File};

				OutFiles.f_Insert(fg_Move(FileData));
			}
		}
	}

	{
		auto &OutFiles = Database["SymbolFiles"] = EJsonType_Array;

		for (auto &Files : m_SymbolFilesByTime)
		{
			auto &FileTime = m_SymbolFilesByTime.fs_GetKey(Files);

			for (auto &File : Files)
			{
				OutFiles.f_Insert() = _=
					{
						"Time"_= FileTime
						, "BasePath"_= File.m_BasePath
						, "FileName"_= File.m_FileName
					}
				;
			}
		}
	}

	{
		auto &Timestamps = Database["PDBTimeStamps"] = EJsonType_Object;

		for (auto &Time : m_PDBTimestamps)
			Timestamps[m_PDBTimestamps.fs_GetKey(Time)] = Time;
	}

	{
		auto &OutFiles = Database["OutstandingPDBFiles"] = EJsonType_Object;

		for (auto &File : m_OutstandingPDPFiles)
		{
			OutFiles[m_OutstandingPDPFiles.fs_GetKey(File)] = _=
				{
					"BasePath"_= File.m_BasePath
					, "FileName"_= File.m_FileName
				}
			;
		}
	}

	CFile::fs_WriteStringToFile(_FileName, Database.f_ToString(), false);
}

CTime CTool_SymbolExtractor::f_GetExecutableTimestamp(CStr const &_Path, CStr &o_PDBFile)
{
	NTool::CWindowsExecutableInfo ExecutableInfo = NTool::fg_GetWindowsExecutableInfo(_Path);
	o_PDBFile = ExecutableInfo.m_PDBGuid;
	return ExecutableInfo.m_Timestamp;
}

void CTool_SymbolExtractor::fs_CheckUnzipError(int _Error, CStr const &_File)
{
	switch (_Error)
	{
	case UNZ_OK: return;
	case UNZ_END_OF_LIST_OF_FILE: DError(fg_Format("Unzip: End of list of file: {}", _File));
	case UNZ_ERRNO: DError(fg_Format("Unzip: Errno, {}", _File));
	case UNZ_PARAMERROR: DError(fg_Format("Unzip: Param error: {}", _File));
	case UNZ_BADZIPFILE: DError(fg_Format("Unzip: bad zip file: {}", _File));
	case UNZ_INTERNALERROR: DError(fg_Format("Unzip: internal error: {}", _File));
	case UNZ_CRCERROR: DError(fg_Format("Unzip: CRC error: {}", _File));
	}

	DError(fg_Format("Unzip: {}: {}", _Error, _File));
}

CTime CTool_SymbolExtractor::f_GetZipTimestamp(CStr const &_Path)
{
	CBinaryStreamMiniZipAdaptor Adaptor;

	zlib_filefunc64_def Functions;
	Adaptor.f_SetFunctions(&Functions);

	unzFile pZipFile = unzOpen2_64(_Path, &Functions);
	if (!pZipFile)
		DError(fg_Format("Failed to create zip file: {}", _Path));
	auto Cleanup = g_OnScopeExit / [&]()
		{
			unzClose(pZipFile);
		}
	;

	fs_CheckUnzipError(unzGoToFirstFile(pZipFile), _Path);

	unz_file_info64 FileInfo;
	CStr FileName;
	CByteVector ExtraField;
	ExtraField.f_SetLen(65536);
	CStr Comment;
	fs_CheckUnzipError(unzGetCurrentFileInfo64(pZipFile, &FileInfo, FileName.f_GetStr(256), 256, ExtraField.f_GetArray(), ExtraField.f_GetLen(), Comment.f_GetStr(256), 256), _Path);

	auto &Date = FileInfo.tmu_date;

	if
	(
		fg_Clamp(Date.tm_mon, 0, 11) != Date.tm_mon
		|| fg_Clamp(Date.tm_mday, 1, int32(CTimeConvert::fs_GetDaysInMonth(Date.tm_year, Date.tm_mon))) != Date.tm_mday
		|| fg_Clamp(Date.tm_hour, 0, 23) != Date.tm_hour
		|| fg_Clamp(Date.tm_min, 0, 59) != Date.tm_min
		|| fg_Clamp(Date.tm_sec, 0, 59) != Date.tm_sec
	)
	{
		DError(fg_Format("Invalid date in zip file: {}", _Path));
	}

	CTime Time = CTimeConvert::fs_CreateTime(Date.tm_year, Date.tm_mon + 1, Date.tm_mday, Date.tm_hour, Date.tm_min, Date.tm_sec).f_ToLocal();

	ExtraField.f_SetLen(FileInfo.size_file_extra);

	TCBinaryStreamMemoryConstRef<> ExtraStream(ExtraField);

	bool bFoundTimeHeader = false;

	while (!ExtraStream.f_IsAtEndOfStream())
	{
		uint16 HeaderID;
		ExtraStream >> HeaderID;
		uint16 HeaderSize;
		ExtraStream >> HeaderSize;
		auto StartPos = ExtraStream.f_GetPosition();

		if (HeaderID == 0x000d)
		{
		}
		else if (HeaderID == 0x5455)
		{
			uint8 Flags;
			uint32 UnixTimestamp;

			ExtraStream >> Flags;
			ExtraStream >> UnixTimestamp;

			Time = CTimeConvert::fs_FromUnixSeconds(UnixTimestamp);
			bFoundTimeHeader = true;
		}

		ExtraStream.f_SetPosition(StartPos + HeaderSize);
	}

	if (!bFoundTimeHeader)
		DConErrOut("WARNING {}: Did not find extended timestamp header\n", _Path);

	return Time;
}

aint CTool_SymbolExtractor::f_Run(TCVector<CStr> const &_Files, TCMap<CStr, CStr> const &_Params)
{
	CParams Params(_Params);

	CStr DatabaseFileName = CFile::fs_GetExpandedPath(CStr("SymbolDatabase.json"));
	CStr Action = Params["Action"];

	if (Action == "ExtractTimeRanges")
	{
		CTimeSpan StartMargin = CTimeSpanConvert::fs_CreateHourSpan(-2);
		CTimeSpan EndMargin = CTimeSpanConvert::fs_CreateHourSpan(2);
		CDatabase Database;

		Database.f_Read(DatabaseFileName);

		CStr SourceDirectory = CFile::fs_GetExpandedPath(Params["SourceDirectory"]);

		TCVector<CStr> ExecutableFiles = CFile::fs_FindFiles(SourceDirectory + "/*.exe", EFileAttrib_File, true);
		ExecutableFiles.f_Insert(CFile::fs_FindFiles(SourceDirectory + "/*.dll", EFileAttrib_File, true));

		for (auto &File : ExecutableFiles)
		{
			CTime FileTime;
			try
			{
				CStr PDBGuid;
				FileTime = f_GetExecutableTimestamp(File, PDBGuid);
			}
			catch (CException const &_Error)
			{
				DConErrOut("Failed to extract timestamp: {}\n", _Error);
				continue;
			}

			Database.m_SourceTimes.f_MakeRegion(FileTime + StartMargin, FileTime + EndMargin);
			Database.m_SourceFilesByTime[FileTime][File];
		}

		Database.f_Write(DatabaseFileName);
	}
	else if (Action == "BuildSymbolDatabase")
	{
		CDatabase Database;

		Database.f_Read(DatabaseFileName);

		CStr SourceDirectory = CFile::fs_GetExpandedPath(Params["SourceDirectory"]);

		CStr Wildcard = Params.f_GetValue("Wildcard", "*");

		DConErrOut("Enumerating files\n");
		TCVector<CStr> Files = CFile::fs_FindFiles(fg_Format("{}/{}", SourceDirectory, Wildcard), EFileAttrib_File, true);

		umint iFile = 0;
		umint LastPercent = 0;

		for (auto &File : Files)
		{
			umint Percent = (iFile * 100) / Files.f_GetLen();
			if (Percent != LastPercent)
			{
				LastPercent = Percent;
				DConErrOut("{} %\n", Percent);
			}
			++iFile;
			CStr Extension = CFile::fs_GetExtension(File).f_LowerCase();

			CTime WriteTime;

			CDatabase::CSymbolFile SymbolFile{SourceDirectory, File.f_Extract(SourceDirectory.f_GetLen() + 1)};

			try
			{
				if (Extension == "exe" || Extension == "dll" || Extension == "com")
				{
					CStr PDBGuid;
					WriteTime = f_GetExecutableTimestamp(File, PDBGuid);
					if (!PDBGuid.f_IsEmpty())
						Database.m_PDBTimestamps[PDBGuid] = WriteTime;
				}
				else if (Extension == "zip")
					WriteTime = f_GetZipTimestamp(File);
				else if (Extension == "pdb")
				{
					CStr PDBGuid = CFile::fs_GetFile(CFile::fs_GetPath(File)).f_LowerCase();

					if (PDBGuid.f_IsEmpty())
					{
						DConErrOut("Invalid PDB GUID: {}\n", File);
						continue;
					}

					Database.m_OutstandingPDPFiles[PDBGuid] = SymbolFile;

					continue;
				}
				else
				{
					DConErrOut("Ignored: {}\n", File);
					continue;
				}
			}
			catch (CException const &_Exception)
			{
				DConErrOut("Exception: {}\n", _Exception);
				continue;
			}

			Database.m_SymbolFilesByTime[WriteTime][SymbolFile];
		}

		TCSet<CStr> ToClear;

		for (auto &SymbolFile : Database.m_OutstandingPDPFiles)
		{
			auto &PDBGuid = Database.m_OutstandingPDPFiles.fs_GetKey(SymbolFile);
			auto *pTimestamp = Database.m_PDBTimestamps.f_FindEqual(PDBGuid);
			if (!pTimestamp)
				continue;

			ToClear[PDBGuid];
			Database.m_SymbolFilesByTime[*pTimestamp][SymbolFile];
		}

		for (auto &Guid : ToClear)
			Database.m_OutstandingPDPFiles.f_Remove(Guid);

		for (auto &Outstanding : Database.m_OutstandingPDPFiles)
			DConErrOut("Missing timestamp: {}/{}\n", Outstanding.m_BasePath, Outstanding.m_FileName);

		Database.f_Write(DatabaseFileName);
	}
	else if (Action == "List")
	{
		CDatabase Database;
		Database.f_Read(DatabaseFileName);

		for (auto iRange = Database.m_SourceTimes.f_GetIterator(); iRange; ++iRange)
		{
			CTime const &StartTime = iRange->f_Start();
			CTime const &EndTime = iRange->f_End();

			DConOut("{} -> {}\n", StartTime.f_ToLocal(), EndTime.f_ToLocal());

			TCMap<CStr, CTime> SourceFileNames;
			for (auto iFiles = Database.m_SourceFilesByTime.f_GetIterator_SmallestGreaterThanEqual(StartTime); iFiles && iFiles.f_GetKey() <= EndTime; ++iFiles)
			{
				for (auto &FileName : *iFiles)
					SourceFileNames[FileName] = iFiles.f_GetKey();
			}

			TCMap<CDatabase::CSymbolFile, CTime> SymbolFileNames;
			for (auto iFiles = Database.m_SymbolFilesByTime.f_GetIterator_SmallestGreaterThanEqual(StartTime); iFiles && iFiles.f_GetKey() <= EndTime; ++iFiles)
			{
				for (auto &FileName : *iFiles)
					SymbolFileNames[FileName] = iFiles.f_GetKey();
			}

			DConOut("    Source Files\n");
			for (auto &Time : SourceFileNames)
			{
				auto &FileName = SourceFileNames.fs_GetKey(Time);
				DConOut("        {} - {}\n", Time.f_ToLocal(), FileName);
			}

			DConOut("    Symbol Files\n");
			for (auto &Time : SymbolFileNames)
			{
				auto &FileName = SymbolFileNames.fs_GetKey(Time);
				DConOut("        {} - {}/{}\n", Time.f_ToLocal(), FileName.m_BasePath, FileName.m_FileName);
			}
		}
	}
	else if (Action == "Copy")
	{
		CDatabase Database;
		Database.f_Read(DatabaseFileName);

		CStr DestinationDirectory = Params["DestinationDirectory"];

		for (auto iRange = Database.m_SourceTimes.f_GetIterator(); iRange; ++iRange)
		{
			CTime const &StartTime = iRange->f_Start();
			CTime const &EndTime = iRange->f_End();

			DConOut("{} -> {}\n", StartTime.f_ToLocal(), EndTime.f_ToLocal());

			TCSet<CDatabase::CSymbolFile> SymbolFileNames;
			for (auto iFiles = Database.m_SymbolFilesByTime.f_GetIterator_SmallestGreaterThanEqual(StartTime); iFiles && iFiles.f_GetKey() <= EndTime; ++iFiles)
			{
				for (auto &FileName : *iFiles)
					SymbolFileNames[FileName];
			}

			for (auto &FileName : SymbolFileNames)
			{
				CStr DestinationFile = CFile::fs_AppendPath(DestinationDirectory, FileName.m_FileName);
				if (CFile::fs_FileExists(DestinationFile))
					continue;

				try
				{
					CStr SourceFile = CFile::fs_AppendPath(FileName.m_BasePath, FileName.m_FileName);
					CStr DestPath = CFile::fs_GetPath(DestinationFile);
					CStr TempFileName = DestPath + "/" + fg_FastRandomID();
					CFile::fs_CreateDirectory(DestPath);
					CFile::fs_CopyFile(SourceFile, TempFileName);
					CFile::fs_RenameFile(TempFileName, DestinationFile);

					DConOut("    {} -> {} = {}\n", FileName.m_BasePath, DestinationDirectory, FileName.m_FileName);
				}
				catch (CException const &_Exception)
				{
					DConOut("ERR {} -> {} = {}\n        {}\n", FileName.m_BasePath, DestinationDirectory, FileName.m_FileName, _Exception);
				}
			}
		}
	}
	else if (Action == "Search")
	{
		CDatabase Database;
		Database.f_Read(DatabaseFileName);

		if (_Files.f_GetLen() != 1)
			DError("Required one search term");

		CStr const &SearchTerm = _Files[0];

		for (auto &Files : Database.m_SymbolFilesByTime)
		{
			auto &Time = Database.m_SymbolFilesByTime.fs_GetKey(Files);

			for (auto &File : Files)
			{
				if (File.m_FileName.f_Find(SearchTerm) >= 0)
					DConOut("{}/{}: {}\n", File.m_BasePath, File.m_FileName, Time);
			}
		}
	}
	else
		DError("Unknown action: {}"_f << Action);

	return 0;
}

DMibRuntimeClass(CTool, CTool_SymbolExtractor);
