// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Tool_TestHelpers.h"

#include <Mib/Cryptography/SignFiles>

namespace NMib::NTool
{
	using namespace NTestHelpers;
	using namespace NCryptography;

	namespace
	{
		constexpr ch8 gc_Proposed[] = ".manifest.proposed.json";

		CStr fg_ToStr(CByteVector const &_Data)
		{
			return CStr((ch8 const *)_Data.f_GetArray(), _Data.f_GetLen());
		}

		CStr fg_GetDeclaration()
		{
			return fg_ToStr(fg_ReadEmbedded("Core/Shared_RepositorySignatureVerification.MSettings"));
		}
	}

	namespace
	{
		struct CTestSigner : CAllowUnsafeThis
		{
			CTestSigner();

			void f_Trust(CRepositoryFixture &_Repo) const;
			TCFuture<CEJsonSorted> f_Sign(CStr _File, bool _bTimestamp = true);
			TCFuture<void> f_SignInRepository(CStr _Directory, CStr _Path, bool _bTimestamp = true);
			TCFuture<void> f_SignManifest(CStr _Directory, CStr _Policy);

			CChain m_Classical;
			CChain m_PostQuantum;
		};

		CTestSigner::CTestSigner()
			: m_Classical(fg_CreateChain(CPublicKeySettings_EC_Secp521r1{}, CPublicKeySettings_EC_Secp521r1{}))
			, m_PostQuantum(fg_CreateChain(CPublicKeySettings_SlhDsa_Shake_256f{}, CPublicKeySettings_MlDsa_87{}))
		{
		}

		void CTestSigner::f_Trust(CRepositoryFixture &_Repo) const
		{
			CStr Directory = _Repo.m_Environment["MalterlibUserDirectory"] / "TrustedRoots";
			CFile::fs_CreateDirectory(Directory / "Signature");
			CFile::fs_CreateDirectory(Directory / "PostQuantum");
			CFile::fs_WriteFile(m_Classical.m_Root, Directory / "Signature/test.crt");
			CFile::fs_WriteFile(m_PostQuantum.m_Root, Directory / "PostQuantum/test.crt");
		}

		TCFuture<CEJsonSorted> CTestSigner::f_Sign(CStr _File, bool _bTimestamp)
		{
			CTimestampOptions Timestamp;
			if (_bTimestamp)
				Timestamp = {.m_TimestampURLs = {"http://timestamp.digicert.com", "http://timestamp.sectigo.com"}, .m_TimestampTrustedCACertificates = fg_GetTimestampRoots()};
			auto fSign = fg_SignFiles
				(
					fg_TempCopy(_File)
					, fg_TempCopy(m_Classical.m_PrivateKey)
					, fg_TempCopy(m_Classical.m_Certificate)
					, EDigestType_SHA512
					, fg_Move(Timestamp)
					, ESignatureFormat::mc_Manifest
					, {m_PostQuantum.m_PrivateKey, m_PostQuantum.m_Certificate}
				)
			;

			co_return co_await fSign();
		}

		// Use the shared certificate format that repo-sign writes.
		TCFuture<void> CTestSigner::f_SignInRepository(CStr _Directory, CStr _Path, bool _bTimestamp)
		{
			auto Capture = co_await (g_CaptureExceptions % "Signing a repository file");
			auto Signature = co_await f_Sign(_Directory / _Path, _bTimestamp);
			auto Certificate = fg_ExtractPostQuantumCertificate(Signature);
			CFile::fs_CreateDirectory(_Directory / ".certificates");
			CFile::fs_WriteFile(Certificate, _Directory / ".certificates" / (CHash_SHA512::fs_DigestFromData(Certificate).f_GetString().f_Left(32) + ".crt"));
			CFile::fs_WriteStringToFile(_Directory / (_Path + ".signature.json"), Signature.f_ToString(), false);

			co_return {};
		}

		TCFuture<void> CTestSigner::f_SignManifest(CStr _Directory, CStr _Policy)
		{
			CFile::fs_WriteStringToFile(_Directory / ".manifest.json", _Policy, false);
			auto Signature = co_await f_Sign(_Directory / ".manifest.json");
			CFile::fs_WriteStringToFile(_Directory / ".manifest.json.signature.json", Signature.f_ToString(), false);

			co_return {};
		}

		CStr fg_GetPolicy(CStr const &_Repository)
		{
			CEJsonSorted Policy =
				{
					"Repository"_= _Repository
					, "Include"_= _["*"]
					, "Exclude"_= _["*.signature.json", "LICENSE", ".git*", "Commit*"]
					, "Aliases"_= {"mib"_= "tool", "sub/link"_= "../tool", "unsigned"_= "LICENSE"}
					, "SignatureSuffix"_= ".signature.json"
					, "RequireTimestamp"_= true
				}
			;

			return Policy.f_ToString();
		}

		// Push new commits from work/Binaries so the checkout receives them through Git.
		struct CSignedCheckout : CCheckoutFixture
		{
			CSignedCheckout(CRepositoryFixture &_Repo);

			TCFuture<void> f_InitSigned(CStr _Policy);
			TCFuture<CStr> f_Push(CStr _File, bool _bSign);

			CTestSigner m_Signer;
			CStr m_Work;
		};

		CSignedCheckout::CSignedCheckout(CRepositoryFixture &_Repo)
			: CCheckoutFixture(_Repo)
			, m_Work(_Repo.m_Root / "work/Binaries")
		{
		}

		TCFuture<void> CSignedCheckout::f_InitSigned(CStr _Policy)
		{
			auto Capture = co_await (g_CaptureExceptions % "Initializing a signed checkout");
			co_await f_Init({"Binaries", "Other"}, fg_GetDeclaration(), {{"Binaries", "\t\tSignatureVerification {}\n"_f << _Policy}});
			m_Signer.f_Trust(m_Repo);
			co_await m_Signer.f_SignInRepository(m_Work, "Initial.txt");
			co_await m_Signer.f_SignManifest(m_Work, fg_GetPolicy("Binaries"));
			co_await f_Push("Second", true);

			co_return {};
		}

		TCFuture<CStr> CSignedCheckout::f_Push(CStr _File, bool _bSign)
		{
			CFile::fs_WriteStringToFile(m_Work / _File, _File, false);
			if (_bSign)
				co_await m_Signer.f_SignInRepository(m_Work, _File);
			CStr Commit = co_await f_CommitIn(m_Work, "Commit" + _File); // The policy excludes the Commit* file that f_CommitIn creates.
			co_await f_GitIn(m_Work, {"push", "-q", f_Remote("Binaries"), "main"});

			co_return Commit;
		}

		struct CSignedRepository : CRepositoryFixture
		{
			TCFuture<void> f_InitSigned();
			TCFuture<void> f_WriteManifest(CStr _Policy);
			TCFuture<void> f_Restore();
			TCFuture<CProcessLaunchActor::CSimpleLaunchResult> f_Verify();
			TCFuture<void> f_ExpectVerified(CStr _Case);
			TCFuture<void> f_ExpectRejected(CStr _Case, TCVector<CStr> _Files, CStr _Error);
			void f_ChangeSignature(CStr const &_Path, CStr const &_Member) const;

			CTestSigner m_Signer;
		};

		TCFuture<void> CSignedRepository::f_InitSigned()
		{
			auto Capture = co_await (g_CaptureExceptions % "Initializing a signed repository");
			co_await f_Init();
			co_await f_Git({"config", "core.symlinks", "true"}); // Match mib on Windows.
			CFile::fs_DeleteFile(m_Path / ".editorconfig");
			m_Signer.f_Trust(*this);

			f_Write("tool", "The tool");
			f_Write("sub/data", "The data");
			f_Write("LICENSE", "The license");
			f_Write(".gitignore", "*.ignored\n");
			CFile::fs_CreateSymbolicLink("tool", m_Path / "mib", EFileAttrib_File, ESymbolicLinkFlag_Relative);
			CFile::fs_CreateSymbolicLink("../tool", m_Path / "sub/link", EFileAttrib_File, ESymbolicLinkFlag_Relative);
			co_await m_Signer.f_SignInRepository(m_Path, "tool");
			co_await m_Signer.f_SignInRepository(m_Path, "sub/data");
			co_await f_WriteManifest(fg_GetPolicy("Test"));
			f_Write
				(
					".git/malterlib/signature-verification-state.json"
					, CEJsonSorted
					{
						"Repository"_= "Test"
						, "ManifestPath"_= ".manifest.json"
						, "ProposedManifestPath"_= ".manifest.proposed.json"
						, "SignatureSuffix"_= ".signature.json"
					}
					.f_ToString()
				)
			;
			co_await f_Commit();

			co_return {};
		}

		TCFuture<void> CSignedRepository::f_WriteManifest(CStr _Policy)
		{
			co_await m_Signer.f_SignManifest(m_Path, _Policy);

			co_return {};
		}

		TCFuture<void> CSignedRepository::f_Restore()
		{
			co_await f_Git({"clean", "-qfdx"});
			co_await f_Git({"checkout", "-qf", "."});

			co_return {};
		}

		TCFuture<CProcessLaunchActor::CSimpleLaunchResult> CSignedRepository::f_Verify()
		{
			return f_Tool({"repo-verify-signatures", "--no-color", "--root", m_Path}, true);
		}

		TCFuture<void> CSignedRepository::f_ExpectVerified(CStr _Case)
		{
			auto Result = co_await f_Verify();
			if (Result.m_ExitCode)
				co_return DMibErrorInstance("{}: {}"_f << _Case << Result.f_GetCombinedOut());

			DMibTestPath(_Case);
			DMibExpect(Result.f_GetCombinedOut().f_Find("Verified 5 files and links"), >=, 0);

			co_return {};
		}

		// An empty _Files means every file and link must leave the worktree.
		TCFuture<void> CSignedRepository::f_ExpectRejected(CStr _Case, TCVector<CStr> _Files, CStr _Error)
		{
			auto Capture = co_await (g_CaptureExceptions % "Checking which repository files were quarantined");
			TCSet<CStr> Before;
			for (auto const &File : CFile::fs_FindFiles(m_Path / "*", EFileAttrib_File | EFileAttrib_Link, true, false))
			{
				if (!File.f_StartsWith(m_Path / ".git/"))
					Before[CFile::fs_MakePathRelative(File, m_Path)];
			}

			auto Result = co_await f_Verify();
			if (Result.f_GetCombinedOut().f_Find(_Error) < 0)
				co_return DMibErrorInstance("{}: Expected '{}' in: {}"_f << _Case << _Error << Result.f_GetCombinedOut());

			TCVector<CStr> Wrong;
			for (auto const &File : Before)
			{
				bool bGone = !CFile::fs_FileExists(m_Path / File, EFileAttrib_File | EFileAttrib_Link);
				if (bGone != (_Files.f_IsEmpty() || _Files.f_Contains(File) >= 0))
					Wrong.f_InsertLast(File);
			}

			DMibTestPath(_Case);
			DMibExpect(Result.m_ExitCode, ==, 1u);
			DMibExpect(Wrong, ==, TCVector<CStr>());
			co_await f_Restore();

			co_return {};
		}

		void CSignedRepository::f_ChangeSignature(CStr const &_Path, CStr const &_Member) const
		{
			auto Json = CEJsonSorted::fs_FromString(CFile::fs_ReadStringFromFile(m_Path / _Path, true));
			Json.f_RemoveMember(_Member);
			f_Write(_Path, Json.f_ToString());
		}
	}

	struct CRepositorySignatures_Tests : CTest
	{
		void f_DoTests();
	};

	void CRepositorySignatures_Tests::f_DoTests()
	{
		DMibTestSuite("Policy") -> TCFuture<void>
		{
			auto Capture = co_await (g_CaptureExceptions % "Checking the proposed signature policy");
			CRepositoryFixture Repo;
			co_await Repo.f_Init();
			CSignedCheckout Checkout(Repo);

			CStr Declaration = fg_GetDeclaration();
			auto fConfigure = [&](CStr const &_Policy)
				{
					Repo.f_Write("Test.MBuildSystem", Checkout.f_Configuration({"Binaries", "Other"}, Declaration, {{"Binaries", "\t\tSignatureVerification {}\n"_f << _Policy}}));
				}
			;

			co_await Checkout.f_InitSigned("{Exclude: [\"*.signature.json\", \"LICENSE\"], Aliases: [{Path: \"sub/link\", Target: \"../tool\"}]}");
			CStr File = Checkout.f_Repository("Binaries") / gc_Proposed;

			{
				DMibTestPath("Written");
				CStr Output = co_await Checkout.f_MibSucceeds({"update-repos"});
				DMibExpect(Output.f_Find("Repos/Binaries: Updated .manifest.proposed.json"), >=, 0);
				DMibExpect
					(
						CFile::fs_ReadStringFromFile(File, true)
						, ==
						, "{\n\t\"Aliases\": {\n\t\t\"sub/link\": \"../tool\"\n\t},\n\t\"Exclude\": [\n\t\t\"*.signature.json\",\n\t\t\"LICENSE\"\n\t],\n\t\"Include\": [\n\t\t\"*\"\n\t],\n"
						"\t\"Repository\": \"Binaries\",\n\t\"RequireTimestamp\": true,\n\t\"SignatureSuffix\": \".signature.json\"\n}\n"
					)
				;
				DMibExpectFalse(CFile::fs_FileExists(Checkout.f_Repository("Other") / gc_Proposed));
			}
			{
				DMibTestPath("Unchanged");
				CStr Output = co_await Checkout.f_MibSucceeds({"update-repos"});
				DMibExpect(Output.f_Find("Updated .manifest.proposed.json"), <, 0);
			}
			{
				DMibTestPath("Changed");
				fConfigure("{Include: [\"bin/*\"]}");
				CStr Output = co_await Checkout.f_MibSucceeds({"update-repos"});
				DMibExpect(Output.f_Find("Updated .manifest.proposed.json"), >=, 0);
				DMibExpect(CFile::fs_ReadStringFromFile(File, true).f_Find("\"bin/*\""), >=, 0);
			}

			{
				DMibTestPath("Hard Reset");
				Repo.m_Environment["MalterlibRepositoryHardReset"] = "true";
				for (umint iRun = 0; iRun < 2; ++iRun)
					co_await Checkout.f_MibSucceeds({"update-repos"});
				Repo.m_Environment.f_Remove("MalterlibRepositoryHardReset");
				DMibExpect(CFile::fs_ReadStringFromFile(File, true).f_Find("\"bin/*\""), >=, 0);
			}

			struct CCase
			{
				CStr m_Name;
				CStr m_Policy;
				CStr m_Error;
			};

			TCVector<CCase> Cases
				{
					{"Target outside Repository", "{Aliases: [{Path: \"link\", Target: \"../tool\"}]}", "Alias 'link' has invalid target '../tool'"}
					, {"Absolute Target", "{Aliases: [{Path: \"link\", Target: \"/tool\"}]}", "Alias 'link' has invalid target '/tool'"}
					, {"Alias in Certificates", "{Aliases: [{Path: \".certificates/link\", Target: \"../tool\"}]}", "'.certificates/link' is invalid for the path of an alias"}
					, {"Target in Certificates", "{Aliases: [{Path: \"link\", Target: \".certificates/tool\"}]}", "'.certificates/tool' is invalid for the target of an alias"}
					, {"Alias in Git Directory", "{Aliases: [{Path: \".git/link\", Target: \"../tool\"}]}", "'.git/link' is invalid for the path of an alias"}
					,
					{
						"Alias Twice"
						, "{Aliases: [{Path: \"link\", Target: \"a\"}, {Path: \"link\", Target: \"b\"}]}"
						, "Duplicate alias 'link' in Repository.SignatureVerification"
					}
					, {"Manifest outside Root", "{ManifestPath: \"sub/manifest.json\"}", "'sub/manifest.json' is invalid for ManifestPath"}
					, {"Manifest outside Repository", "{ProposedManifestPath: \"../manifest.json\"}", "'../manifest.json' is invalid for ProposedManifestPath"}
					, {"Empty Manifest", "{ManifestPath: \"\"}", "'' is invalid for ManifestPath"}
					, {"Empty Alias", "{Aliases: [{Path: \"\", Target: \"tool\"}]}", "'' is invalid for the path of an alias"}
					, {"Same Manifests", "{ProposedManifestPath: \".manifest.json\"}", "must name different files"}
					, {"No Suffix", "{SignatureSuffix: \"\"}", "'' is invalid for SignatureSuffix"}
				}
			;
			for (auto const &Case : Cases)
			{
				fConfigure(Case.m_Policy);
				auto Result = co_await Checkout.f_Mib({"update-repos"});
				DMibTestPath(Case.m_Name);
				DMibExpect(Result.m_ExitCode, !=, 0u);
				DMibExpect(Result.f_GetCombinedOut().f_Find(Case.m_Error), >=, 0);
			}

			{
				DMibTestPath("Error in Another Setting");
				Repo.f_Write
					(
						"Test.MBuildSystem"
						, Checkout.f_Configuration({"Binaries", "Other"}, Declaration, {{"Binaries", "\t\tUserName true\n\t\tSignatureVerification {SignatureSuffix: \"\"}\n"}})
					)
				;
				auto Result = co_await Checkout.f_Mib({"update-repos"});
				DMibExpect(Result.m_ExitCode, !=, 0u);
				DMibExpect(Result.f_GetCombinedOut().f_Find("'' is invalid for SignatureSuffix"), >=, 0);
			}
			{
				DMibTestPath("Declaration in Missing Repository");
				CStr Work = Repo.m_Root / "work/Other";
				CFile::fs_WriteStringToFile(Work / "Declaration.MSettings", Declaration, false);
				CStr Commit = co_await Checkout.f_CommitIn(Work, "Declaration");
				co_await Checkout.f_GitIn(Work, {"push", "-q", Checkout.f_Remote("Other"), "main"});
				CFile::fs_DeleteDirectoryRecursive(Checkout.f_Repository("Other"));
				CFile::fs_DeleteFile(Repo.m_Path / "Repos.MRepo");
				CFile::fs_DeleteFile(Repo.m_Path / "Repos.MRepoState");
				CFile::fs_DeleteFile(File);
				Repo.f_Write
					(
						"Test.MBuildSystem"
						, Checkout.f_Configuration
						(
							{"Binaries", "Other"}
							, "Import \"Repos/Other/Declaration.MSettings\"\n"
							, {{"Binaries", "\t\tSignatureVerification {Include: [\"bin/*\"]}\n"}}
						)
					)
				;
				co_await Checkout.f_MibSucceeds({"update-repos"});
				DMibExpect(CFile::fs_ReadStringFromFile(File, true).f_Find("\"bin/*\""), >=, 0);
			}

			{
				DMibTestPath("Incomplete Settings");
				fConfigure("{Include: [\"other/*\"]}");
				Repo.f_Write("Test.MBuildSystem", CFile::fs_ReadStringFromFile(Repo.m_Path / "Test.MBuildSystem", true) + "Import \"Missing.MSettings\"\n");
				auto Result = co_await Checkout.f_Mib({"update-repos"});
				DMibExpect(Result.m_ExitCode, !=, 0u);
				DMibExpect(CFile::fs_ReadStringFromFile(File, true).f_Find("\"bin/*\""), >=, 0);
			}

			{
				DMibTestPath("Undeclared User Setting");
				fConfigure("{Include: [\"other/*\"]}");
				Repo.f_Write("Test.MBuildSystem", CFile::fs_ReadStringFromFile(Repo.m_Path / "Test.MBuildSystem", true) + "Property\n{\n\tMalterlibStrictUserSettings: bool = true\n}\n");
				Repo.f_Write("BuildSystem/Default/UserSettings.MSettings", "Property\n{\n\tMisspelled true\n}\n");
				Checkout.m_bUseUserSettings = true;
				auto Result = co_await Checkout.f_Mib({"update-repos"});
				Checkout.m_bUseUserSettings = false;
				DMibExpect(Result.m_ExitCode, !=, 0u);
				DMibExpect(Result.f_GetCombinedOut().f_Find("Misspelled"), >=, 0);
				DMibExpect(CFile::fs_ReadStringFromFile(File, true).f_Find("\"bin/*\""), >=, 0);
			}

			{
				DMibTestPath("Link in Place of the File");
				fConfigure("{}");
				CFile::fs_WriteStringToFile(Repo.m_Root / "outside", "Outside", false);
				CFile::fs_DeleteFile(File);
				CFile::fs_CreateSymbolicLink(Repo.m_Root / "outside", File, EFileAttrib_File, ESymbolicLinkFlag_None);
				auto Result = co_await Checkout.f_Mib({"update-repos"});
				DMibExpect(Result.m_ExitCode, !=, 0u);
				DMibExpect(Result.f_GetCombinedOut().f_Find(".manifest.proposed.json' must be a regular file"), >=, 0);
				DMibExpect(CFile::fs_ReadStringFromFile(Repo.m_Root / "outside", true), ==, "Outside");
			}

			co_return {};
		};

		DMibTestSuite("Verification") -> TCFuture<void>
		{
			auto Capture = co_await (g_CaptureExceptions % "Checking repository signatures");
			CSignedRepository Repo;
			co_await Repo.f_InitSigned();

			co_await Repo.f_ExpectVerified("Valid");
			Repo.f_Write("sub/file.ignored", "Not from Git");
			Repo.f_Write(".manifest.proposed.json", "For a review");
			co_await Repo.f_ExpectVerified("Ignored and Proposed Files");
			Repo.m_Environment["GIT_DIR"] = Repo.m_Root / "other.git";
			Repo.m_Environment["GIT_INDEX_FILE"] = Repo.m_Root / "other.index";
			co_await Repo.f_ExpectVerified("Environment of a Hook");
			Repo.m_Environment.f_Remove("GIT_DIR");
			Repo.m_Environment.f_Remove("GIT_INDEX_FILE");
			co_await Repo.f_Restore();

			Repo.f_Write("sub/data", "Other data");
			co_await Repo.f_ExpectRejected("Changed File", {"sub/data"}, "Verification failed for 'sub/data'");

			Repo.f_Write("tool", "Another tool");
			co_await Repo.f_ExpectRejected("Changed Target", {"tool", "mib", "sub/link"}, "Link target 'tool' has no verified signature");

			Repo.f_Write("extra", "Not signed");
			co_await Repo.f_ExpectRejected("Unsigned File", {"extra"}, "Verification failed for 'extra'. Signature file missing or invalid");

			Repo.f_Write("extra.ignored", "Not signed");
			co_await Repo.f_Git({"add", "-f", "extra.ignored"});
			co_await Repo.f_ExpectRejected("Tracked Ignored File", {"extra.ignored"}, "Verification failed for 'extra.ignored'. Signature file missing or invalid");
			co_await Repo.f_Git({"reset", "-q"});
			co_await Repo.f_Restore();

			CFile::fs_DeleteFile(Repo.m_Path / "sub/data.signature.json");
			co_await Repo.f_ExpectRejected("Missing Signature", {"sub/data"}, "Verification failed for 'sub/data'. Signature file missing or invalid");

			Repo.f_Write("sub/data.signature.json", "Not JSON");
			co_await Repo.f_ExpectRejected("Malformed Signature", {"sub/data"}, "Verification failed for 'sub/data'");

			CFile::fs_CopyFile(Repo.m_Path / "tool.signature.json", Repo.m_Path / "sub/data.signature.json");
			co_await Repo.f_ExpectRejected("Signature of Another File", {"sub/data"}, "Verification failed for 'sub/data'");

			Repo.f_ChangeSignature("sub/data.signature.json", "PostQuantum");
			co_await Repo.f_ExpectRejected("No Post-Quantum Signature", {"sub/data"}, "The required PostQuantum field is missing");

			Repo.f_ChangeSignature("sub/data.signature.json", "TimestampToken");
			co_await Repo.f_ExpectRejected("Removed Timestamp", {"sub/data"}, "The signature lacks the required timestamp");

			CFile::fs_DeleteFile(Repo.m_Path / "mib");
			CFile::fs_CreateSymbolicLink("sub/data", Repo.m_Path / "mib", EFileAttrib_File, ESymbolicLinkFlag_Relative);
			co_await Repo.f_ExpectRejected("Link to Another File", {"mib"}, "The policy does not allow this link to 'sub/data'");

			CFile::fs_CreateSymbolicLink("tool", Repo.m_Path / "other", EFileAttrib_File, ESymbolicLinkFlag_Relative);
			co_await Repo.f_ExpectRejected("Unlisted Link", {"other"}, "The policy does not allow this link to 'tool'");

			CFile::fs_CreateSymbolicLink("LICENSE", Repo.m_Path / "unsigned", EFileAttrib_File, ESymbolicLinkFlag_Relative);
			co_await Repo.f_ExpectRejected("Link to Unsigned File", {"unsigned"}, "Link target 'LICENSE' has no verified signature");

			CStr Certificate = CFile::fs_MakePathRelative(CFile::fs_FindFiles(Repo.m_Path / ".certificates/*")[0], Repo.m_Path);
			Repo.f_Write(".certificates/other", "Something else");
			co_await Repo.f_ExpectRejected("Other File in Certificates", {".certificates/other"}, "Verification failed for '.certificates/other'");

			CFile::fs_CopyFile(Repo.m_Path / Certificate, Repo.m_Path / ".certificates/0123456789abcdef0123456789abcdef.crt");
			co_await Repo.f_ExpectRejected("Certificate with Another Name", {".certificates/0123456789abcdef0123456789abcdef.crt"}, "PEM text with LF line endings and one final newline");

			{
				auto const &Classical = Repo.m_Signer.m_Classical.m_Certificate;
				CStr Name = CStr(".certificates") / (CHash_SHA512::fs_DigestFromData(Classical).f_GetString().f_Left(32) + ".crt");
				CFile::fs_WriteFile(Classical, Repo.m_Path / Name);
				co_await Repo.f_ExpectRejected("Classical Certificate", {Name}, "Expected an ML-DSA-87 certificate");
			}

			CFile::fs_DeleteFile(Repo.m_Path / Certificate);
			co_await Repo.f_ExpectRejected("Missing Certificate", {"tool", "sub/data", "mib", "sub/link"}, "Verification failed for 'tool'");

			Repo.f_Write(".manifest.json", fg_GetPolicy("Test").f_Replace("LICENSE", "*"));
			co_await Repo.f_ExpectRejected("Changed Manifest", {}, "The signature of '.manifest.json' is not valid");

			CFile::fs_DeleteFile(Repo.m_Path / ".manifest.json.signature.json");
			co_await Repo.f_ExpectRejected("No Signature of the Manifest", {}, "Both '.manifest.json' and '.manifest.json.signature.json' must exist as regular files");

			co_await Repo.f_WriteManifest(fg_GetPolicy("Other"));
			co_await Repo.f_ExpectRejected("Manifest of Another Repository", {}, "The manifest names repository 'Other', expected 'Test'");

			co_await Repo.f_WriteManifest(fg_GetPolicy("Test").f_Replace("\t\"RequireTimestamp\": true,\n", ""));
			co_await Repo.f_ExpectRejected("Incomplete Manifest", {}, "Invalid manifest '.manifest.json'");

			{
				CTestSigner Other;
				Other.f_Trust(Repo);
				co_await Repo.f_ExpectRejected("Other Roots", {}, "The signature of '.manifest.json' is not valid");
			}

			auto fExpectError = [&](CStr const &_Case, CStr const &_Error, CProcessLaunchActor::CSimpleLaunchResult const &_Result)
				{
					DMibTestPath(_Case);
					DMibExpect(_Result.m_ExitCode, ==, 1u);
					DMibExpect(_Result.f_GetCombinedOut().f_Find(_Error), >=, 0);
					DMibExpectTrue(CFile::fs_FileExists(Repo.m_Path / "tool"));
				}
			;
			CFile::fs_DeleteFile(Repo.m_Path / ".manifest.json");
			CFile::fs_DeleteFile(Repo.m_Path / ".manifest.json.signature.json");
			fExpectError("No Manifest and no List", "MTool has no list of known unsigned binaries", co_await Repo.f_Verify());
			co_await Repo.f_Restore();

			CFile::fs_DeleteDirectoryRecursive(Repo.m_Environment["MalterlibUserDirectory"] / "TrustedRoots");
			fExpectError("No Roots", "Both classical and post-quantum signing roots are required", co_await Repo.f_Verify());
			CFile::fs_DeleteDirectoryRecursive(Repo.m_Path / ".git/malterlib");
			fExpectError("No State", "without saved Repository.SignatureVerification settings", co_await Repo.f_Verify());

			co_return {};
		};

		DMibTestSuite("Sign") -> TCFuture<void>
		{
			auto Capture = co_await (g_CaptureExceptions % "Signing the repository manifest");
			CRepositoryFixture Repo;
			co_await Repo.f_Init();
			CSignedCheckout Checkout(Repo);
			co_await Checkout.f_InitSigned("{Exclude: [\"*.signature.json\", \"Commit*\"]}");
			co_await Checkout.f_MibSucceeds({"update-repos"});
			CStr Directory = Checkout.f_Repository("Binaries");

			// The test signer returns a precomputed signature and records the arguments passed to MalterlibCloud.
			CStr Signature = Repo.m_Root / "signature/.manifest.json";
			CFile::fs_CreateDirectory(Repo.m_Root / "signature");
			CFile::fs_CopyFile(Directory / gc_Proposed, Signature);
			CFile::fs_WriteStringToFile(Signature + ".signature.json", (co_await Checkout.m_Signer.f_Sign(Signature)).f_ToString(), false);
			CStr Script = Repo.m_Root / "sign";
			CFile::fs_WriteStringToFile
				(
					Script
					, "#!/bin/sh\necho \"$@\" > \"$SIGN_LOG\"\nwhile [ $# -gt 0 ]; do if [ \"$1\" = --output ]; then cp \"$SIGN_SIGNATURE\" \"$2\"; fi; shift; done\n"
					, false
				)
			;
			Repo.m_Environment["SIGN_LOG"] = Repo.m_Root / "sign.log";
			Repo.m_Environment["SIGN_SIGNATURE"] = Signature + ".signature.json";
			TCVector<CStr> Sign{"repo-sign", "--sign-command", "[\"{}\", \"--authority\", \"test\"]"_f << Repo.f_ShellScriptTool(Script)};
			auto fExpectError = [&](CStr const &_Case, CStr const &_Error, CProcessLaunchActor::CSimpleLaunchResult const &_Result)
				{
					DMibTestPath(_Case);
					DMibExpect(_Result.m_ExitCode, !=, 0u);
					DMibExpect(_Result.f_GetCombinedOut().f_Find(_Error), >=, 0);
					DMibExpectFalse(CFile::fs_FileExists(Repo.m_Root / "sign.log"));
				}
			;

			fExpectError("No Committed Proposal", "HEAD:.manifest.proposed.json. Write and commit it before copying new binaries.", co_await Checkout.f_Mib(Sign));

			co_await Checkout.f_GitIn(Directory, {"add", gc_Proposed});
			co_await Checkout.f_GitIn(Directory, {"-c", "core.hooksPath=no-hooks", "commit", "-qm", "Proposal"});
			CFile::fs_WriteStringToFile(Directory / "new", "A new file", false);
			fExpectError("Unsigned File", "'new': Signature file missing or invalid", co_await Checkout.f_Mib(Sign));

			{
				DMibTestPath("Old Manifest");
				auto Result = co_await Checkout.f_Mib({"repo-verify-signatures"});
				DMibExpect(Result.f_GetCombinedOut().f_Find("Repos/Binaries: Verification failed for 'new'. Signature file missing or invalid"), >=, 0);
				DMibExpect(Result.f_GetCombinedOut().f_Find("Repository verification failed."), <, 0);
				DMibExpectTrue(CFile::fs_FileExists(Directory / "Initial.txt"));
				CFile::fs_WriteStringToFile(Directory / "new", "A new file", false);
			}

			// Build output embeds the certificate. repo-sign replaces it with a digest.
			CFile::fs_WriteStringToFile(Directory / "new.signature.json", (co_await Checkout.m_Signer.f_Sign(Directory / "new")).f_ToString(), false);
			CFile::fs_WriteStringToFile(Directory / ".certificates/unused", "Not used", false);
			for (umint iRun = 0; iRun < 2; ++iRun)
			{
				DMibTestPath("Signed {}"_f << iRun);
				CStr Output = co_await Checkout.f_MibSucceeds(Sign);
				DMibExpect(Output.f_Find("Repos/Binaries: Signed the manifest and verified 4 files and links"), >=, 0);
				DMibExpect
					(
						CFile::fs_ReadStringFromFile(Repo.m_Root / "sign.log", true).f_Trim()
						, ==
						, CStr("--code-signing-manager-sign-files --authority test --output {0}.signature.json --input {0}"_f << Directory / ".manifest.json")
					)
				;
				DMibExpect(CFile::fs_ReadStringFromFile(Directory / ".manifest.json", true), ==, CFile::fs_ReadStringFromFile(Signature, true));
				DMibExpect(CFile::fs_FindFiles(Directory / ".certificates/*").f_GetLen(), ==, 1u);
				auto Json = CEJsonSorted::fs_FromString(CFile::fs_ReadStringFromFile(Directory / "new.signature.json", true));
				DMibExpectTrue(!Json["PostQuantum"].f_GetMember("Certificate"));
			}
			CFile::fs_DeleteFile(Repo.m_Root / "sign.log");

			{
				DMibTestPath("Bootstrap Package");
				CStr Declarations = fg_GetDeclaration() + fg_ToStr(fg_ReadEmbedded("Core/Shared_RepositoryReleasePackage.MSettings"));
				CStr Properties = "\t\tSignatureVerification {Exclude: [\"*.signature.json\", \"Commit*\"]}\n\t\tReleasePackage {ReleaseName: \"bootstrap/6\", Description: \"Test\", "
					"SourceReference: \"main\", Packages: [{PackageName: \"MTool.tar.gz\", Files: [\"new\"], Bootstrap: {Version: 6, Platform: \"Test\", Architecture: \"arm64\", "
					"SignatureCAs: [], PostQuantumCAs: [], TimestampCAs: []}}]}\n"
				;
				Repo.f_Write("Test.MBuildSystem", Checkout.f_Configuration({"Binaries", "Other"}, Declarations, {{"Binaries", Properties}}));
				auto Verified = co_await Checkout.f_Mib({"prepare-release-package"});
				DMibExpect(Verified.f_GetCombinedOut().f_Find("The package has no Bootstrap.version"), >=, 0);

				CFile::fs_WriteStringToFile(Directory / "later", "Not signed", false);
				auto Result = co_await Checkout.f_Mib({"prepare-release-package"});
				DMibExpect(Result.m_ExitCode, !=, 0u);
				DMibExpect(Result.f_GetCombinedOut().f_Find("Cannot prepare package. Verification failed for"), >=, 0);
				DMibExpect(Result.f_GetCombinedOut().f_Find("'later': Signature file missing or invalid"), >=, 0);
				CFile::fs_DeleteFile(Directory / "later");
			}

			Repo.f_Write("Test.MBuildSystem", Checkout.f_Configuration({"Binaries", "Other"}, fg_GetDeclaration(), {{"Binaries", "\t\tSignatureVerification {Include: [\"n*\"]}\n"}}));
			fExpectError("Outdated Proposal", "differs from the build policy. Commit the updated proposal before copying new binaries.", co_await Checkout.f_Mib(Sign));

			Repo.f_Write("Test.MBuildSystem", Checkout.f_Configuration({"Binaries", "Other"}, "", {}));
			fExpectError("No Policy", "No selected repository defines Repository.SignatureVerification", co_await Checkout.f_Mib(Sign));

			co_return {};
		};

		DMibTestSuite("Update") -> TCFuture<void>
		{
			auto Capture = co_await (g_CaptureExceptions % "Checking signatures in update-repos and Git hooks");
			CRepositoryFixture Repo;
			co_await Repo.f_Init();
			CSignedCheckout Checkout(Repo);
			co_await Checkout.f_InitSigned("{}");
			CStr Directory = Checkout.f_Repository("Binaries");
			CStr Verifier = Repo.m_Environment["MalterlibUserDirectory"] / ("bootstrap/6/MTool" + CFile::mc_ExecutableExtension);
			auto fHas = [](CStr const &_Output, CStr const &_Text)
				{
					return _Output.f_Find(_Text) >= 0;
				}
			;

			{
				DMibTestPath("Clone");
				CStr Output = co_await Checkout.f_MibSucceeds({"update-repos"});
				DMibExpectTrue(fHas(Output, "Repos/Binaries: Verified 3 files and links"));
				DMibExpect(CFile::fs_ReadStringFromFile(Directory / ".git/malterlib/signature-verifier", true).f_Trim(), ==, Verifier);
				DMibExpectTrue(CFile::fs_FileExists(Verifier));
			}
			{
				DMibTestPath("Unchanged");
				CFile::fs_SetWriteTime(Verifier, NTime::CTime::fs_NowUTC());
				CStr Output = co_await Checkout.f_MibSucceeds({"update-repos"});
				DMibExpectFalse(fHas(Output, "Repos/Binaries: Verified"));
				DMibExpectTrue(CFile::fs_FileExists(Verifier));
			}
			{
				DMibTestPath("Commands");
				CStr Output = co_await Checkout.f_MibSucceeds({"repo-verify-signatures"});
				DMibExpectTrue(fHas(Output, "Repos/Binaries: Verified 3 files and links"));
				DMibExpectFalse(fHas(Output, "Repos/Other"));

				auto Clean = co_await Checkout.f_Mib({"repo-verify-signatures", "--require-clean"});
				DMibExpect(Clean.m_ExitCode, !=, 0u);
				DMibExpectTrue(fHas(Clean.f_GetCombinedOut(), "Repos/Binaries: Local changes include '.manifest.proposed.json'"));

				CStr Other = Checkout.f_Repository("Other") / ".manifest.json";
				CFile::fs_WriteStringToFile(Other, "{}", false);
				DMibExpectFalse(fHas(co_await Checkout.f_MibSucceeds({"repo-verify-signatures"}), "Repos/Other"));
				CFile::fs_DeleteFile(Other);
			}

			CStr First = co_await Checkout.f_GitIn(Directory, {"rev-parse", "HEAD"});
			CStr Unsigned = co_await Checkout.f_Push("unsigned", false);
			{
				// The fixture disables hooks globally until the test sets core.hooksPath.
				DMibTestPath("New Commit without Hooks");
				co_await Checkout.f_GitIn(Directory, {"pull", "-q", "origin", "main"});
				auto Result = co_await Checkout.f_Mib({"update-repos"});
				DMibExpect(Result.m_ExitCode, !=, 0u);
				DMibExpectTrue(fHas(Result.f_GetCombinedOut(), "Repos/Binaries: Verification failed for 'unsigned'. Signature file missing or invalid"));
				DMibExpectTrue(fHas(Result.f_GetCombinedOut(), "Repository verification failed for 'Repos/Binaries'"));
				DMibExpectFalse(CFile::fs_FileExists(Directory / "unsigned"));
				DMibExpectTrue(CFile::fs_FileExists(Directory / "Second"));
			}
			{
				DMibTestPath("Restored File");
				co_await Checkout.f_MibSucceeds({"update-repos"});
				co_await Checkout.f_GitIn(Directory, {"restore", "unsigned"});
				auto Result = co_await Checkout.f_Mib({"update-repos"});
				DMibExpect(Result.m_ExitCode, !=, 0u);
				DMibExpectFalse(CFile::fs_FileExists(Directory / "unsigned"));
			}

			co_await Checkout.f_GitIn(Directory, {"reset", "-q", "--hard", First});
			co_await Checkout.f_GitIn(Directory, {"config", "core.hooksPath", Directory / ".git/hooks"});
			{
				DMibTestPath("Merge");
				co_await Repo.f_Run("git", {"pull", "-q", "origin", "main"}, Directory);
				DMibExpect(co_await Checkout.f_GitIn(Directory, {"rev-parse", "HEAD"}), ==, Unsigned);
				DMibExpectFalse(CFile::fs_FileExists(Directory / "unsigned"));
				DMibExpectTrue(CFile::fs_FileExists(Directory / "Second"));
			}
			{
				DMibTestPath("Checkout");
				auto Good = co_await Repo.f_Run("git", {"checkout", "-qf", First}, Directory);
				DMibExpect(Good.m_ExitCode, ==, 0u);
				DMibExpectTrue(fHas(Good.f_GetCombinedOut(), "Verified 3 files and links"));

				auto Bad = co_await Repo.f_Run("git", {"checkout", "-q", Unsigned}, Directory);
				DMibExpect(Bad.m_ExitCode, !=, 0u);
				DMibExpectTrue(fHas(Bad.f_GetCombinedOut(), "Verification failed for 'unsigned'"));
				DMibExpectFalse(CFile::fs_FileExists(Directory / "unsigned"));
			}
			{
				DMibTestPath("Checkout of a File");
				auto Result = co_await Repo.f_Run("git", {"checkout", "-q", "--", "unsigned"}, Directory);
				DMibExpect(Result.m_ExitCode, !=, 0u);
				DMibExpectFalse(CFile::fs_FileExists(Directory / "unsigned"));
			}
			{
				DMibTestPath("Rebase");
				co_await Repo.f_Run("git", {"checkout", "-qf", "-B", "topic", First}, Directory);
				co_await Repo.f_Run("git", {"commit", "-q", "--allow-empty", "-m", "Local"}, Directory);
				CFile::fs_WriteStringToFile(Directory / ".git/hooks/post-checkout", "#!/bin/sh\n", false); // Isolate post-rewrite from post-checkout.
				auto Result = co_await Repo.f_Run("git", {"rebase", "-q", Unsigned}, Directory);
				DMibExpectTrue(fHas(Result.f_GetCombinedOut(), "Verification failed for 'unsigned'"));
				DMibExpect(co_await Checkout.f_GitIn(Directory, {"rev-parse", "HEAD~1"}), ==, Unsigned);
				DMibExpectFalse(CFile::fs_FileExists(Directory / "unsigned"));
				co_await Repo.f_Run("git", {"checkout", "-qf", "-B", "main", First}, Directory);
				co_await Checkout.f_MibSucceeds({"update-repos"});
			}
			{
				DMibTestPath("Merge without Commit");
				co_await Checkout.f_GitIn(Directory, {"-c", "core.hooksPath=no-hooks", "merge", "-q", "--no-commit", "--no-ff", Unsigned});
				DMibExpect(co_await Checkout.f_GitIn(Directory, {"rev-parse", "HEAD"}), ==, First);
				auto Result = co_await Checkout.f_Mib({"update-repos"});
				DMibExpect(Result.m_ExitCode, !=, 0u);
				DMibExpectTrue(fHas(Result.f_GetCombinedOut(), "Verification failed for 'unsigned'"));
				co_await Checkout.f_GitIn(Directory, {"-c", "core.hooksPath=no-hooks", "reset", "-q", "--hard", First});
				co_await Checkout.f_MibSucceeds({"update-repos"});
			}
			{
				DMibTestPath("Sparse Checkout");
				co_await Checkout.f_GitIn(Directory, {"-c", "core.hooksPath=no-hooks", "reset", "-q", "--hard", Unsigned});
				co_await Checkout.f_GitIn(Directory, {"update-index", "--skip-worktree", "unsigned"});
				CFile::fs_DeleteFile(Directory / "unsigned");
				co_await Checkout.f_MibSucceeds({"update-repos"});
				co_await Checkout.f_GitIn(Directory, {"update-index", "--no-skip-worktree", "unsigned"});
				co_await Checkout.f_GitIn(Directory, {"-c", "core.hooksPath=no-hooks", "restore", "unsigned"});
				auto Result = co_await Checkout.f_Mib({"update-repos"});
				DMibExpect(Result.m_ExitCode, !=, 0u);
				DMibExpectTrue(fHas(Result.f_GetCombinedOut(), "Verification failed for 'unsigned'"));
				co_await Checkout.f_GitIn(Directory, {"-c", "core.hooksPath=no-hooks", "reset", "-q", "--hard", First});
				co_await Checkout.f_MibSucceeds({"update-repos"});
			}
			{
				DMibTestPath("Other Roots");
				DMibExpectFalse(fHas(co_await Checkout.f_MibSucceeds({"update-repos"}), "Repos/Binaries: Verified"));
				CTestSigner Other;
				Other.f_Trust(Repo);
				auto Result = co_await Checkout.f_Mib({"update-repos"});
				DMibExpect(Result.m_ExitCode, !=, 0u);
				DMibExpectTrue(fHas(Result.f_GetCombinedOut(), "The signature of '.manifest.json' is not valid"));
				Checkout.m_Signer.f_Trust(Repo);
				co_await Checkout.f_GitIn(Directory, {"-c", "core.hooksPath=no-hooks", "reset", "-q", "--hard", First});
				co_await Checkout.f_MibSucceeds({"update-repos"});
			}
			{
				DMibTestPath("Missing Verifier");
				CFile::fs_DeleteFile(Verifier);
				auto Result = co_await Repo.f_Run("git", {"checkout", "-q", "HEAD~0"}, Directory);
				DMibExpect(Result.m_ExitCode, !=, 0u);
				DMibExpectTrue(fHas(Result.f_GetCombinedOut(), "is missing or not executable. Run ./mib update-repos"));
			}

			co_return {};
		};
	}

	DMibTestRegister(CRepositorySignatures_Tests, Malterlib::Tool);
}
