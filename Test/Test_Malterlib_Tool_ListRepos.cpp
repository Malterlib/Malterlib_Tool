// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_TestHelpers.h"

namespace NMib::NTool
{
	using namespace NTestHelpers;

	struct CListRepos_Tests : CTest
	{
		void f_DoTests();
	};

	void CListRepos_Tests::f_DoTests()
	{
		DMibTestSuite("ListRepos") -> TCFuture<void>
		{
			CRepositoryFixture Repo;
			co_await Repo.f_Init();

			CCheckoutFixture Checkout(Repo);

			// C is pinned in a config file in a sub-directory of A, so A is its parent and the key is relative to that directory
			CStr Nested = "%Repository \"C\"\n{\n\tRepository\n\t{\n\t\tDefaultBranch \"main\"\n";
			Nested += "\t\tURL " + CEJsonSorted(Checkout.f_Remote("C")).f_ToString() + "\n";
			Nested += "\t\tLocation \"Repos/C\"->MakeAbsolute()\n";
			Nested += "\t\tConfigFile \"Repos/A/Sub/Nested.MRepo\"->MakeAbsolute()\n";
			Nested += "\t\tStateFile \"Repos/A/Sub/Nested.MRepoState\"->MakeAbsolute()\n\t}\n}\n";

			CStr WorkC = Repo.m_Root / "work/C";
			CFile::fs_CreateDirectory(Checkout.f_Remote("C"));
			CFile::fs_CreateDirectory(WorkC);
			co_await Repo.f_Run("git", {"init", "-q", "--bare", "-b", "main"}, Checkout.f_Remote("C"));
			co_await Repo.f_Run("git", {"init", "-q", "-b", "main"}, WorkC);
			co_await Checkout.f_CommitIn(WorkC, "Initial");
			co_await Checkout.f_GitIn(WorkC, {"push", "-q", Checkout.f_Remote("C"), "main"});

			co_await Checkout.f_Init({"A", "B"}, Nested);

			// The directory of C's config file is in A
			CStr WorkASub = Repo.m_Root / "work/A/Sub";
			CFile::fs_CreateDirectory(WorkASub);
			co_await Checkout.f_CommitIn(WorkASub, "Keep");
			co_await Checkout.f_GitIn(WorkASub, {"push", "-q", Checkout.f_Remote("A"), "main"});

			co_await Checkout.f_MibSucceeds({"update-repos"});

			// A key written by hand in another form than mib writes it
			CStr PinB = co_await Checkout.f_GitIn(Checkout.f_Repository("B"), {"rev-parse", "HEAD"});
			CStr PinA = co_await Checkout.f_GitIn(Checkout.f_Repository("A"), {"rev-parse", "HEAD"});
			CEJsonSorted Pins;
			Pins["Repos/A"]["Hash"] = PinA;
			Pins["./Repos/B"]["Hash"] = PinB;
			Repo.f_Write("Repos.MRepo", Pins.f_ToString());

			CStr Output = co_await Checkout.f_MibSucceeds({"list-repos", "--json"});
			auto iJson = Output.f_Find("[");
			DMibAssert(iJson, >=, 0);

			auto Repositories = CEJsonOrdered::fs_FromString(Output.f_Extract(iJson), "list-repos");
			DMibAssertTrue(Repositories.f_IsArray());

			TCVector<CStr> Paths;
			TCMap<CStr, CEJsonOrdered> ByPath;
			for (auto &Repository : Repositories.f_Array())
			{
				Paths.f_Insert(Repository["Path"].f_String());
				ByPath[Repository["Path"].f_String()] = Repository;
			}

			// Parents come before their children
			DMibExpect(Paths, ==, (TCVector<CStr>{".", "Repos/A", "Repos/B", "Repos/C"}));

			CStr RootHead = co_await Checkout.f_GitIn(Repo.m_Path, {"rev-parse", "HEAD"});
			auto &Root = ByPath["."];
			DMibExpect(Root["Pin"].f_String(), ==, RootHead);
			DMibExpect(Root["Parent"].f_String(), ==, "");
			DMibExpect(Root["ConfigFile"].f_String(), ==, "");
			DMibExpect(Root["Url"].f_String(), ==, Checkout.f_Remote("Root"));

			auto &RepoA = ByPath["Repos/A"];
			DMibExpect(RepoA["Url"].f_String(), ==, Checkout.f_Remote("A"));
			DMibExpect(RepoA["DefaultBranch"].f_String(), ==, "main");
			DMibExpect(RepoA["Binary"].f_Boolean(), ==, false);
			DMibExpect(RepoA["UpdateSubmodules"].f_Boolean(), ==, false);
			DMibExpect(RepoA["Parent"].f_String(), ==, ".");
			DMibExpect(RepoA["ConfigFile"].f_String(), ==, "Repos.MRepo");
			DMibExpect(RepoA["ConfigKey"].f_String(), ==, "Repos/A");
			DMibExpect(RepoA["Pin"].f_String(), ==, PinA);

			auto &RepoB = ByPath["Repos/B"];
			DMibExpect(RepoB["ConfigKey"].f_String(), ==, "./Repos/B");
			DMibExpect(RepoB["Pin"].f_String(), ==, PinB);
			DMibExpectFalse(RepoB.f_GetMember("UpstreamUrl"));

			CStr PinC = co_await Checkout.f_GitIn(Checkout.f_Repository("C"), {"rev-parse", "HEAD"});
			auto &RepoC = ByPath["Repos/C"];
			DMibExpect(RepoC["Parent"].f_String(), ==, "Repos/A");
			DMibExpect(RepoC["ConfigFile"].f_String(), ==, "Repos/A/Sub/Nested.MRepo");
			DMibExpect(RepoC["ConfigKey"].f_String(), ==, "../../C");
			DMibExpect(RepoC["Pin"].f_String(), ==, PinC);

			auto fListPaths = [](CStr const &_Output) -> TCVector<CStr>
				{
					// Output without the JSON array compares unequal to every list of paths, also to an empty one
					TCVector<CStr> Paths;
					auto iJson = _Output.f_Find("[");
					if (iJson < 0)
						return {"<no JSON output>"};

					for (auto &Repository : CEJsonOrdered::fs_FromString(_Output.f_Extract(iJson), "list-repos").f_Array())
						Paths.f_Insert(Repository["Path"].f_String());

					return Paths;
				}
			;

			// The root without a definition matches a name filter like the repositories with one
			auto RootOnly = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "--repo-name", "."}));
			DMibExpect(RootOnly, ==, (TCVector<CStr>{"."}));
			auto WithoutRoot = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "--repo-name", "Repos/*"}));
			DMibExpect(WithoutRoot, ==, (TCVector<CStr>{"Repos/A", "Repos/B", "Repos/C"}));
			auto OneCharacter = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "-n", "Repos/?"}));
			DMibExpect(OneCharacter, ==, (TCVector<CStr>{"Repos/A", "Repos/B", "Repos/C"}));
			auto TwoCharacters = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "-n", "Repos/??"}));
			DMibExpect(TwoCharacters, ==, (TCVector<CStr>{}));

			auto Several = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "-n", "[\"Repos/A\", \"Repos/C\"]"}));
			DMibExpect(Several, ==, (TCVector<CStr>{"Repos/A", "Repos/C"}));
			auto WithRoot = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "--repo-name", "[\"Repos/B\", \".\"]"}));
			DMibExpect(WithRoot, ==, (TCVector<CStr>{".", "Repos/B"}));
			auto Overlapping = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "-n", "[\"Repos/*\", \"Repos/A\"]"}));
			DMibExpect(Overlapping, ==, (TCVector<CStr>{"Repos/A", "Repos/B", "Repos/C"}));
			auto None = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "-n", "[\"Repos/D\", \"Other/*\"]"}));
			DMibExpect(None, ==, (TCVector<CStr>{}));

			// Wildcards separated by commas, and a backslash that escapes the next character: it is dropped, and an escaped comma
			// separates no wildcards
			auto SeparatedByCommas = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "-n", "Repos/A,Repos/C"}));
			DMibExpect(SeparatedByCommas, ==, (TCVector<CStr>{"Repos/A", "Repos/C"}));
			auto Escaped = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "-n", "Repos\\/A"}));
			DMibExpect(Escaped, ==, (TCVector<CStr>{"Repos/A"}));
			auto EscapedComma = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "-n", "Repos/A\\,Repos/C"}));
			DMibExpect(EscapedComma, ==, (TCVector<CStr>{}));

			// A repository that isn't cloned yet is listed with its pin
			CFile::fs_RenameFile(Checkout.f_Repository("B"), Repo.m_Root / "MovedB");
			auto NotCloned = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json"}));
			// A filter on checkout state leaves it out
			auto OnBranch = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "--repo-branch", "main"}));
			CFile::fs_RenameFile(Repo.m_Root / "MovedB", Checkout.f_Repository("B"));
			DMibExpect(NotCloned, ==, (TCVector<CStr>{".", "Repos/A", "Repos/B", "Repos/C"}));
			DMibExpect(OnBranch, ==, (TCVector<CStr>{".", "Repos/A", "Repos/C"}));

			// An empty name filter, as a script passes when it selected nothing, matches no repository instead of every one
			for (auto &Filter : TCVector<CStr>{"[]", ""})
			{
				DMibTestPath("EmptyFilter '{}'"_f << Filter);
				auto Listed = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "-n", Filter}));
				DMibExpect(Listed, ==, (TCVector<CStr>{}));
			}

			auto Branched = co_await Checkout.f_Mib({"branch", "--force", "Filtered", "-n", "[]"});
			DMibExpect(Branched.m_ExitCode, ==, 0);
			for (auto &Name : TCVector<CStr>{".", "Repos/A", "Repos/B", "Repos/C"})
			{
				DMibTestPath("NotBranched '{}'"_f << Name);
				CStr Branch = co_await Checkout.f_GitIn(Name == "." ? Repo.m_Path : Repo.m_Path / Name, {"branch", "--show-current"});
				DMibExpect(Branch, ==, "main");
			}

			// From another branch, so that an unbranch that acted on any repository would show
			co_await Checkout.f_MibSucceeds({"branch", "Feature"});
			auto Unbranched = co_await Checkout.f_Mib({"unbranch", "-n", "[]"});
			DMibExpect(Unbranched.m_ExitCode, ==, 0);
			for (auto &Name : TCVector<CStr>{".", "Repos/A", "Repos/B", "Repos/C"})
			{
				DMibTestPath("NotUnbranched '{}'"_f << Name);
				CStr Branch = co_await Checkout.f_GitIn(Name == "." ? Repo.m_Path : Repo.m_Path / Name, {"branch", "--show-current"});
				DMibExpect(Branch, ==, "Feature");
			}
			co_await Checkout.f_MibSucceeds({"unbranch"});

			auto BranchedWithBase = co_await Checkout.f_Mib({"branch", "--force", "Filtered", "--base-branch", "main", "-n", "[]"});
			DMibExpect(BranchedWithBase.m_ExitCode, ==, 0);
			auto BranchedOnItself = co_await Checkout.f_Mib({"branch", "Filtered", "--base-branch", "Filtered", "-n", "[]"});
			DMibExpect(BranchedOnItself.m_ExitCode, ==, 0);
			DMibExpectFalse(CFile::fs_FileExists(Repo.m_Path / ".malterlib-base"));
			for (auto &Name : TCVector<CStr>{".", "Repos/A", "Repos/B", "Repos/C"})
			{
				DMibTestPath("NotBranchedWithBase '{}'"_f << Name);
				CStr Path = Name == "." ? Repo.m_Path : Repo.m_Path / Name;
				DMibExpect(co_await Checkout.f_GitIn(Path, {"branch", "--show-current"}), ==, "main");
				DMibExpect(co_await Checkout.f_GitIn(Path, {"branch", "--list", "Filtered"}), ==, "");
			}

			// A root without a definition is '.' to the name filter, also among several wildcards, and an empty filter leaves it out
			{
				DMibTestPath("RootWithoutDefinition");
				CStr Configuration = Checkout.f_Configuration({"A", "B"}, Nested, {});
				auto iFirstRepository = Configuration.f_Find("%Repository \"A\"");
				DMibAssert(iFirstRepository, >=, 0);
				Repo.f_Write("Test.MBuildSystem", Configuration.f_Extract(iFirstRepository));

				auto WithRoot = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "-n", "[\"Repos/B\", \".\"]"}));
				DMibExpect(WithRoot, ==, (TCVector<CStr>{".", "Repos/B"}));
				auto WithoutRoot = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "-n", "Repos/*"}));
				DMibExpect(WithoutRoot, ==, (TCVector<CStr>{"Repos/A", "Repos/B", "Repos/C"}));
				auto Empty = fListPaths(co_await Checkout.f_MibSucceeds({"list-repos", "--json", "-n", "[]"}));
				DMibExpect(Empty, ==, (TCVector<CStr>{}));
			}

			co_return {};
		};
	}

	DMibTestRegister(CListRepos_Tests, Malterlib::Tool);
}
