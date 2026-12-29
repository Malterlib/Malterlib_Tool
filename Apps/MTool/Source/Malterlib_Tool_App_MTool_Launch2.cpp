// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_App_MTool_Main.h"

#include <Mib/Process/VirtualProcessLaunch>

struct CTool_Launch : public CTool
{
	aint f_Run(NContainer::CRegistry &_Params);

private:
	struct CLaunchOptions
	{
		CLaunchOptions();
		CLaunchOptions(CLaunchOptions &&_ToMove);

		CLaunchOptions &operator = (CLaunchOptions &&_ToMove);
		void f_SetTime(bool _bValue);
		void f_SetStats(bool _bValue);
		void f_SetLimitConcurrency(umint _Value);
		void f_SetPerforceParsing(bool _bValue);
		void f_SetSeparateStdErr(bool _bValue);
		void f_SetEchoCommand(bool _bValue);
		void f_SetDelayOutput(bool _bValue);
		void f_SetSandbox(bool _bValue);
		void f_SetSandboxCopyRoot(bool _bValue);
		void f_SetCPUUsage(fp32 _Value);
		void f_SetRedirectStdOut(CStr const &_Value);
		void f_SetAttributeOutput(bool _bValue);
		void f_ApplyDefaults(CLaunchOptions const &_Defaults);

		int m_iLaunch;

		bool m_bTime;
		bool m_bStats;
		bool m_bPerforceParsing;
		bool m_bSeparateStdErr;
		bool m_bDelayOutput;
		bool m_bAttributeOutput;
		bool m_bEchoCommand;

		bool m_bSandbox;
		bool m_bSandboxCopyRoot;
		TCMap<CStr, CStr> m_SandboxRoots;

		fp32 m_CPUUsage;
		umint m_LimitConcurrency;

		CStr m_RedirectStdOut;

		CStr m_Target;
		TCVector<CStr> m_Params;

	private:
		enum EField
		{
			EField_None               = 0
			, EField_Time             = DMibBit(0)
			, EField_PerforceParsing  = DMibBit(1)
			, EField_SeparateStdErr   = DMibBit(2)
			, EField_DelayOutput      = DMibBit(3)
			, EField_Sandbox          = DMibBit(4)
			, EField_SandboxCopyRoot  = DMibBit(5)
			, EField_CPUUsage         = DMibBit(7)
			, EField_AttributeOutput  = DMibBit(8)
			, EField_RedirectStdOut   = DMibBit(9)
			, EField_EchoCommand      = DMibBit(10)
			, EField_Stats            = DMibBit(11)
			, EField_LimitConcurrency = DMibBit(12)
		};

		EField mp_Fields;
	};

	struct CGlobalOptions
	{
		bool m_bVerbose = false;
		CStr m_LockFile;

		CLaunchOptions m_Defaults;
	};

	struct CProcessInfo
	{
		CProcessInfo(CLaunchOptions const &_Options);

		CLaunchOptions const &m_Options;

		CStr m_StdOutBuffer;
		CStr m_StdErrBuffer;
		TCBinaryStreamFile<> m_StdOutRedir;

		zuint32 m_ReturnValue;
		zbool m_bEchoedCommand;
		zbool m_bFinished;

		CProcessLaunchHandler::CLaunchInfo *m_pProcessLaunchInfo;

		CMutual m_SampledMemoryStatsLock;
		NMib::NProcess::CProcessStatistics m_SampledMemoryStats;
	};

	bool fp_ParseBool(CStr const &_Value);
	bool fp_ProcessArg(CStr &_Arg, CLaunchOptions &_CurLaunch, CGlobalOptions &_GlobalObjects, bool &_bInTarget);
	void fp_OutputWholeLines(CStr &_Buffer, EProcessLaunchOutputType _Type, CLaunchOptions const &_Options, bool _bFlush);
	umint fp_DisplayStatsGetMaxLen(NMib::NProcess::CProcessStatistics const &_Stats);
	void fp_DisplayStats(NMib::NProcess::CProcessStatistics const &_Stats, umint _NameLen);
	void fp_UpdateSampledStats(CProcessInfo &_ProcessInfo);
	TCSharedPointer<CProcessInfo> fp_CreateProcess(CLaunchOptions const &_Options, CProcessLaunchHandler &_Handler);
	aint fp_Run(TCVector<CStr> const &_Args);

	CMutual mp_ConOutLock;
};

aint CTool_Launch::f_Run(NContainer::CRegistry &_Params)
{
	TCVector<CStr> Args;

	int iArg = 0;
	CStr Arg;
	while ((Arg = _Params.f_GetValue(CStr::fs_ToStr(iArg), "012301231023Error")) != "012301231023Error")
	{
		Args.f_Insert(Arg);
		++iArg;
	}

	return fp_Run(Args);
}

CTool_Launch::CLaunchOptions::CLaunchOptions()
	: mp_Fields(EField_None)
	, m_iLaunch(0)
	, m_bTime(false)
	, m_bStats(false)
	, m_LimitConcurrency(false)
	, m_bPerforceParsing(false)
	, m_bSeparateStdErr(false)
	, m_bEchoCommand(false)
	, m_bDelayOutput(false)
	, m_bAttributeOutput(false)
	, m_bSandbox(false)
	, m_bSandboxCopyRoot(false)
	, m_CPUUsage(0.0f)
{
}

CTool_Launch::CLaunchOptions::CLaunchOptions(CLaunchOptions &&_ToMove)
	: mp_Fields(_ToMove.mp_Fields)
	, m_iLaunch(_ToMove.m_iLaunch)
	, m_bTime(_ToMove.m_bTime)
	, m_bStats(_ToMove.m_bStats)
	, m_LimitConcurrency(_ToMove.m_LimitConcurrency)
	, m_bPerforceParsing(_ToMove.m_bPerforceParsing)
	, m_bSeparateStdErr(_ToMove.m_bSeparateStdErr)
	, m_bEchoCommand(_ToMove.m_bEchoCommand)
	, m_bDelayOutput(_ToMove.m_bDelayOutput)
	, m_bAttributeOutput(_ToMove.m_bAttributeOutput)
	, m_bSandbox(_ToMove.m_bSandbox)
	, m_bSandboxCopyRoot(_ToMove.m_bSandboxCopyRoot)
	, m_SandboxRoots(fg_Move(_ToMove.m_SandboxRoots))
	, m_CPUUsage(_ToMove.m_CPUUsage)
	, m_RedirectStdOut(fg_Move(_ToMove.m_RedirectStdOut))
	, m_Target(fg_Move(_ToMove.m_Target))
	, m_Params(fg_Move(_ToMove.m_Params))
{
	_ToMove = CLaunchOptions();
}

CTool_Launch::CLaunchOptions &CTool_Launch::CLaunchOptions::operator = (CLaunchOptions &&_ToMove)
{
	mp_Fields = _ToMove.mp_Fields;
	m_iLaunch = _ToMove.m_iLaunch;
	m_bTime = _ToMove.m_bTime;
	m_bStats = _ToMove.m_bStats;
	m_LimitConcurrency = _ToMove.m_LimitConcurrency;
	m_bPerforceParsing = _ToMove.m_bPerforceParsing;
	m_bSeparateStdErr = _ToMove.m_bSeparateStdErr;
	m_bEchoCommand = _ToMove.m_bEchoCommand;
	m_bDelayOutput = _ToMove.m_bDelayOutput;
	m_bAttributeOutput = _ToMove.m_bAttributeOutput;
	m_bSandbox = _ToMove.m_bSandbox;
	m_bSandboxCopyRoot = _ToMove.m_bSandboxCopyRoot;
	m_SandboxRoots = fg_Move(_ToMove.m_SandboxRoots);
	m_CPUUsage = _ToMove.m_CPUUsage;
	m_RedirectStdOut = fg_Move(_ToMove.m_RedirectStdOut);
	m_Target = fg_Move(_ToMove.m_Target);
	m_Params = fg_Move(_ToMove.m_Params);
	return *this;
}

void CTool_Launch::CLaunchOptions::f_SetTime(bool _bValue)
{
	mp_Fields |= EField_Time;
	m_bTime = _bValue;
}

void CTool_Launch::CLaunchOptions::f_SetStats(bool _bValue)
{
	mp_Fields |= EField_Stats;
	m_bStats = _bValue;
}

void CTool_Launch::CLaunchOptions::f_SetLimitConcurrency(umint _Value)
{
	mp_Fields |= EField_LimitConcurrency;
	m_LimitConcurrency = _Value;
}

void CTool_Launch::CLaunchOptions::f_SetPerforceParsing(bool _bValue)
{
	mp_Fields |= EField_PerforceParsing;
	m_bPerforceParsing = _bValue;
}

void CTool_Launch::CLaunchOptions::f_SetSeparateStdErr(bool _bValue)
{
	mp_Fields |= EField_SeparateStdErr;
	m_bSeparateStdErr = _bValue;
}

void CTool_Launch::CLaunchOptions::f_SetEchoCommand(bool _bValue)
{
	mp_Fields |= EField_EchoCommand;
	m_bEchoCommand = _bValue;
}

void CTool_Launch::CLaunchOptions::f_SetDelayOutput(bool _bValue)
{
	mp_Fields |= EField_DelayOutput;
	m_bDelayOutput = _bValue;
}

void CTool_Launch::CLaunchOptions::f_SetSandbox(bool _bValue)
{
	mp_Fields |= EField_Sandbox;
	m_bSandbox = _bValue;
}

void CTool_Launch::CLaunchOptions::f_SetSandboxCopyRoot(bool _bValue)
{
	mp_Fields |= EField_SandboxCopyRoot;
	m_bSandboxCopyRoot = _bValue;
}

void CTool_Launch::CLaunchOptions::f_SetCPUUsage(fp32 _Value)
{
	mp_Fields |= EField_CPUUsage;
	m_CPUUsage = _Value;
}

void CTool_Launch::CLaunchOptions::f_SetRedirectStdOut(CStr const &_Value)
{
	mp_Fields |= EField_RedirectStdOut;
	m_RedirectStdOut = _Value;
}

void CTool_Launch::CLaunchOptions::f_SetAttributeOutput(bool _bValue)
{
	mp_Fields |= EField_AttributeOutput;
	m_bAttributeOutput = _bValue;
}

void CTool_Launch::CLaunchOptions::f_ApplyDefaults(CLaunchOptions const &_Defaults)
{
	EField DefFields = _Defaults.mp_Fields;

#define DApplyField(d_FieldName, d_VarName) \
	if (!(mp_Fields & EField_##d_FieldName) && (DefFields & EField_##d_FieldName)) \
		d_VarName = _Defaults. d_VarName;

	DApplyField(Time, m_bTime);
	DApplyField(Stats, m_bStats);
	DApplyField(LimitConcurrency, m_LimitConcurrency);
	DApplyField(PerforceParsing, m_bPerforceParsing);
	DApplyField(SeparateStdErr, m_bSeparateStdErr);
	DApplyField(EchoCommand, m_bEchoCommand);
	DApplyField(DelayOutput, m_bDelayOutput);
	DApplyField(Sandbox, m_bSandbox);
	DApplyField(SandboxCopyRoot, m_bSandboxCopyRoot);
	DApplyField(CPUUsage, m_CPUUsage);
	DApplyField(RedirectStdOut, m_RedirectStdOut);
	DApplyField(AttributeOutput, m_bAttributeOutput);

	if (m_SandboxRoots.f_IsEmpty())
		m_SandboxRoots = _Defaults.m_SandboxRoots;

#undef DApplyField
}

CTool_Launch::CProcessInfo::CProcessInfo(CLaunchOptions const &_Options)
	: m_Options(_Options)
	, m_pProcessLaunchInfo(nullptr)
{
}

bool CTool_Launch::fp_ParseBool(CStr const &_Value)
{
	return _Value.f_CmpNoCase("Yes") == 0;
}

bool CTool_Launch::fp_ProcessArg(CStr &_Arg, CLaunchOptions &_CurLaunch, CGlobalOptions &_GlobalObjects, bool &_bInTarget)
{
	if (_Arg.f_StartsWith("("))
	{
		_Arg = _Arg.f_Extract(1).f_Trim();
		_bInTarget = true;
		return true;
	}

	int iEqual = _Arg.f_Find("=");
	CStr Key, Value;

	if (iEqual == -1)
	{
		Key = _Arg;
		Value = "Yes";
	}
	else
	{
		Key = _Arg.f_Extract(0, iEqual);
		Value = _Arg.f_Extract(iEqual + 1);
	}

	CLaunchOptions *pOptions = &_CurLaunch;

	if (Key.f_StartsWith("+"))
	{
		pOptions = &_GlobalObjects.m_Defaults;
		Key = Key.f_Extract(1);
	}

	// Global
	if (Key.f_CmpNoCase("Verbose") == 0)
		_GlobalObjects.m_bVerbose = fp_ParseBool(Value);
	else if (Key.f_CmpNoCase("LockFile") == 0)
		_GlobalObjects.m_LockFile = Value;
	// Launch Specific
	else if (Key.f_CmpNoCase("RedirectStdOut") == 0)
	{
		pOptions->f_SetRedirectStdOut(Value);
		pOptions->f_SetSeparateStdErr(true);
	}
	else if (Key.f_CmpNoCase("Time") == 0)
		pOptions->f_SetTime(fp_ParseBool(Value));
	else if (Key.f_CmpNoCase("Stats") == 0)
		pOptions->f_SetStats(fp_ParseBool(Value));
	else if (Key.f_CmpNoCase("LimitConcurrency") == 0)
	{
		umint nLimit = 1;
		if (Value.f_IsEmpty() || Value == "Yes")
			nLimit = NSys::fg_Thread_GetVirtualCores();
		else
			nLimit = Value.f_ToInt(umint(1));
		pOptions->f_SetLimitConcurrency(nLimit);
	}
	else if (Key.f_CmpNoCase("P4") == 0)
		pOptions->f_SetPerforceParsing(fp_ParseBool(Value));
	else if (Key.f_CmpNoCase("SepStdError") == 0)
		pOptions->f_SetSeparateStdErr(fp_ParseBool(Value));
	else if (Key.f_CmpNoCase("EchoCommand") == 0)
		pOptions->f_SetEchoCommand(fp_ParseBool(Value));
	else if (Key.f_CmpNoCase("Delay") == 0)
		pOptions->f_SetDelayOutput(fp_ParseBool(Value));
	else if (Key.f_CmpNoCase("AttribOutput") == 0)
		pOptions->f_SetAttributeOutput(fp_ParseBool(Value));
	else if (Key.f_CmpNoCase("Sandbox") == 0)
		pOptions->f_SetSandbox(fp_ParseBool(Value));
	else if (Key.f_CmpNoCase("CopyRoot") == 0)
		pOptions->f_SetSandboxCopyRoot(fp_ParseBool(Value));
	else if (Key.f_StartsWith("Root"))
	{
		CStr Target = fg_GetStrSep(Value, "=");
		CStr Source = fg_GetStrSep(Value, "=");

		pOptions->m_SandboxRoots[Target] = Source;
	}
	else if (Key.f_CmpNoCase("CPUUsage") == 0)
		pOptions->f_SetCPUUsage(Value.f_ToFloat<fp32>(0.0f));
	else
		return false;

	return true;
}

void CTool_Launch::fp_OutputWholeLines(CStr &_Buffer, EProcessLaunchOutputType _Type, CLaunchOptions const &_Options, bool _bFlush)
{
	auto &Buffer = _Buffer;

	CStr LinePrefix;
	if (_Options.m_bAttributeOutput)
		LinePrefix = CStr::CFormat("{}> ") << _Options.m_iLaunch;

	CStr ToSend;

	ch8 const *pLineStart = Buffer;
	ch8 const *pLineEnd = pLineStart;

	bool bPerforceParsing = _Options.m_bPerforceParsing;

	while (*pLineStart)
	{
		ch8 const *pLineEnd2 = pLineStart;
		fg_ParseToEndOfLine(pLineEnd2);
		if (!fg_ParseEndOfLine(pLineEnd2))
			break;

		pLineEnd = pLineEnd2;

		if (_Type == EProcessLaunchOutputType_StdOut && bPerforceParsing && (fg_StrStartsWith(pLineStart, "info") || fg_StrStartsWith(pLineStart, "exit")))
		{
			// Supress
		}
		else
		{
			ToSend += LinePrefix;
			ToSend += CStr(pLineStart, pLineEnd - pLineStart);
		}

		pLineStart = pLineEnd;
	}

	Buffer = Buffer.f_Extract(pLineEnd - (ch8 const *)Buffer);

	if (_bFlush)
	{
		ToSend += Buffer;
		Buffer.f_Clear();
	}

	if (!ToSend.f_IsEmpty())
	{
		if (_Type == EProcessLaunchOutputType_StdErr)
			DConErrOutRaw(ToSend);
		else
			DConOutRaw(ToSend);
	}
}

umint CTool_Launch::fp_DisplayStatsGetMaxLen(NMib::NProcess::CProcessStatistics const &_Stats)
{
	umint Len = 0;
	for (auto iStatistic = _Stats.m_Statistics.f_GetIterator(); iStatistic; ++iStatistic)
		Len = fg_Max(Len, umint(iStatistic.f_GetKey().f_GetLen()));

	return Len;
}

void CTool_Launch::fp_DisplayStats(NMib::NProcess::CProcessStatistics const &_Stats, umint _NameLen)
{
	for (auto iStatistic = _Stats.m_Statistics.f_GetIterator(); iStatistic; ++iStatistic)
	{
		fp64 Value = iStatistic->m_Value;
		NMib::NStr::CStr Name = iStatistic.f_GetKey();
		CStr Unit;
		switch (iStatistic->m_Unit)
		{
		case NMib::NProcess::EProcessStatUnit_GeneralNumber:
			{
				if (!iStatistic->m_CustomUnit.f_IsEmpty())
					Unit = iStatistic->m_CustomUnit;
			}
			break;
		case NMib::NProcess::EProcessStatUnit_Bytes:
			{
				if (iStatistic->m_IdealScale == fp64(1024 * 1024 * 1024))
				{
					Value /= iStatistic->m_IdealScale;
					Unit = "GiB";
				}
				else if (iStatistic->m_IdealScale == fp64(1024 * 1024))
				{
					Value /= iStatistic->m_IdealScale;
					Unit = "MiB";
				}
				else if (iStatistic->m_IdealScale == fp64(1024))
				{
					Value /= iStatistic->m_IdealScale;
					Unit = "KiB";
				}
				else
					Unit = "Bytes";
			}
			break;
		case NMib::NProcess::EProcessStatUnit_Cycles:
			{
				Unit = "Cycles";
			}
			break;
		case NMib::NProcess::EProcessStatUnit_Seconds:
			{
				if (iStatistic->m_IdealScale == fp64(0.000000001))
				{
					Value /= iStatistic->m_IdealScale;
					Unit = "ns";
				}
				else if (iStatistic->m_IdealScale == fp64(0.000001))
				{
					Value /= iStatistic->m_IdealScale;
					Unit = "µs";
				}
				else if (iStatistic->m_IdealScale == fp64(0.001))
				{
					Value /= iStatistic->m_IdealScale;
					Unit = "ms";
				}
				else
					Unit = "s";
			}
			break;
		case NMib::NProcess::EProcessStatUnit_Fraction:
			{
				Value *= 100.0;
				Unit = "%";
			}
			break;
		default: DMibNeverGetHere(iStatistic->m_Unit); break;
		}
		DConOut("{a-,sj*} = {fe2} {}{\n}", Name, _NameLen, Value, Unit);
	}
}

void CTool_Launch::fp_UpdateSampledStats(CProcessInfo &_ProcessInfo)
{
	// The launch thread reads the samples when the process exits, and waits here for one being taken. Reading the memory
	// counters of a large process is slow, so this is not the console lock that the output of every launch needs.
	DLock(_ProcessInfo.m_SampledMemoryStatsLock);

	auto ThisStat = _ProcessInfo.m_pProcessLaunchInfo->f_GetProcessLaunch()->f_GetMemoryStatistics();
	for (auto iStat = ThisStat.m_Statistics.f_GetIterator(); iStat; ++iStat)
	{
		auto Mapped = _ProcessInfo.m_SampledMemoryStats.m_Statistics("(Sampled Max) " + iStat.f_GetKey(), *iStat);
		if (!Mapped.f_WasCreated())
		{
			if (iStat->m_Value > (*Mapped).m_Value)
				(*Mapped).m_Value = iStat->m_Value;
		}
	}
}

TCSharedPointer<CTool_Launch::CProcessInfo> CTool_Launch::fp_CreateProcess(CLaunchOptions const &_Options, CProcessLaunchHandler &_Handler)
{
	TCSharedPointer<CProcessInfo> pProc = fg_Construct(_Options);

	if (!_Options.m_RedirectStdOut.f_IsEmpty())
		pProc->m_StdOutRedir.f_Open(_Options.m_RedirectStdOut, EFileOpen_Write | EFileOpen_ShareAll);

	CStr Params = CProcessLaunchParams::fs_GetParams(_Options.m_Params);

	auto fEchoCommand = [pProc, Params]
		{
			CLaunchOptions const &Options = pProc->m_Options;
			if (Options.m_bEchoCommand && !pProc->m_bEchoedCommand)
			{
				pProc->m_bEchoedCommand = true;
				DConOut("\n<-------------------\n{} {}\n\n", Options.m_Target, Params);
			}
		}
	;

	CProcessLaunchParams LaunchParams = CProcessLaunchParams::fs_LaunchExecutableRawParams
		(
			_Options.m_Target
			, Params
			, CFile::fs_GetCurrentDirectory()
			, [this, pProc, fEchoCommand](CProcessLaunchStateChangeVariant const &_StateChange, fp64 _TimeSinceLaunch)
			{
				CLaunchOptions const &Options = pProc->m_Options;

				if (_StateChange.f_GetTypeID() == EProcessLaunchState_LaunchFailed)
				{
					DLock(mp_ConOutLock);
					DConOut("error: Failed to launch #{} {}: {}", Options.m_iLaunch, Options.m_Target, _StateChange.f_Get<EProcessLaunchState_LaunchFailed>());
					pProc->m_ReturnValue = 255u;
				}
				else if (_StateChange.f_GetTypeID() == EProcessLaunchState_Exited)
				{
					NMib::NProcess::CProcessStatistics SampledMemoryStats;
					if (Options.m_bStats)
					{
						DLock(pProc->m_SampledMemoryStatsLock);
						SampledMemoryStats = pProc->m_SampledMemoryStats;
					}

					DLock(mp_ConOutLock);

					fEchoCommand();
					fp_OutputWholeLines(pProc->m_StdOutBuffer, EProcessLaunchOutputType_StdOut, Options, true);
					fp_OutputWholeLines(pProc->m_StdErrBuffer, EProcessLaunchOutputType_StdErr, Options, true);

					if (Options.m_bTime)
						DConOut("Launch #{} {} took {} seconds to run." DNewLine, Options.m_iLaunch, Options.m_Target, _TimeSinceLaunch);

					if (Options.m_bStats)
					{
						NMib::NProcess::CProcessStatistics MemoryStats = pProc->m_pProcessLaunchInfo->f_GetProcessLaunch()->f_GetOverallMemoryStatistics();
						NMib::NProcess::CProcessStatistics ExecutionStats = pProc->m_pProcessLaunchInfo->f_GetProcessLaunch()->f_GetOverallExecutionStatistics();

						umint MaxLen = 0;
						MaxLen = fg_Max(fp_DisplayStatsGetMaxLen(MemoryStats), MaxLen);
						MaxLen = fg_Max(fp_DisplayStatsGetMaxLen(ExecutionStats), MaxLen);
						MaxLen = fg_Max(fp_DisplayStatsGetMaxLen(SampledMemoryStats), MaxLen);

						fp_DisplayStats(MemoryStats, MaxLen);
						fp_DisplayStats(ExecutionStats, MaxLen);
						fp_DisplayStats(SampledMemoryStats, MaxLen);
					}

					uint32 ThisValue = _StateChange.f_Get<EProcessLaunchState_Exited>();
					if (ThisValue != 0)
						DConOut("error: Launch #{} {} exited with {}" DNewLine, Options.m_iLaunch, Options.m_Target, ThisValue);
					pProc->m_ReturnValue = ThisValue;
					if (Options.m_bEchoCommand)
					{
						pProc->m_bEchoedCommand = true;
						DConOut("\n------------------->\n", 0);
					}
				}
			}
		)
	;

	LaunchParams.m_fOnOutput = [this, pProc, fEchoCommand](EProcessLaunchOutputType _OutputType, CStr const &_Output)
		{
			CLaunchOptions const &Options = pProc->m_Options;

			switch (_OutputType)
			{
			case EProcessLaunchOutputType_GeneralError:
			case EProcessLaunchOutputType_StdErr:
			case EProcessLaunchOutputType_TerminateMessage:
				{
					pProc->m_StdErrBuffer += _Output;
					DLock(mp_ConOutLock);
					fp_OutputWholeLines(pProc->m_StdErrBuffer, EProcessLaunchOutputType_StdErr, Options, false);
				}
				break;
			case EProcessLaunchOutputType_StdOut:
				{
					if (pProc->m_StdOutRedir.m_File.f_IsValid())
					{
						if (pProc->m_StdOutRedir.f_GetPosition() == 0)
						{
							CByteVector Vector;
							CFile::fs_WriteStringToVector(Vector, _Output, true);
							pProc->m_StdOutRedir.f_FeedBytes(Vector.f_GetArray(), Vector.f_GetLen());
						}
						else
						{
							CStr Temp = _Output;
							pProc->m_StdOutRedir.f_FeedBytes(Temp.f_GetStr(), Temp.f_GetLen());
						}
					}
					else
					{
						pProc->m_StdOutBuffer += _Output;
						DLock(mp_ConOutLock);
						fEchoCommand();
						fp_OutputWholeLines(pProc->m_StdOutBuffer, EProcessLaunchOutputType_StdOut, Options, false);
					}
				}
				break;
			case EProcessLaunchOutputType_Max: DMibNeverGetHere; break;
			}
		}
	;

	LaunchParams.m_bSeparateStdErr = _Options.m_bSeparateStdErr;

	LaunchParams.m_bSandboxed = _Options.m_bSandbox;
	LaunchParams.m_bCopyRootToSandbox = _Options.m_bSandboxCopyRoot;
	LaunchParams.m_SandboxRoots = _Options.m_SandboxRoots;

	LaunchParams.m_bShowLaunched = false;
	LaunchParams.m_bAllowExecutableLocate = true;
	LaunchParams.m_CPUUsage = _Options.m_CPUUsage;

	pProc->m_pProcessLaunchInfo = _Handler.f_AddLaunch(LaunchParams, _Options.m_bDelayOutput);

	return pProc;
}

aint CTool_Launch::fp_Run(TCVector<CStr> const &_Args)
{
	CGlobalOptions GlobalOptions;
	TCVector<CLaunchOptions> LaunchOptions;

	// Parse Args
	{
		CLaunchOptions CurLaunch;

		bool bInTarget = false;
		int iLaunch = 0;

		for (auto iArg = _Args.f_GetIterator(); iArg; ++iArg)
		{
			bool bSubmitCurTarget = false;

			if (bInTarget)
			{
				CStr Value = *iArg;

				umint nChars = Value.f_GetLen();
				if (Value.f_GetAt(nChars - 1) == ')')
				{
					Value = Value.f_Extract(0, nChars - 1);
					bSubmitCurTarget = true;
				}

				if (!Value.f_IsEmpty())
				{
					if (CurLaunch.m_Target.f_IsEmpty())
						CurLaunch.m_Target = Value;
					else
						CurLaunch.m_Params.f_Insert(Value);
				}
			}
			else
			{
				CStr Arg = *iArg;

				if (!fp_ProcessArg(Arg, CurLaunch, GlobalOptions, bInTarget))
					DError(CStr::CFormat("Unknown argument: \"{}\"" DNewLine) << Arg);

				if (bInTarget)
				{
					CurLaunch.m_Target = Arg; // This may be empty here if there is a space after the (, but that is OK!
					if (!CurLaunch.m_Target.f_IsEmpty())
					{
						umint nChars = CurLaunch.m_Target.f_GetLen();
						if (CurLaunch.m_Target.f_GetAt(nChars - 1) == ')')
						{
							CurLaunch.m_Target = CurLaunch.m_Target.f_Extract(0, nChars - 1);
							bSubmitCurTarget = true;
						}
					}
				}
			}

			if (bSubmitCurTarget)
			{
				CurLaunch.m_iLaunch = iLaunch;
				++iLaunch;
				LaunchOptions.f_Insert(fg_Move(CurLaunch));

				CurLaunch = CLaunchOptions();
				bSubmitCurTarget = false;
				bInTarget = false;
			}
		}
	}

	// Apply Defaults
	{
		for (auto iLaunchOption = LaunchOptions.f_GetIterator(); iLaunchOption; ++iLaunchOption)
			iLaunchOption->f_ApplyDefaults(GlobalOptions.m_Defaults);
	}

	bool bOneHasStats = GlobalOptions.m_Defaults.m_bStats;
	{
		for (auto iLaunchOption = LaunchOptions.f_GetIterator(); !bOneHasStats && iLaunchOption; ++iLaunchOption)
		{
			if (iLaunchOption->m_bStats)
				bOneHasStats = true;
		}
	}

	// Dump:
	if (GlobalOptions.m_bVerbose)
	{
		DConOutRaw("Global Options:" DNewLine);
		DConOut("\tVerbose: {}" DNewLine, (GlobalOptions.m_bVerbose ? "Yes" : "No"));
		DConOut("\tLockFile: {}" DNewLine, GlobalOptions.m_LockFile);

		auto fDumpOptions = [](CLaunchOptions const &_CurLaunch)
			{
				DConOut("\tTarget: {}" DNewLine, _CurLaunch.m_Target);

				int iParam = 0;
				for (auto iLaunchParam = _CurLaunch.m_Params.f_GetIterator(); iLaunchParam; ++iLaunchParam)
				{
					DConOut("\tParam {}: {}" DNewLine, iParam, *iLaunchParam);
					++iParam;
				}

				DConOut("\tRedirectStdOut: {}" DNewLine, _CurLaunch.m_RedirectStdOut);
				DConOut("\tTimed? {}" DNewLine, (_CurLaunch.m_bTime ? "Yes" : "No"));
				DConOut("\tStats? {}" DNewLine, (_CurLaunch.m_bStats ? "Yes" : "No"));
				DConOut("\tLimitConcurrency: {}" DNewLine, _CurLaunch.m_LimitConcurrency);
				DConOut("\tPerforce Parsing? {}" DNewLine, (_CurLaunch.m_bPerforceParsing ? "Yes" : "No"));
				DConOut("\tSeparate StdErr? {}" DNewLine, (_CurLaunch.m_bSeparateStdErr ? "Yes" : "No"));
				DConOut("\tEcho command? {}" DNewLine, (_CurLaunch.m_bEchoCommand ? "Yes" : "No"));
				DConOut("\tDelay Output? {}" DNewLine, (_CurLaunch.m_bDelayOutput ? "Yes" : "No"));
				DConOut("\tSandbox? {}" DNewLine, (_CurLaunch.m_bSandbox ? "Yes" : "No"));
				if (_CurLaunch.m_bSandbox)
				{
					DConOut("\t\tCopyRoot? {}" DNewLine, (_CurLaunch.m_bSandboxCopyRoot ? "Yes" : "No"));
					for (auto iSandboxRoot = _CurLaunch.m_SandboxRoots.f_GetIterator(); iSandboxRoot; ++iSandboxRoot)
						DConOut("\t\tRoot {} = {}" DNewLine, iSandboxRoot.f_GetKey(), *iSandboxRoot);
				}
				DConOut("\tCPUUsage: {}" DNewLine, _CurLaunch.m_CPUUsage);
			}
		;

		int iLaunch = 0;
		for (auto iLaunchOption = LaunchOptions.f_GetIterator(); iLaunchOption; ++iLaunchOption)
		{
			CLaunchOptions const &CurLaunch = *iLaunchOption;

			DConOut("Launch {}:" DNewLine, iLaunch);
			fDumpOptions(CurLaunch);

			++iLaunch;
		}
	}

	// Launch
	TCVector<TCSharedPointer<CProcessInfo>> ProcessInfos; // Does not really need to be shared any more.
	{
		NFile::CLockFile LockFile(GlobalOptions.m_LockFile);

		// Use lockfile if set
		if (!GlobalOptions.m_LockFile.f_IsEmpty())
		{
			NFile::CLockFile::ELockResult Result;

			Result = LockFile.f_Lock(-1);

			if (Result != NFile::CLockFile::ELockResult_Locked)
				DError(CStr::CFormat("Failed to lock lockfile. Check that permission are correct: {}") << GlobalOptions.m_LockFile);
		}

		CProcessLaunchHandler LaunchHandler;

		ProcessInfos.f_SetLen(LaunchOptions.f_GetLen());

		umint nLaunchProcesses = 0;
		umint nMaxLaunchProcesses = TCLimitsInt<umint>::mc_Max;
		if (GlobalOptions.m_Defaults.m_LimitConcurrency)
			nMaxLaunchProcesses = GlobalOptions.m_Defaults.m_LimitConcurrency;

		TCLinkedList<TCFunction<void ()>> ToLaunchQueue;

		int iLaunch = 0;
		for (auto iLaunchOption = LaunchOptions.f_GetIterator(); iLaunchOption; ++iLaunchOption)
		{
			auto pLaunchOptions = &*iLaunchOption;
			ToLaunchQueue.f_Insert
				(
					[&, iLaunch, pLaunchOptions]
					{
						ProcessInfos[iLaunch] = fp_CreateProcess(*pLaunchOptions, LaunchHandler);
					}
				)
			;
			++iLaunch;
		}

		auto fLaunchOutstanding = [&]
			{
				while (nLaunchProcesses < nMaxLaunchProcesses && !ToLaunchQueue.f_IsEmpty())
				{
					++nLaunchProcesses;
					ToLaunchQueue.f_Pop()();
				}
			}
		;

		fLaunchOutstanding();

		if (bOneHasStats || GlobalOptions.m_Defaults.m_LimitConcurrency)
		{
			while (!ToLaunchQueue.f_IsEmpty() || LaunchHandler.f_GetFirstNotDone())
			{
				for (auto iProcessInfo = ProcessInfos.f_GetIterator(); iProcessInfo; ++iProcessInfo)
				{
					if (!*iProcessInfo)
						continue; // Not launched yet

					auto &ProcessInfo = **iProcessInfo;

					if (!ProcessInfo.m_bFinished && !ProcessInfo.m_pProcessLaunchInfo->f_GetProcessLaunch()->f_IsRunning())
					{
						ProcessInfo.m_bFinished = true;
						--nLaunchProcesses; // Allow another process to launch
					}

					if (ProcessInfo.m_Options.m_bStats)
						fp_UpdateSampledStats(*(*iProcessInfo));
				}
				fLaunchOutstanding();
				LaunchHandler.f_WaitForChange(0.010f);
			}
		}
		else
			LaunchHandler.f_BlockOnExit();

		if (LockFile.f_HasLock())
			LockFile.f_Unlock();
	}

	// Return
	uint32 ReturnValue = 0;
	{
		for (auto iProcessInfo = ProcessInfos.f_GetIterator(); iProcessInfo; ++iProcessInfo)
			ReturnValue = fg_Max(ReturnValue, (*iProcessInfo)->m_ReturnValue);
	}
	return ReturnValue;
}

DMibRuntimeClass(CTool, CTool_Launch);
