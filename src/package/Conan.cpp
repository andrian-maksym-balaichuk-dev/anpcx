#include <anpcx/package/Conan.h>

#include <anpcx/core/Sha256.h>
#include <anpcx/system/FileSystem.h>
#include <anpcx/system/Process.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <optional>

namespace Anpcx
{
	namespace
	{
		namespace Fs = std::filesystem;
		using Json = nlohmann::json;

		Fs::path ConanHome()
		{
			const auto home = GetEnvironment("CONAN_HOME");
			return home.empty() ? Fs::path{ GetEnvironment("HOME") } / ".conan2" : Fs::path{ home };
		}

		Result<Fs::path> FindConan()
		{
			const auto conan = Which("conan");
			if (!conan)
			{
				return Fail("dependencies need Conan 2 (not found on PATH): https://docs.conan.io/2/installation.html");
			}
			if (!Fs::exists(ConanHome() / "profiles/default"))
			{
				return Fail("Conan has no default profile. Create one with: conan profile detect");
			}
			return *conan;
		}

		void AppendSettings(std::vector<std::string>& arguments, const DependencyRequest& request)
		{
			arguments.insert(arguments.end(), { "-s", "build_type=" + request.buildType });
			if (request.standard != 0)
			{
				arguments.insert(arguments.end(), { "-s", "compiler.cppstd=" + std::to_string(request.standard) });
			}
			if (request.isOffline)
			{
				arguments.emplace_back("--no-remote");
			}
		}

		// Every input that can change what `conan install` produces.
		std::string InputKey(const DependencyRequest& request, const std::string& recipe, const Fs::path& conan)
		{
			std::string key;
			for (const auto& part :
			     { recipe, ReadFile(request.lockfile).value_or(""), request.buildType, std::to_string(request.standard),
			       FileStamp(conan), ConanHome().string(), ReadFile(ConanHome() / "profiles/default").value_or(""),
			       GetEnvironment("CC"), GetEnvironment("CXX"), std::string{ request.isLocked ? "locked" : "" } })
			{
				key += part + '\0';
			}
			return Sha256(key);
		}

		// The result of the previous install, if it was made from the same inputs and still exists.
		std::optional<Dependencies> LoadPrevious(const Fs::path& stampFile, const std::string& key)
		{
			const auto stamp = Json::parse(ReadFile(stampFile).value_or(""), nullptr, false);
			if (stamp.is_discarded() || (stamp.value("key", "") != key) || !Fs::exists(stamp.value("toolchain", "")))
			{
				return std::nullopt;
			}
			const auto isPresent = [](const Json& folder) { return Fs::exists(folder.get<std::string>()); };
			if (!std::ranges::all_of(stamp.at("folders"), isPresent))
			{
				return std::nullopt;
			}
			Dependencies dependencies{ .toolchain = stamp.at("toolchain").get<std::string>() };
			for (const auto& entry : stamp.at("direct"))
			{
				dependencies.direct.push_back({ .findName = entry.at(0), .target = entry.at(1) });
			}
			return dependencies;
		}

		std::vector<std::string> InstallArguments(const DependencyRequest& request, const std::string& recipe, const Fs::path& conan)
		{
			std::vector<std::string> arguments{ conan.string(), "install", request.conanfile.string(),
				                                "--output-folder=" + request.output.string(), "--build=missing", "--format=json",
				                                // never write CMakeUserPresets.json into the source tree
				                                "-c", "tools.cmake.cmaketoolchain:user_presets=" };
			for (const auto* const generator : { "CMakeDeps", "CMakeToolchain" })
			{
				if (!recipe.contains(generator))
				{
					arguments.insert(arguments.end(), { "-g", generator });
				}
			}
			AppendSettings(arguments, request);
			if (Fs::exists(request.lockfile))
			{
				arguments.push_back("--lockfile=" + request.lockfile.string());
				if (!request.isLocked)
				{
					arguments.emplace_back("--lockfile-partial");
				}
			}
			if (request.isWritingLock && !request.isLocked)
			{
				arguments.push_back("--lockfile-out=" + request.lockfile.string());
			}
			return arguments;
		}

		DependencyTarget ToTarget(const Json& node)
		{
			const auto reference = node.value("ref", "");
			const auto name = reference.substr(0, reference.find('/'));
			DependencyTarget target{ .findName = name, .target = name + "::" + name };
			const auto& properties = node.at("cpp_info").at("root").at("properties");
			if (properties.is_object())
			{
				target.findName = properties.value("cmake_file_name", target.findName);
				target.target = properties.value("cmake_target_name", target.target);
			}
			return target;
		}

		Fs::path FindToolchain(const Fs::path& output)
		{
			std::error_code error;
			for (Fs::recursive_directory_iterator it{ output, error }, end; !error && (it != end); it.increment(error))
			{
				if (it->path().filename() == "conan_toolchain.cmake")
				{
					return it->path();
				}
			}
			return {};
		}

		// Returns the dependencies and the package folders they live in.
		Result<std::pair<Dependencies, Json>> ReadGraph(const std::string& output)
		{
			const auto graph = Json::parse(output, nullptr, false);
			if (graph.is_discarded() || !graph.contains("graph"))
			{
				return Fail("unexpected output from conan install");
			}
			const auto& nodes = graph.at("graph").at("nodes");
			Dependencies dependencies{ .isFreshInstall = true };
			Json folders = Json::array();
			for (const auto& [id, node] : nodes.items())
			{
				if ((id != "0") && node.at("package_folder").is_string())
				{
					folders.push_back(node.at("package_folder"));
				}
			}
			for (const auto& [id, edge] : nodes.at("0").at("dependencies").items())
			{
				if (edge.value("direct", false) && !edge.value("build", false))
				{
					dependencies.direct.push_back(ToTarget(nodes.at(id)));
				}
			}
			return std::pair{ dependencies, folders };
		}
	}

	Result<Dependencies> InstallDependencies(const DependencyRequest& request)
	{
		ANPCX_TRY(conan, FindConan());
		if (request.isLocked && !Fs::exists(request.lockfile))
		{
			return Fail("--locked needs " + request.lockfile.string() + "; create it with `anpcx lock`");
		}
		const auto recipe = ReadFile(request.conanfile);
		if (!recipe)
		{
			return Fail("cannot read " + request.conanfile.string());
		}
		const auto stampFile = request.output / "anpcx-deps.json";
		if (!request.isForced)
		{
			if (auto previous = LoadPrevious(stampFile, InputKey(request, *recipe, conan)))
			{
				return *previous;
			}
		}
		std::string output;
		ANPCX_TRY(code, Run({ .arguments = InstallArguments(request, *recipe, conan), .capture = &output }));
		if (code != 0)
		{
			return Fail("conan install failed (see its output above)", ErrorKind::Failed);
		}
		ANPCX_TRY(graph, ReadGraph(output));
		auto& [dependencies, folders] = graph;
		dependencies.toolchain = FindToolchain(request.output);
		if (dependencies.toolchain.empty())
		{
			return Fail("conan did not generate conan_toolchain.cmake");
		}
		Json direct = Json::array();
		for (const auto& target : dependencies.direct) { direct.push_back({ target.findName, target.target }); }
		// The key is taken again: the install may have written the lockfile.
		const Json stamp{ { "key", InputKey(request, *recipe, conan) },
			              { "toolchain", dependencies.toolchain.string() },
			              { "folders", folders },
			              { "direct", direct } };
		ANPCX_CHECK(WriteFile(stampFile, stamp.dump()));
		return dependencies;
	}

	Result<> LockDependencies(const DependencyRequest& request, const bool isKeepingPins)
	{
		ANPCX_TRY(conan, FindConan());
		std::vector<std::string> arguments{ conan.string(), "lock", "create", request.conanfile.string(),
			                                "--lockfile-out=" + request.lockfile.string() };
		AppendSettings(arguments, request);
		if (isKeepingPins && Fs::exists(request.lockfile))
		{
			arguments.insert(arguments.end(), { "--lockfile=" + request.lockfile.string(), "--lockfile-partial" });
		}
		ANPCX_TRY(code, Run({ .arguments = arguments, .isStdoutToStderr = true }));
		if (code != 0)
		{
			return Fail("conan lock create failed (see its output above)", ErrorKind::Failed);
		}
		return {};
	}
}
