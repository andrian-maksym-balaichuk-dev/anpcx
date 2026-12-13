#include <build/systems/direct/Script.h>

#include <acceleration/CompilerCache.h>
#include <artifact/Cache.h>
#include <config/Manifest.h>
#include <core/Hash.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>
#include <toolchain/Compiler.h>
#include <toolchain/Makefile.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <sstream>
#include <utility>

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
			Language language{ Language::Cxx };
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
			source.language = (source.path.extension() == ".c") ? Language::C : Language::Cxx;
			ANPCX_TRY(metadata, ParseScriptMetadata(source.content));
			source.manifest = metadata;
			for (const auto& spec : packages)
			{
				ANPCX_TRY(package, ParsePackageSpec(spec));
				source.manifest.dependencies[package.name] = package.version;
			}
			return source;
		}

		void AppendWords(Arguments& arguments, const std::string& variable)
		{
			std::istringstream words{ GetEnvironment(variable) };
			for (std::string word; words >> word;) { arguments.push_back(word); }
		}

		Result<CompilerFlags> CollectFlags(const Source& source, const BuildRequest& request, const fs::path& directory)
		{
			const auto& options = request.options;
			CompilerFlags flags;
			const auto isC = source.language == Language::C;
			if (!source.manifest.dependencies.empty())
			{
				PackageNeeds needs{ .directory = directory,
					                .lockfile = directory / "anpcx.lock",
					                .standard = source.manifest.standard,
					                .integration = CompilerFlagsRequest{ .language = source.language } };
				for (const auto& [name, version] : source.manifest.dependencies)
				{
					needs.requirements.push_back({ .name = name, .version = version });
				}
				ANPCX_TRY(dependencies, request.packages(needs));
				const auto* const found = std::get_if<CompilerFlags>(&dependencies.integration);
				if (found == nullptr)
				{
					return Fail("the provider gave no compiler flags for these dependencies", ErrorKind::NotImplemented);
				}
				flags.compile.insert(flags.compile.end(), found->compile.begin(), found->compile.end());
				flags.link = found->link;
			}
			// As CMake does: CFLAGS/CXXFLAGS and LDFLAGS add to the defaults.
			AppendWords(flags.compile, "CPPFLAGS");
			AppendWords(flags.compile, isC ? "CFLAGS" : "CXXFLAGS");
			for (const auto& definition : options.definitions) { flags.compile.push_back("-D" + definition); }
			AppendWords(flags.link, "LDFLAGS");
			return flags;
		}

		// The files `-l name` may stand for in the given directories.
		void AppendLibraries(std::vector<fs::path>& files, const std::vector<fs::path>& directories, const std::string& name)
		{
			std::error_code error;
			for (const auto& directory : directories)
			{
				for (const auto& file : { "lib" + name + ".dylib", "lib" + name + ".tbd", "lib" + name + ".so",
				                          "lib" + name + ".a", name + ".lib" })
				{
					if (fs::exists(directory / file, error))
					{
						files.push_back(fs::absolute(directory / file, error));
					}
				}
			}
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
			for (const auto& name : names) { AppendLibraries(files, directories, name); }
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
			const auto database = fs::path{ binary }.replace_extension(".pdb");
			if (fs::exists(staging / database.filename()))
			{
				fs::rename(staging / database.filename(), database, error);
			}
			fs::rename(staging / binary.filename(), binary, error);
			if (error)
			{
				return Fail("cannot write " + binary.string() + ": " + error.message());
			}
			return {};
		}

		// The object stays beside the binary: on macOS the binary's debug information points at it.
		Result<> Compile(
		    const CompilerEntry& compiler,
		    CompileRequest request,
		    const CacheSelection& cache,
		    const fs::path& binary,
		    const fs::path& stampFile,
		    BuildResult& report)
		{
			// Link in a private directory, then publish: a concurrent run never sees a partial binary.
			const auto staging = TemporarySibling(binary);
			std::error_code error;
			fs::create_directories(staging, error);
			if (error)
			{
				return Fail("cannot create " + staging.string() + ": " + error.message());
			}
			auto object = binary;
			object += ObjectSuffix;
			request.output = object;
			request.dependencyFile = staging / "headers.d";
			auto command = compiler.compile(request);
			Environment environment;
			const auto statisticsLog = staging / "cache.log";
			if (cache.entry != nullptr)
			{
				command.insert(command.begin(), cache.program.string());
				report.compilerCache = std::string{ cache.entry->descriptor.id.value };
				if (!cache.entry->statisticsVariable.empty())
				{
					environment[std::string{ cache.entry->statisticsVariable }] = statisticsLog.string();
				}
			}
			std::string printed;
			ANPCX_TRY(
			    code,
			    Run({ .arguments = command,
			          .environment = environment,
			          .capture = compiler.areHeadersOnStdout ? &printed : nullptr,
			          .output = OutputRouting::Stderr }));
			if ((cache.entry != nullptr) && (cache.entry->read != nullptr))
			{
				if (const auto log = ReadFile(statisticsLog))
				{
					report.statistics = cache.entry->read(*log);
				}
			}
			Json headers = Json::object();
			const auto read =
			    compiler.headers(compiler.areHeadersOnStdout ? printed : ReadFile(request.dependencyFile).value_or(""));
			for (const auto& header : read) { headers[header] = FileStamp(header); }
			for (const auto& library : LinkedFiles(request.linkFlags))
			{
				headers[library.string()] = FileStamp(library);
			}
			if (code == 0)
			{
				request.source = object;
				request.output = staging / binary.filename();
				ANPCX_TRY(linked, Run({ .arguments = compiler.link(request), .output = OutputRouting::Stderr }));
				code = linked;
			}
			const auto published = (code == 0) ? Publish(staging, binary) : Fail("compilation failed", ErrorKind::Failed);
			fs::remove_all(staging, error);
			ANPCX_CHECK(published);
			// With the headers unknown, nothing says when to rebuild: leave no stamp, so it is never reused.
			// A printed list does not name the source, so there empty means that it includes nothing.
			if (read.empty() && !compiler.areHeadersOnStdout)
			{
				fs::remove(stampFile, error);
				return {};
			}
			return WriteFile(stampFile, headers.dump());
		}
	}

	Result<BuildResult> DirectSystem::Build(const BuildRequest& request)
	{
		const auto* const single = std::get_if<SingleFile>(&request.source);
		if (single == nullptr)
		{
			return Fail("direct compilation builds single files", ErrorKind::NotImplemented);
		}
		ANPCX_TRY(source, ReadSource(single->file, single->packages));
		if (request.compiler.entry == nullptr)
		{
			return Fail("no compiler was chosen for " + single->file.string());
		}
		// Kept by the caller while the binary runs, so that `cache clean` waits for it.
		ANPCX_TRY(inUse, HoldCache());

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
		ANPCX_TRY(flags, CollectFlags(source, request, directory));

		const auto& compiler = *request.compiler.entry;
		const CompileRequest compile{ .compiler = request.compiler.program,
			                          .source = source.path,
			                          .language = source.language,
			                          .standard = source.manifest.standard,
			                          .buildType = request.options.configuration.buildType,
			                          .compileFlags = flags.compile,
			                          .linkFlags = flags.link };

		auto identity = std::string{ HostName() } + '\0' + CompilerStamp(compile.compiler) + '\0' + source.content;
		// The cache is not part of it: turning it off builds the same binary.
		auto arguments = compiler.compile(compile);
		const auto link = compiler.link(compile);
		arguments.insert(arguments.end(), link.begin(), link.end());
		for (const auto& argument : arguments)
		{
			identity += '\0';
			identity += argument;
		}
		const auto key = Sha256(identity).substr(0, IdentityLength);
		BuildResult report{ .buildDirectory = directory,
			                .executable = directory / ("app-" + key + std::string{ ExecutableSuffix }),
			                .lease = std::move(inUse) };
		const auto stampFile = directory / ("app-" + key + ".json");
		if (IsUpToDate(report.executable, stampFile))
		{
			return report;
		}
		ANPCX_CHECK(Compile(compiler, compile, request.cache, report.executable, stampFile, report));
		report.compile = CompileStatus::Compiled;
		return report;
	}
}
