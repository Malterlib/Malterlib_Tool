// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_TestHelpers.h"

namespace NMib::NTool
{
	using namespace NTestHelpers;

	struct CDeleteRecursiveParallel_Tests : CTest
	{
		void f_DoTests();
	};

	void CDeleteRecursiveParallel_Tests::f_DoTests()
	{
#ifndef DPlatformFamily_Windows
		// A tree can contain links to protected files outside it, and a destination can be such a link
		DMibTestSuite("Keeps Link Targets Protected") -> TCFuture<void>
		{
			CRepositoryFixture Repo;
			co_await Repo.f_Init();

			CStr Outside = Repo.m_Root / "Outside";
			CStr Tree = Repo.m_Root / "Tree";
			CStr DestinationLink = Repo.m_Root / "DestinationLink";
			CFile::fs_CreateDirectory(Tree / "Directory");
			CFile::fs_WriteStringToFile(Tree / "Directory/File.txt", "file\n", false);
			CFile::fs_WriteStringToFile(Outside, "outside\n", false);

			// Removes the owner write permission on Linux and sets the immutable flag on macOS, which the removal of the test root needs cleared
			CFile::fs_MakeFileWritable(Outside, false);
			auto Cleanup = g_OnScopeExit / [&]
				{
					CFile::fs_MakeFileWritable(Outside);
				}
			;
			EFileAttrib OutsideAttributes = CFile::fs_GetAttributes(Outside);

			CFile::fs_CreateSymbolicLink(Outside, Tree / "Link", EFileAttrib_File, ESymbolicLinkFlag_None);
			CFile::fs_CreateSymbolicLink(Outside, Tree / "Directory/Link", EFileAttrib_File, ESymbolicLinkFlag_None);
			CFile::fs_CreateSymbolicLink(Outside, DestinationLink, EFileAttrib_File, ESymbolicLinkFlag_None);

			auto Result = co_await Repo.f_Tool({"DeleteRecursiveParallel", Tree, DestinationLink});

			DMibExpect(Result.m_ExitCode, ==, 0);
			DMibExpectFalse(CFile::fs_FileExists(Tree));
			DMibExpectFalse(CFile::fs_FileExists(DestinationLink));
			DMibAssertTrue(CFile::fs_FileExists(Outside, EFileAttrib_File));
			DMibExpect(CFile::fs_ReadStringFromFile(Outside, true), ==, "outside\n");
			DMibExpect(CFile::fs_GetAttributes(Outside), ==, OutsideAttributes);

			co_return {};
		};
#endif
	}

	DMibTestRegister(CDeleteRecursiveParallel_Tests, Malterlib::Tool);
}
