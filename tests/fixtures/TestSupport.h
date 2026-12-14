#pragma once

#include <package/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Native.h>
#include <platform/Process.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace anpcx::test
{
	namespace fs = std::filesystem;

#ifdef _WIN32
	constexpr char PathSeparator{ ';' };
#else
	constexpr char PathSeparator{ ':' };
#endif

	// The toolchain file of an environment, or nothing.
	inline fs::path Toolchain(const PackageEnvironment& environment)
	{
		const auto* const file = std::get_if<ToolchainFile>(&environment.integration);
		return (file != nullptr) ? file->path : fs::path{};
	}

	inline fs::path Write(const fs::path& path, const std::string& content)
	{
		EXPECT_TRUE(WriteFile(path, content).has_value()) << path;
		return path;
	}

	// A shell script. Windows cannot start one, so there a copy of FakeTool.cpp beside it hands it to sh.
	inline fs::path WriteTool(const fs::path& path, const std::string& script)
	{
		Write(path, "#!/bin/sh\n" + script);
		fs::permissions(path, fs::perms::owner_all, fs::perm_options::replace);
#ifdef _WIN32
		auto launcher = path;
		launcher += ".exe";
		fs::copy_file(ANPCX_FAKE_TOOL, launcher, fs::copy_options::overwrite_existing);
		// The copy keeps the original's time, but a changed script has to look like a changed tool.
		fs::last_write_time(launcher, fs::last_write_time(path));
		return launcher;
#else
		return path;
#endif
	}

	// Root ignores file permissions, and on Windows they do not describe who may write.
	inline bool IgnoresPermissions()
	{
#ifdef _WIN32
		return true;
#else
		return geteuid() == 0;
#endif
	}

	inline void SetVariable(const std::string& name, const std::optional<std::string>& value)
	{
#ifdef _WIN32
		_putenv_s(name.c_str(), value ? value->c_str() : ""); // an empty value removes it
#else
		if (value)
		{
			setenv(name.c_str(), value->c_str(), 1); // NOLINT(concurrency-mt-unsafe)
		}
		else
		{
			unsetenv(name.c_str()); // NOLINT(concurrency-mt-unsafe)
		}
#endif
	}

	// Short enough that a build tree below it stays within the 260 characters Windows tools accept.
	constexpr std::size_t TestNameLength{ 40 };

	// Every test gets its own directory, cache, working directory and environment.
	class SandboxTest : public ::testing::Test
	{
	protected:
		SandboxTest()
		{
			const auto* const info = ::testing::UnitTest::GetInstance()->current_test_info();
			std::string testName{ info->name() };
			std::ranges::replace(testName, '/', '-');
			m_root = fs::temp_directory_path() / ("anpcx test " + std::to_string(ProcessId()) + testName.substr(0, TestNameLength));
			Remove();
			fs::create_directories(m_root);
			m_root = fs::canonical(m_root);
			m_previous = fs::current_path();
			fs::current_path(m_root);
			SetEnvironment("ANPCX_CACHE_DIR", (m_root / "cache").string());
			SetEnvironment("CCACHE_DIR", (m_root / "ccache").string());
			// Git's sh, which runs the fake tools and Make recipes, would rewrite "/nologo" into a path.
			SetEnvironment("MSYS_NO_PATHCONV", "1");
			SetEnvironment("MSYS2_ARG_CONV_EXCL", "*");
			for (const auto* const name : { "CMAKE_GENERATOR", "CMAKE_C_COMPILER_LAUNCHER", "CMAKE_CXX_COMPILER_LAUNCHER",
			                                "CMAKE_BUILD_PARALLEL_LEVEL", "CFLAGS", "CXXFLAGS", "CPPFLAGS", "LDFLAGS" })
			{
				SetEnvironment(name, std::nullopt);
			}
		}

		~SandboxTest() override
		{
			for (const auto& [name, value] : m_saved) { SetVariable(name, value); }
			fs::current_path(m_previous);
			Remove();
		}

		SandboxTest(const SandboxTest&) = delete;
		SandboxTest& operator=(const SandboxTest&) = delete;
		SandboxTest(SandboxTest&&) = delete;
		SandboxTest& operator=(SandboxTest&&) = delete;

		// Restored when the test ends.
		void SetEnvironment(const std::string& name, const std::optional<std::string>& value)
		{
			const auto* const current = std::getenv(name.c_str()); // NOLINT(concurrency-mt-unsafe)
			m_saved.try_emplace(name, (current != nullptr) ? std::optional<std::string>{ current } : std::nullopt);
			SetVariable(name, value);
		}

		[[nodiscard]] const fs::path& Root() const
		{
			return m_root;
		}

		fs::path File(const std::string& relative, const std::string& content)
		{
			return Write(m_root / relative, content);
		}

		// Puts an executable shell script named `name` first on PATH.
		fs::path Tool(const std::string& name, const std::string& script)
		{
			const auto directory = m_root / "tools";
			const auto tool = WriteTool(directory / name, script);
			const auto path = GetEnvironment("PATH");
			if (!path.starts_with(directory.string() + PathSeparator))
			{
				SetEnvironment("PATH", directory.string() + PathSeparator + path);
			}
			return tool;
		}

		// PATH without the named tools, to take ccache or CTest away on any system.
		void Hide(const std::set<std::string>& names)
		{
			const auto path = GetEnvironment("PATH");
#ifdef _WIN32
			// Tools look for their files beside themselves, so links would break them; whole directories go.
			std::string kept;
			for (const auto part : std::views::split(path, PathSeparator))
			{
				const fs::path entries{ std::string { part.begin(), part.end() } };
				std::error_code error;
				if (std::ranges::none_of(names, [&](const auto& name) {
					    return fs::exists(entries / (name + ".exe"), error);
				    }))
				{
					kept += entries.string() + PathSeparator;
				}
			}
			SetEnvironment("PATH", kept);
#else
			const auto directory = m_root / "visible";
			fs::create_directories(directory);
			for (const auto part : std::views::split(path, PathSeparator))
			{
				std::error_code error;
				const fs::path entries{ std::string{ part.begin(), part.end() } };
				for (fs::directory_iterator it{ entries, error }, end; !error && (it != end); it.increment(error))
				{
					const auto name = it->path().filename();
					if (!names.contains(name.string()) && !fs::exists(fs::symlink_status(directory / name)))
					{
						fs::create_symlink(it->path(), directory / name);
					}
				}
			}
			SetEnvironment("PATH", directory.string());
#endif
		}

		// An executable CMake project that prints `output`.
		void CMakeApp(const std::string& output = "hello", const std::string& extra = "")
		{
			File("CMakeLists.txt", "cmake_minimum_required(VERSION 3.20)\nproject(app CXX)\nadd_executable(app main.cpp)\n" + extra);
			File("main.cpp", "#include <cstdio>\nint main() { std::puts(\"" + output + "\"); }\n");
		}

	private:
		void Remove()
		{
			std::error_code error;
			for (fs::recursive_directory_iterator it{ m_root, error }, end; !error && (it != end); it.increment(error))
			{
				if (it->is_directory(error))
				{
					fs::permissions(it->path(), fs::perms::owner_all, fs::perm_options::add, error);
				}
			}
			fs::remove_all(m_root, error);
		}

		fs::path m_root;
		fs::path m_previous;
		std::map<std::string, std::optional<std::string>> m_saved;
	};

	// A stand-in for vcpkg whose one port is "demo"; the toolchain file only says that it was used.
	class VcpkgSandboxTest : public SandboxTest
	{
	protected:
		VcpkgSandboxTest()
		{
			File("vcpkg/scripts/buildsystems/vcpkg.cmake", "set(FROM_VCPKG 1)\n");
			SetEnvironment("VCPKG_ROOT", (Root() / "vcpkg").string());
			for (const auto* const name : { "VCPKG_DEFAULT_TRIPLET", "VCPKG_OVERLAY_PORTS", "VCPKG_OVERLAY_TRIPLETS" })
			{
				SetEnvironment(name, std::nullopt);
			}
			WriteTool(
			    Root() / "vcpkg/vcpkg",
			    R"sh(
echo "$@" >> ")sh" + (Root() / "calls").string() +
			        R"sh("
[ -n "$FAKE_FAIL" ] && exit 1
quiet=
for argument in "$@"; do
  case "$argument" in
    --x-manifest-root=*) manifest=${argument#*=} ;;
    --x-install-root=*) installed=${argument#*=} ;;
    --triplet=*) triplet=${argument#*=} ;;
    --no-print-usage) quiet=1 ;;
    --dry-run) exit 0 ;;
  esac
done
if [ "$1" = x-update-baseline ]; then
  # Like vcpkg, only the baseline changes, but the file is written anew.
  b=${FAKE_BASELINE:-first}
  if grep -q builtin-baseline "$manifest/vcpkg.json"; then
    edit="s/\(\"builtin-baseline\"[ ]*:[ ]*\)\"[^\"]*\"/\1\"$b\"/"
  else
    edit="1s/{[ ]*}/{\"builtin-baseline\":\"$b\"}/;t
1s/{/{\"builtin-baseline\":\"$b\",/"
  fi
  sed "$edit" "$manifest/vcpkg.json" > "$manifest/new.json" && mv "$manifest/new.json" "$manifest/vcpkg.json"
  exit 0
fi
mkdir -p "$installed/vcpkg" "$installed/$triplet/share/demo"
echo installed > "$installed/vcpkg/status"
[ -z "$FAKE_NO_USAGE" ] && printf 'find_package(Demo CONFIG REQUIRED)\ntarget_link_libraries(main PRIVATE Demo::demo)\n' > "$installed/$triplet/share/demo/usage"
[ -z "$quiet" ] && printf '\n%s\n\nother provides CMake targets:\n\n  find_package(other)\n' "$FAKE_PRINTED"
exit 0
)sh");
		}

		[[nodiscard]] std::string Calls() const
		{
			return ReadFile(Root() / "calls").value_or("");
		}

		// How many times the fake vcpkg ran.
		[[nodiscard]] std::ptrdiff_t CallCount() const
		{
			return std::ranges::count(Calls(), '\n');
		}
	};

	// A stand-in for Conan, so dependency handling is tested offline and failures can be forced.
	class ConanSandboxTest : public SandboxTest
	{
	protected:
		ConanSandboxTest()
		{
			fs::create_directories(Root() / "package");
			File("home/profiles/default", "[settings]\nos=Macos\n");
			SetEnvironment("CONAN_HOME", (Root() / "home").string());
			Tool(
			    "conan",
			    R"sh(
# Asked before every install; not counted as a run of Conan.
[ "$1 $2" = "profile show" ] && { echo "$FAKE_PROFILE"; exit 0; }
echo "$@" >> ")sh" + Calls().string() +
			        R"sh("
[ -n "$FAKE_FAIL" ] && exit 1
[ "$1" = profile ] && { [ -z "$FAKE_NO_FILES" ] && echo "[settings]" > "$CONAN_HOME/profiles/default"; exit 0; }
if [ "$1" = graph ] && [ -n "$FAKE_CONFLICT" ]; then
  answer=$FAKE_CONFLICT
  # With a second conflict, the two take turns.
  if [ -n "$FAKE_OTHER_CONFLICT" ]; then
    if [ -e "$CONAN_HOME/turn" ]; then rm "$CONAN_HOME/turn"; answer=$FAKE_OTHER_CONFLICT; else : > "$CONAN_HOME/turn"; fi
  fi
  printf '%s\n' "$answer"; exit 1
fi
for argument in "$@"; do
  case "$argument" in
    *conanfile.txt) recipe=$argument ;;
    --output-folder=*) out=${argument#*=} ;;
    --lockfile-out=*) lock=${argument#*=} ;;
  esac
done
# A conflict for as long as this package is the first requirement.
[ -n "$FAKE_FIRST" ] && sed -n 2p "$recipe" | grep -q "^$FAKE_FIRST/" && exit 1
[ -n "$lock" ] && mkdir -p "$(dirname "$lock")" && echo '{"version":"0.5"}' > "$lock"
[ "$1" = lock ] && exit 0
[ "$1" = graph ] && out="$CONAN_HOME/graph" # prints the graph; what follows is unused
mkdir -p "$out"
[ -z "$FAKE_NO_FILES" ] && printf '%s\n' "$FAKE_TOOLCHAIN" > "$out/conan_toolchain.cmake"
[ -z "$FAKE_NO_FILES" ] && printf "[binaries]\n" > "$out/conan_meson_${FAKE_MESON:-native}.ini"
[ -z "$FAKE_NO_FILES" ] && printf 'CONAN_DEFINES = $(CONAN_DEFINE_FLAG)FROM_CONAN=7\nCONAN_FRAMEWORKS = %s\nCONAN_LIB_DIRS = $(CONAN_LIB_DIR_FLAG)/nowhere\n' "$FAKE_FRAMEWORK" > "$out/conandeps.mk"
[ -n "$FAKE_EMPTY" ] && { rm -f "$out/conandeps.mk"; echo '{"graph":{"nodes":{"0":{"ref":"conanfile","dependencies":{}}}}}'; exit 0; }
[ -n "$FAKE_GARBAGE" ] && { echo nonsense; exit 0; }
cat <<JSON
{"graph":{"nodes":{
 "0":{"ref":"conanfile","package_folder":null,"dependencies":{"1":{"direct":true,"build":false},"2":{"direct":false,"build":false}}},
 "1":{"ref":"demo/1.0","package_folder":")sh" +
			        (Root() / "package").generic_string() + R"sh(","cpp_info":{"root":{"properties":${FAKE_PROPERTIES:-null}}}},
 "2":{"ref":"deep/1.0","package_folder":null,"cpp_info":{"root":{"properties":null}}}
}}}
JSON
)sh");
		}

		[[nodiscard]] fs::path Calls() const
		{
			return Root() / "calls";
		}

		// How many times the fake Conan ran.
		[[nodiscard]] std::ptrdiff_t CallCount() const
		{
			const auto calls = ReadFile(Calls()).value_or("");
			return std::ranges::count(calls, '\n');
		}
	};
}
