#include <anpcx/build/Script.h>

#include <anpcx/core/Makefile.h>
#include <anpcx/core/Sha256.h>
#include <anpcx/system/FileSystem.h>
#include <anpcx/system/Process.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <sstream>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Json = nlohmann::json;
		using Arguments = std::vector<std::string>;

		constexpr std::size_t IdentityLength{ 16 };

		struct Source
		{
			fs::path path;
			std::string content;
			Manifest manifest{}; // inline metadata merged with --with
			bool isC{ false };
		};

		Result<Source> ReadSource(const fs::path& file, const std::vector<std::string>& packages)
		{
			std::error_code error;
			Source source{ .path = fs::canonical(file, error) };
			const auto content = ReadFile(source.path);
			if (error || !content)
			{
				return Fail("no such file: " + file.string());
			}
			source.content = *content;
			source.isC = source.path.extension() == ".c";
			ANPCX_TRY(metadata, ParseScriptMetadata(source.content));
			source.manifest = metadata;
			for (const auto& spec : packages)
			{
				ANPCX_TRY(package, ParsePackageSpec(spec));
				source.manifest.dependencies[package.name] = package.version;
			}
			return source;
		}

		// The compiler to run and an identity that changes when what it runs changes.
		Result<std::pair<fs::path, std::string>> FindCompiler(const bool isC)
		{
			auto name = GetEnvironment(isC ? "CC" : "CXX");
			if (name.empty())
			{
				name = isC ? "cc" : "c++";
			}
			const auto compiler = Which(name);
			if (!compiler)
			{
				return Fail("compiler not found: " + name);
			}
			return std::pair{ *compiler, CompilerStamp(*compiler) };
		}

		void AppendWords(Arguments& arguments, const std::string& variable)
		{
			std::istringstream words{ GetEnvironment(variable) };
			for (std::string word; words >> word;) { arguments.push_back(word); }
		}

		// The C++ standard library chosen by the Conan profile must be used for the script too.
		void AppendStandardLibrary(Arguments& arguments, const fs::path& toolchain)
		{
			const auto text = ReadFile(toolchain).value_or("");
			if (text.contains("-stdlib=libc++"))
			{
				arguments.emplace_back("-stdlib=libc++");
			}
			if (text.contains("_GLIBCXX_USE_CXX11_ABI=0"))
			{
				arguments.emplace_back("-D_GLIBCXX_USE_CXX11_ABI=0");
			}
		}

		struct Flags
		{
			Arguments compile;
			Arguments link; // must follow the source file
		};

		Flags DependencyFlags(const fs::path& makeDependencies)
		{
			// -isystem, as CMake does for imported targets.
			const MakeVariables consumer{ { "CONAN_INCLUDE_DIR_FLAG", { "-isystem" } },
				                          { "CONAN_LIB_DIR_FLAG", { "-L" } },
				                          { "CONAN_LIB_FLAG", { "-l" } },
				                          { "CONAN_SYSTEM_LIB_FLAG", { "-l" } },
				                          { "CONAN_DEFINE_FLAG", { "-D" } },
				                          { "CONAN_FRAMEWORK_DIR_FLAG", { "-F" } } };
			auto variables = ParseMakeVariables(ReadFile(makeDependencies).value_or(""), consumer);
			Flags flags;
			const auto append = [&](Arguments& target, const std::string& name) {
				const auto& values = variables[name];
				target.insert(target.end(), values.begin(), values.end());
			};
			append(flags.compile, "CONAN_INCLUDE_DIRS");
			append(flags.compile, "CONAN_DEFINES");
			append(flags.compile, "CONAN_CXXFLAGS");
			append(flags.link, "CONAN_OBJECTS");
			append(flags.link, "CONAN_LIB_DIRS");
			for (const auto& directory : variables["CONAN_LIB_DIRS"])
			{
				flags.link.push_back("-Wl,-rpath," + directory.substr(2)); // for shared packages
			}
			append(flags.link, "CONAN_LIBS");
			append(flags.link, "CONAN_SYSTEM_LIBS");
			append(flags.link, "CONAN_FRAMEWORK_DIRS");
			for (const auto& framework : variables["CONAN_FRAMEWORKS"])
			{
				flags.link.insert(flags.link.end(), { "-framework", framework });
			}
			append(flags.link, "CONAN_EXELINKFLAGS");
			return flags;
		}

		Result<Flags> CollectFlags(const Source& source, const BuildOptions& options, const fs::path& directory)
		{
			Flags flags;
			const auto standard = source.isC ? std::string{ "c17" } : "c++" + std::to_string(source.manifest.standard);
			flags.compile.push_back("-std=" + standard);
			const auto isRelease = options.config == "Release";
			if (isRelease)
			{
				flags.compile.insert(flags.compile.end(), { "-O3", "-DNDEBUG" });
			}
			else
			{
				flags.compile.emplace_back("-g");
			}
			if (!source.manifest.dependencies.empty())
			{
				std::string recipe{ "[requires]\n" };
				for (const auto& [name, version] : source.manifest.dependencies)
				{
					recipe += RequirementLine(name, version);
				}
				const auto conanfile = directory / "conanfile.txt";
				ANPCX_CHECK(WriteFile(conanfile, recipe));
				const DependencyRequest request{ .conanfile = conanfile,
					                             .output = directory / "deps",
					                             .lockfile = directory / "anpcx.lock",
					                             .buildType = isRelease ? "Release" : "Debug",
					                             .standard = source.manifest.standard,
					                             .isWritingLock = true,
					                             .isLocked = options.isLocked,
					                             .isOffline = options.isOffline,
					                             .isForced = options.isRefreshing };
				ANPCX_TRY(dependencies, InstallDependencies(request));
				if (!source.isC)
				{
					AppendStandardLibrary(flags.compile, dependencies.toolchain);
				}
				const auto found = DependencyFlags(dependencies.makeDependencies);
				flags.compile.insert(flags.compile.end(), found.compile.begin(), found.compile.end());
				flags.link = found.link;
			}
			// As CMake does: CFLAGS/CXXFLAGS and LDFLAGS add to the defaults.
			AppendWords(flags.compile, "CPPFLAGS");
			AppendWords(flags.compile, source.isC ? "CFLAGS" : "CXXFLAGS");
			for (const auto& definition : options.definitions) { flags.compile.push_back("-D" + definition); }
			AppendWords(flags.link, "LDFLAGS");
			return flags;
		}

		// The libraries and objects the link arguments name, so that replacing one relinks the script.
		// shortcut: libraries found only on the linker's default path (or LIBRARY_PATH) are not tracked;
		// ask the linker for a dependency file if that matters.
		std::vector<fs::path> LinkedFiles(const Arguments& link)
		{
			std::vector<fs::path> directories;
			std::vector<std::string> names;
			std::vector<fs::path> files;
			std::error_code error;
			for (std::size_t i{ 0 }; i < link.size(); ++i)
			{
				const std::string_view argument{ link[i] };
				if (argument.starts_with("-L") || argument.starts_with("-l"))
				{
					auto value = std::string{ argument.substr(2) };
					if (value.empty() && (i + 1 < link.size()))
					{
						value = link[++i];
					}
					if (argument.starts_with("-L"))
					{
						directories.emplace_back(value);
					}
					else
					{
						names.push_back(value);
					}
				}
				else if (fs::is_regular_file(argument, error))
				{
					files.emplace_back(fs::absolute(argument, error));
				}
			}
			for (const auto& name : names)
			{
				for (const auto& directory : directories)
				{
					for (const auto* const extension : { ".dylib", ".tbd", ".so", ".a" })
					{
						const auto library = directory / ("lib" + name + extension);
						if (fs::exists(library, error))
						{
							files.push_back(fs::absolute(library, error));
						}
					}
				}
			}
			return files;
		}

		// True when every header and library recorded by the last compilation is unchanged.
		bool IsUpToDate(const fs::path& binary, const fs::path& stampFile)
		{
			const auto stamp = Json::parse(ReadFile(stampFile).value_or(""), nullptr, false);
			if (stamp.is_discarded() || !fs::exists(binary))
			{
				return false;
			}
			return std::ranges::all_of(stamp.items(), [](const auto& input) {
				return input.value() == Json(FileStamp(input.key()));
			});
		}

		// Publishes what the compiler left in `staging`: the binary and, from Apple's -g, its debug bundle.
		Result<> Publish(const fs::path& staging, const fs::path& binary)
		{
			std::error_code error;
			auto symbols = binary.filename();
			symbols += ".dSYM";
			if (fs::exists(staging / symbols))
			{
				fs::remove_all(binary.parent_path() / symbols, error);
				fs::rename(staging / symbols, binary.parent_path() / symbols, error);
			}
			fs::rename(staging / binary.filename(), binary, error);
			if (error)
			{
				return Fail("cannot write " + binary.string() + ": " + error.message());
			}
			return {};
		}

		Result<> Compile(const Arguments& command, const Arguments& link, const fs::path& binary, const fs::path& stampFile)
		{
			// Compile in a private directory, then publish: a concurrent run never sees a partial binary.
			const auto staging = TemporarySibling(binary);
			std::error_code error;
			fs::create_directories(staging, error);
			if (error)
			{
				return Fail("cannot create " + staging.string() + ": " + error.message());
			}
			const auto dependencyFile = staging / "headers.d";
			auto full = command;
			full.insert(full.end(), { "-o", (staging / binary.filename()).string(), "-MD", "-MF", dependencyFile.string() });
			ANPCX_TRY(code, Run({ .arguments = full, .isStdoutToStderr = true }));
			Json headers = Json::object();
			for (const auto& header : ParseDependencyFile(ReadFile(dependencyFile).value_or("")))
			{
				headers[header] = FileStamp(header);
			}
			for (const auto& library : LinkedFiles(link)) { headers[library.string()] = FileStamp(library); }
			const auto published = (code == 0) ? Publish(staging, binary) : Fail("compilation failed", ErrorKind::Failed);
			fs::remove_all(staging, error);
			ANPCX_CHECK(published);
			return WriteFile(stampFile, headers.dump());
		}
	}

	Result<Script> BuildScript(const fs::path& file, const std::vector<std::string>& packages, const BuildOptions& options)
	{
		ANPCX_TRY(source, ReadSource(file, packages));
		ANPCX_TRY(compiler, FindCompiler(source.isC));
		// Kept by the caller while the binary runs, so that `cache clean` waits for it. Best effort: a cache
		// that cannot be locked cannot be cleaned either.
		auto inUse = FileLock::Acquire(CacheUseLock(), FileLock::Mode::Shared);

		// One directory per file holds its lockfile and binaries.
		const auto directory = CacheRoot() / "scripts" / Sha256(source.path.string()).substr(0, IdentityLength);
		std::error_code error;
		fs::create_directories(directory, error);
		if (error)
		{
			return Fail("cannot create " + directory.string() + ": " + error.message());
		}
		// Runs of one file share a conanfile and lockfile here, and need compiling only once.
		ANPCX_TRY(lock, FileLock::Acquire(directory / "lock"));
		static_cast<void>(lock); // held to the end of the scope
		ANPCX_TRY(flags, CollectFlags(source, options, directory));

		Arguments command{ compiler.first.string() };
		command.insert(command.end(), flags.compile.begin(), flags.compile.end());
		command.push_back(source.path.string());
		command.insert(command.end(), flags.link.begin(), flags.link.end());

		auto identity = compiler.second + '\0' + source.content;
		for (const auto& argument : command)
		{
			identity += '\0';
			identity += argument;
		}
		const auto key = Sha256(identity).substr(0, IdentityLength);
		Script script{ .binary = directory / ("app-" + key) };
		if (inUse)
		{
			script.lease = std::move(*inUse);
		}
		const auto stampFile = directory / ("app-" + key + ".json");
		if (IsUpToDate(script.binary, stampFile))
		{
			return script;
		}
		ANPCX_CHECK(Compile(command, flags.link, script.binary, stampFile));
		script.isCompiled = true;
		return script;
	}
}
