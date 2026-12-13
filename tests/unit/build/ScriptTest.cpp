#include <TestSupport.h>

#include <application/Planner.h>
#include <composition/Registry.h>

#include <application/BuildService.h>

#include <build/systems/direct/Inputs.h>
#include <build/systems/direct/Script.h>

namespace
{
	namespace fs = std::filesystem;

	class Script : public anpcx::test::ConanSandboxTest
	{
	protected:
		// libvalue.a whose value() returns `value`.
		void Library(const std::string& value)
		{
			File("value.c", "int value(void) { return " + value + "; }\n");
#ifdef _WIN32
			ASSERT_EQ(anpcx::Run({ .arguments = { "cl", "-nologo", "-MD", "-c", "value.c", "-Fo:", "value.obj" } }), 0);
			ASSERT_EQ(anpcx::Run({ .arguments = { "lib", "-nologo", "-OUT:value.lib", "value.obj" } }), 0);
			// Also under the name a path on the link line uses.
			fs::copy_file("value.lib", "libvalue.a", fs::copy_options::overwrite_existing);
#else
			ASSERT_EQ(anpcx::Run({ .arguments = { "cc", "-c", "value.c", "-o", "value.o" } }), 0);
			ASSERT_EQ(anpcx::Run({ .arguments = { "ar", "rcs", "libvalue.a", "value.o" } }), 0);
#endif
		}

		fs::path ProgramUsingLibrary()
		{
			return File("main.c", "#include <stdio.h>\nint value(void);\nint main(void) { printf(\"%d\", value()); }\n");
		}

		static std::string OutputOf(const anpcx::Result<anpcx::BuildResult>& script)
		{
			EXPECT_TRUE(script.has_value()) << (script ? "" : script.error().message);
			std::string output;
			EXPECT_TRUE(anpcx::Run({ .arguments = { script->executable.string() }, .capture = &output }).has_value());
			return output;
		}

		fs::path Program(const std::string& body, const std::string& name = "main.cpp")
		{
			return File(name, "#include <stdio.h>\n#include \"value.h\"\nint main() { " + body + " }\n");
		}
	};
}

TEST_F(Script, GivenACompiledScriptWhenBuiltAgainThenTheBinaryIsReusedUntilAHeaderChanges)
{
	// Given
	File("value.h", "#define VALUE 1\n");
	const auto source = Program("printf(\"%d\", VALUE);");
	const auto first = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});

	// When
	const auto again = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});
	File("value.h", "#define VALUE 22\n");
	const auto changed = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});

	// Then
	EXPECT_EQ(first->compile, anpcx::CompileStatus::Compiled);
	EXPECT_EQ(again->compile, anpcx::CompileStatus::Reused);
	EXPECT_EQ(changed->compile, anpcx::CompileStatus::Compiled);
	EXPECT_EQ(OutputOf(changed), "22");
}

TEST_F(Script, GivenAPackageWhenBuiltThenUsesConansFlags)
{
	// Given
	File("value.h", "");
	const auto source = Program("printf(\"%d\", FROM_CONAN);");
#ifdef __APPLE__
	const std::string standardLibrary{ "-stdlib=libc++ " };
#else
	const std::string standardLibrary; // libc++ is usually not installed
#endif
	SetEnvironment("FAKE_TOOLCHAIN", standardLibrary + "_GLIBCXX_USE_CXX11_ABI=0");
	SetEnvironment("CPPFLAGS", "-DUNUSED_ONE");

	// When
	const auto script =
	    anpcx::BuildFile(anpcx::DefaultComponents(), source, { "demo@1.0" }, { .configuration = { .buildType = anpcx::BuildType::Release } });

	// Then
	EXPECT_EQ(OutputOf(script), "7");
	EXPECT_TRUE(anpcx::ReadFile(Calls()).value_or("").contains("build_type=Release"));
}

TEST_F(Script, GivenACFileWithMetadataWhenBuiltThenUsesTheCCompiler)
{
	// Given
	File("value.h", "");
	const auto source = File(
	    "main.c",
	    "// /// script\n// [dependencies]\n// demo = \"*\"\n// ///\n#include <stdio.h>\n"
	    "int main(void) { printf(\"%d %d\", FROM_CONAN, EXTRA); return 0; }\n");

	// When
	const auto script = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, { .definitions = { "EXTRA=3" } });

	// Then
	EXPECT_EQ(OutputOf(script), "7 3");
}

TEST_F(Script, GivenAFrameworkFromConanWhenItIsUnknownThenTheLinkFails)
{
	// Given
	File("value.h", "");
	const auto source = Program("");
	SetEnvironment("FAKE_FRAMEWORK", "AnpcxNoSuchFramework");

	// When
	const auto script = anpcx::BuildFile(anpcx::DefaultComponents(), source, { "demo" }, {});

	// Then
	ASSERT_FALSE(script.has_value());
	EXPECT_EQ(script.error().kind, anpcx::ErrorKind::Failed);
}

TEST_F(Script, GivenBadInputWhenBuiltThenEachProblemIsReported)
{
	// Given
	File("value.h", "");
	const auto source = Program("");
	const auto broken = File("broken.cpp", "// /// script\nint x;\n");

	// When
	const auto absent = anpcx::BuildFile(anpcx::DefaultComponents(), Root() / "absent.cpp", {}, {});
	const auto badSpec = anpcx::BuildFile(anpcx::DefaultComponents(), source, { "@" }, {});
	const auto badMetadata = anpcx::BuildFile(anpcx::DefaultComponents(), broken, {}, {});
	SetEnvironment("FAKE_FAIL", "1");
	const auto conanFailure = anpcx::BuildFile(anpcx::DefaultComponents(), source, { "demo" }, {});
	SetEnvironment("CXX", "anpcx-no-such-compiler");
	const auto noCompiler = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});

	// Then
	EXPECT_FALSE(absent.has_value());
	EXPECT_FALSE(badSpec.has_value());
	EXPECT_FALSE(badMetadata.has_value());
	EXPECT_FALSE(conanFailure.has_value());
	EXPECT_FALSE(noCompiler.has_value());
}

TEST_F(Script, GivenDefaultCompilersAndAChosenToolchainWhenBuiltThenStillCompiles)
{
	// Given
	File("value.h", "");
	const auto source = Program("");
	SetEnvironment("CC", std::nullopt);
	SetEnvironment("CXX", std::nullopt);
	SetEnvironment("DEVELOPER_DIR", std::nullopt);

	// When
	const auto script = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});

	// Then
	EXPECT_TRUE(script.has_value()) << script.error().message;
}

TEST_F(Script, GivenAnUnusableCacheOrOutputWhenBuiltThenFails)
{
	// Given
	File("value.h", "");
	const auto source = Program("");
	const auto built = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});
	File("value.h", "// changed\n");
	fs::remove(built->executable);
	fs::create_directories(built->executable / "in-the-way");

	// When
	const auto blockedOutput = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});
	File("plain", "");
	SetEnvironment("ANPCX_CACHE_DIR", (Root() / "plain").string());
	const auto blockedCache = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});

	// Then
	EXPECT_FALSE(blockedOutput.has_value());
	EXPECT_FALSE(blockedCache.has_value());
}

TEST_F(Script, GivenAChosenToolchainWhenItsCompilerChangesThenTheScriptIsRebuilt)
{
#ifndef __APPLE__
	GTEST_SKIP() << "only Apple has a toolchain to switch";
#else
	// Given
	File("value.h", "");
	const auto source = Program("");
	File("xcode/usr/bin/clang", "1");
	SetEnvironment("DEVELOPER_DIR", (Root() / "xcode").string());
	// The real compiler must not see the fake toolchain directory.
	auto compiler = anpcx::GetEnvironment("CXX");
	compiler = compiler.empty() ? "c++" : compiler;
	SetEnvironment("CXX", Tool("wrapped-c++", "unset DEVELOPER_DIR\nexec \"" + compiler + "\" \"$@\"\n").string());
	ASSERT_TRUE(anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {}).has_value());

	// When
	File("xcode/usr/bin/clang", "22");
	const auto rebuilt = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});

	// Then
	ASSERT_TRUE(rebuilt.has_value()) << rebuilt.error().message;
	EXPECT_EQ(rebuilt->compile, anpcx::CompileStatus::Compiled);
#endif
}

TEST_F(Script, GivenADeletedBinaryWhenBuiltAgainThenItIsRebuilt)
{
	// Given
	File("value.h", "");
	const auto source = Program("");
	const auto first = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});
	fs::remove(first->executable);

	// When
	const auto second = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});

	// Then
	EXPECT_EQ(second->compile, anpcx::CompileStatus::Compiled);
	EXPECT_TRUE(fs::exists(second->executable));
}

TEST_F(Script, GivenDebugInformationWhenBuiltThenNoTemporaryFilesAreLeft)
{
	// Given
	File("value.h", "");
	const auto source = Program("return 0;");

	// When
	const auto script = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});

	// Then
	ASSERT_TRUE(script.has_value()) << script.error().message;
	for (const auto& entry : std::filesystem::directory_iterator{ script->executable.parent_path() })
	{
		EXPECT_FALSE(entry.path().filename().string().contains(".tmp")) << entry.path();
	}
}

TEST_F(Script, GivenAReadOnlyOutputDirectoryWhenRebuiltThenFails)
{
	// Given
	if (anpcx::test::IgnoresPermissions())
	{
		GTEST_SKIP() << "root ignores file permissions";
	}
	File("value.h", "");
	const auto source = Program("return 0;");
	const auto first = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});
	ASSERT_TRUE(first.has_value()) << first.error().message;
	const auto directory = first->executable.parent_path();
	std::filesystem::permissions(directory, std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
	File("value.h", "#define CHANGED 1\n");

	// When
	const auto rebuilt = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});
	std::filesystem::permissions(directory, std::filesystem::perms::owner_all);

	// Then
	ASSERT_FALSE(rebuilt.has_value());
	EXPECT_TRUE(rebuilt.error().message.contains("cannot create"));
}

TEST_F(Script, GivenALinkedLibraryWhenItChangesThenTheScriptIsRebuilt)
{
	// Given
	Library("1");
	const auto source = ProgramUsingLibrary();
	SetEnvironment("LDFLAGS", "-L. -lvalue"); // the sandbox path has spaces
	const auto first = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});
	ASSERT_TRUE(first.has_value()) << first.error().message;

	// When
	const auto again = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});
	Library("22");
	const auto changed = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});

	// Then
	EXPECT_EQ(again->compile, anpcx::CompileStatus::Reused);
	EXPECT_EQ(changed->compile, anpcx::CompileStatus::Compiled);
	EXPECT_EQ(OutputOf(changed), "22");
}

TEST_F(Script, GivenALibraryNamedByPathOrSeparateWordsWhenItChangesThenTheScriptIsRebuilt)
{
	// Given
	Library("1");
	const auto source = ProgramUsingLibrary();

	for (const auto* const flags : { "-L . -l value", "libvalue.a" })
	{
		SetEnvironment("LDFLAGS", flags);
		Library("1");
		ASSERT_TRUE(anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {}).has_value()) << flags;

		// When
		Library("333");
		const auto changed = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});

		// Then
		EXPECT_EQ(OutputOf(changed), "333") << flags;
	}
}

TEST_F(Script, GivenACompilerCacheWhenTheBinaryIsBuiltAgainThenTheObjectComesFromIt)
{
	// Given
	if (!anpcx::Which("ccache"))
	{
		GTEST_SKIP() << "ccache is not installed";
	}
	File("value.h", "");
	const auto source = Program("return 0;");
	const auto first = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});
	ASSERT_TRUE(first.has_value()) << first.error().message;
	fs::remove(first->executable);

	// When
	const auto second = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});
	fs::remove(first->executable);
	const auto without =
	    anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, { .policies = { .compilerCache = anpcx::CachePolicy::Disabled } });

	// Then
	ASSERT_TRUE(second.has_value() && without.has_value());
	const auto statistics = second->statistics.value_or(anpcx::CacheStatistics{});
	EXPECT_EQ(statistics.hits, 1U);
	EXPECT_EQ(without->executable, first->executable);
	EXPECT_TRUE(without->compilerCache.empty());
}

TEST_F(Script, GivenAScriptThatTurnsTheCacheOffWhenPlannedThenNoneIsSelected)
{
	// Given
	const auto source = File("main.cpp", "// /// script\n// [build]\n// cache = false\n// ///\nint main() {}\n");

	// When
	const auto plan = anpcx::MakeFilePlan(anpcx::DefaultComponents(), { .file = source }, {});

	// Then
	ASSERT_TRUE(plan.has_value()) << plan.error().message;
	EXPECT_EQ(plan->cache.entry, nullptr);
}

TEST_F(Script, GivenCodeOnlyCpp23AcceptsWhenBuiltThenItCompiles)
{
	// Given
	const auto source = File("main.cpp", "int main() { if consteval { return 1; } return 0; }\n");

	// When
	const auto script = anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});

	// Then
	EXPECT_TRUE(script.has_value()) << script.error().message;
}

namespace
{
	// What a second and third build of one file do.
	class ScriptReuse : public Script
	{
	protected:
		static anpcx::Result<anpcx::BuildResult> Build(const fs::path& source)
		{
			return anpcx::BuildFile(anpcx::DefaultComponents(), source, {}, {});
		}

		static anpcx::CompileStatus StatusOf(const anpcx::Result<anpcx::BuildResult>& script)
		{
			EXPECT_TRUE(script.has_value()) << (script ? "" : script.error().message);
			return script ? script->compile : anpcx::CompileStatus::Reused;
		}
	};
}

TEST_F(ScriptReuse, GivenAHeaderReplacedWithItsOldSizeAndTimeWhenBuiltAgainThenItIsRebuilt)
{
	// Given
	const auto header = File("value.h", "#define VALUE 1\n");
	const auto source = Program("printf(\"%d\", VALUE);");
	ASSERT_EQ(StatusOf(Build(source)), anpcx::CompileStatus::Compiled);
	const auto time = fs::last_write_time(header);

	// When
	File("value.h", "#define VALUE 2\n");
	fs::last_write_time(header, time);
	const auto changed = Build(source);

	// Then
	EXPECT_EQ(StatusOf(changed), anpcx::CompileStatus::Compiled);
	EXPECT_EQ(OutputOf(changed), "2");
}

TEST_F(ScriptReuse, GivenAHeaderAddedEarlierOnTheIncludePathWhenBuiltAgainThenItIsRebuilt)
{
	// Given
	File("second/sub/value.h", "#define VALUE 1\n");
	fs::create_directories(Root() / "first/sub");
	const auto source = File("main.cpp", "#include <stdio.h>\n#include <sub/value.h>\nint main() { printf(\"%d\", VALUE); }\n");
	SetEnvironment("CPPFLAGS", "-Ifirst -I second");
	ASSERT_EQ(StatusOf(Build(source)), anpcx::CompileStatus::Compiled);
	ASSERT_EQ(StatusOf(Build(source)), anpcx::CompileStatus::Reused);

	// When
	File("first/sub/unrelated.h", "");
	const auto unrelated = Build(source);
	File("first/sub/value.h", "#define VALUE 2\n");
	const auto shadowed = Build(source);

	// Then
	EXPECT_EQ(StatusOf(unrelated), anpcx::CompileStatus::Reused);
	EXPECT_EQ(StatusOf(shadowed), anpcx::CompileStatus::Compiled);
	EXPECT_EQ(OutputOf(shadowed), "2");
}

TEST_F(ScriptReuse, GivenADamagedOrMissingRecordWhenBuiltAgainThenItIsRebuilt)
{
	// Given
	File("value.h", "");
	const auto source = Program("return 0;");
	const auto first = Build(source);
	ASSERT_TRUE(first.has_value()) << first.error().message;
	const auto record = fs::path{ first->executable }.replace_extension(".json");
	ASSERT_TRUE(fs::exists(record));

	for (const auto* const content : { "", "{}", "null", "[1]", R"({"files":{)", R"({"files":{},"candidates":1})" })
	{
		// When
		File(record.string(), content);
		const auto again = Build(source);

		// Then
		EXPECT_EQ(StatusOf(again), anpcx::CompileStatus::Compiled) << content;
	}
}

TEST_F(ScriptReuse, GivenLeftoversOfAKilledRunWhenBuiltThenTheyAreRemoved)
{
	// Given
	File("value.h", "");
	const auto source = Program("return 0;");
	const auto first = Build(source);
	ASSERT_TRUE(first.has_value()) << first.error().message;
	const auto leftover = fs::path{ first->executable.string() + ".tmp1-2" };
	File((leftover / "headers.d").string(), "");
	File("value.h", "// changed\n");

	// When
	const auto again = Build(source);

	// Then
	EXPECT_EQ(StatusOf(again), anpcx::CompileStatus::Compiled);
	EXPECT_FALSE(fs::exists(leftover));
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): the count is from the assertion macros
TEST_F(ScriptReuse, GivenAFailedCompilationWhenItEndsThenNoTemporaryFilesAreLeft)
{
	// Given
	File("value.h", "");
	const auto source = Program("return 0;");
	const auto first = Build(source);
	ASSERT_TRUE(first.has_value()) << first.error().message;
	File("value.h", "#error broken\n");

	// When
	const auto broken = Build(source);
	File("value.h", "extern int missing;\n#define return return missing +\n");
	const auto unlinked = Build(source);

	// Then
	ASSERT_FALSE(broken.has_value());
	EXPECT_EQ(broken.error().kind, anpcx::ErrorKind::Failed);
	ASSERT_FALSE(unlinked.has_value());
	EXPECT_TRUE(unlinked.error().message.contains("linking")) << unlinked.error().message;
	for (const auto& entry : fs::directory_iterator{ first->executable.parent_path() })
	{
		EXPECT_FALSE(entry.path().filename().string().contains(".tmp")) << entry.path();
	}
}

// These wrap the compiler in a shell script and use a GNU command line.
#ifndef _WIN32

TEST_F(ScriptReuse, GivenACompilerThatNamesNoHeadersWhenBuiltAgainThenNothingIsReused)
{
	// Given
	File("value.h", "");
	const auto source = Program("return 0;");
	auto compiler = anpcx::GetEnvironment("CXX");
	compiler = compiler.empty() ? "c++" : compiler;
	const auto wrapper =
	    Tool("silent-c++", "for a; do shift; case $a in -MD|-MF|*headers.d) ;; *) set -- \"$@\" \"$a\" ;; esac; done\nexec " + compiler + " \"$@\"\n");
	SetEnvironment("CXX", wrapper.string());
	ASSERT_EQ(StatusOf(Build(source)), anpcx::CompileStatus::Compiled);

	// When
	const auto again = Build(source);

	// Then
	EXPECT_EQ(StatusOf(again), anpcx::CompileStatus::Compiled);
}

TEST_F(ScriptReuse, GivenALauncherThatCannotStartWhenBuiltThenNoTemporaryFilesAreLeft)
{
	// Given
	File("value.h", "");
	const auto source = Program("return 0;");
	Tool("ccache", "");
	fs::permissions(File("tools/ccache", "#!/anpcx-no-such-interpreter\n"), fs::perms::owner_all);

	// When
	const auto script = Build(source);

	// Then
	EXPECT_FALSE(script.has_value());
	for (const auto& entry : fs::recursive_directory_iterator{ Root() / "cache/scripts" })
	{
		EXPECT_FALSE(entry.path().filename().string().contains(".tmp")) << entry.path();
	}
}

TEST_F(ScriptReuse, GivenALibraryOnlyTheLinkerFindsWhenItChangesThenTheScriptIsRebuilt)
{
	// Given
	Library("1");
	const auto source = ProgramUsingLibrary();
	// anpcx does not read this spelling, so only the linker's own list names the file.
	SetEnvironment("LDFLAGS", "-Wl,-L,. -Wl,-lvalue");
	ASSERT_EQ(StatusOf(Build(source)), anpcx::CompileStatus::Compiled);
	ASSERT_EQ(StatusOf(Build(source)), anpcx::CompileStatus::Reused);

	// When
	Library("22");
	const auto changed = Build(source);

	// Then
	EXPECT_EQ(StatusOf(changed), anpcx::CompileStatus::Compiled);
	EXPECT_EQ(OutputOf(changed), "22");
}

#endif

TEST_F(ScriptReuse, GivenClSpellingsWhenAHeaderOrLibraryAppearsEarlierThenTheInputsAreChanged)
{
	// Given
	const auto header = File("second/value.h", "");
	const auto source = File("main.cpp", "");
	fs::create_directories(Root() / "first");
	fs::create_directories(Root() / "libs");
	const auto record = anpcx::RecordInputs(
	    { .source = source,
	      .headers = { header.string() },
	      .compileFlags = { "/I", (Root() / "first").string(), "/I" + (Root() / "second").string() },
	      .linkFlags = { "/LIBPATH:" + (Root() / "libs").string(), "value.lib" },
	      .linkTrace = {},
	      .startedAt = fs::file_time_type::clock::now() + std::chrono::hours{ 1 } });
	ASSERT_TRUE(record.has_value());
	const auto text = record.value_or("");

	// When
	const auto before = anpcx::AreInputsUnchanged(text);
	const auto library = File("libs/value.lib", "");
	const auto withLibrary = anpcx::AreInputsUnchanged(text);
	fs::remove(library);
	File("first/value.h", "");
	const auto withHeader = anpcx::AreInputsUnchanged(text);

	// Then
	EXPECT_TRUE(before);
	EXPECT_FALSE(withLibrary);
	EXPECT_FALSE(withHeader);
}
