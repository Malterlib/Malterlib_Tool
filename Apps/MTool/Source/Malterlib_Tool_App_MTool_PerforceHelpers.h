// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Process/StdIn>
#include <Mib/Storage/LazyInit>

bool fg_Confirm(CStr const &_Text);
CStr fg_AskUser(TCLazyInit<CBlockingStdInReader> &_StdIn, CStr const &_Text, CStr const &_NoAnswerHint = {});
TCUniquePointer<CPerforceClientThrow> fg_PerforceConnect(CStr const &_Workspace = {});
CPerforceClient::CConnectionInfo fg_PerforceWorkspaceConnection(CPerforceClientThrow &_Client, CStr const &_Workspace);
CStr fg_PerforceResolveSafe(CPerforceClientThrow &_Client, CStr const &_File, uint32 _Changelist);
