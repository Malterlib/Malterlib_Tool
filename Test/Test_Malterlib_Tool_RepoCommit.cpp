// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_TestHelpers.h"

namespace NMib::NTool
{
	using namespace NTestHelpers;

	struct CRepoCommit_Tests : CTest
	{
		void f_DoTests();
	};

	void CRepoCommit_Tests::f_DoTests()
	{
		DMibTestSuite("RepoCommit") -> TCFuture<void>
		{
			CRepositoryFixture Repo;
			co_await Repo.f_Init();

			CCheckoutFixture Checkout(Repo);
			co_await Checkout.f_Init({"A"});
			co_await Checkout.f_MibSucceeds({"update-repos"});
			co_await Checkout.f_MibSucceeds({"repo-commit"});
			co_await Repo.f_Git({"push", "-q", "origin", "main"});

			CStr RepoA = Checkout.f_Repository("A");

			DMibTestCategory("LongMessage") -> TCFuture<void>
			{
				// Together the subjects are longer than a command line can be on Windows, 32767 characters
				constexpr umint c_nCommits = 5;
				constexpr umint c_SubjectLength = 8000;

				TCVector<CStr> Subjects;
				for (umint iCommit = 0; iCommit < c_nCommits; ++iCommit)
				{
					CStr Subject = "Long{}-"_f << iCommit;
					while (Subject.f_GetLen() < c_SubjectLength)
						Subject += "x";

					CStr Name = "Long{}"_f << iCommit;
					CFile::fs_WriteStringToFile(RepoA / (Name + ".txt"), Name + "\n", false);
					co_await Checkout.f_GitIn(RepoA, {"add", "-A"});
					co_await Checkout.f_GitIn(RepoA, {"-c", "core.hooksPath=" + (Repo.m_Root / "no-hooks"), "commit", "-qm", Subject});

					Subjects.f_Insert(fg_Move(Subject));
				}

				auto fExpectSubjects = [&](CStr const &_Message)
					{
						DMibExpect(_Message.f_GetLen(), >, c_nCommits * c_SubjectLength);
						for (umint iCommit = 0; iCommit < c_nCommits; ++iCommit)
						{
							DMibTestPath("{}"_f << iCommit);
							DMibExpectTrue(_Message.f_Find(Subjects[iCommit]) >= 0);
						}
					}
				;

				// A new commit on top of the pushed root
				{
					DMibTestPath("New");
					co_await Checkout.f_MibSucceeds({"repo-commit"});
					fExpectSubjects(co_await Checkout.f_GitIn(Repo.m_Path, {"log", "-1", "--format=%B"}));
				}

				// The commit of the first run isn't pushed, so the second rewrites it, with the commits of both runs
				{
					DMibTestPath("Rewritten");
					co_await Checkout.f_CommitIn(RepoA, "Short");
					co_await Checkout.f_MibSucceeds({"repo-commit"});

					CStr nAboveOrigin = co_await Checkout.f_GitIn(Repo.m_Path, {"rev-list", "--count", "origin/main..HEAD"});
					DMibExpect(nAboveOrigin, ==, "1");

					CStr Message = co_await Checkout.f_GitIn(Repo.m_Path, {"log", "-1", "--format=%B"});
					fExpectSubjects(Message);
					DMibExpectTrue(Message.f_Find("Short") >= 0);
				}

				co_return {};
			};

			co_return {};
		};
	}

	DMibTestRegister(CRepoCommit_Tests, Malterlib::Tool);
}
