#include <package/providers/conda/Conda.h>

#include <package/Settings.h>
#include <platform/FileSystem.h>
#include <platform/Process.h>
#include <prefix/Prefix.h>

#include <nlohmann/json.hpp>

#include <sstream>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;

		constexpr std::string_view Name{ "conda" };

		Result<fs::path> Program()
		{
			auto found = Which("micromamba");
			found = found ? found : Which("mamba");
			found = found ? found : Which("conda");
			if (!found)
			{
				return Fail({ .message = "micromamba is not found on PATH", .code = "tool-not-found" });
			}
			return *found;
		}

		// "1.2" means 1.2.*, as conda reads it; an operator is kept.
		std::string Spec(const Requirement& requirement)
		{
			const auto& version = requirement.version;
			if (version.empty() || (version == "*"))
			{
				return requirement.name;
			}
			const auto hasOperator = version.find_first_of("<>=!~") == 0;
			return requirement.name + (hasOperator ? "" : "=") + version;
		}

		Result<std::size_t> Install(const PrepareRequest& request)
		{
			const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
			if (declared == nullptr)
			{
				return Fail("conda installs what [dependencies] of anpcx.toml lists", ErrorKind::NotImplemented);
			}
			if (declared->packages.empty())
			{
				return 0;
			}
			ANPCX_TRY(channels, SettingList(request.settings, Name, "channels"));
			if (channels.empty())
			{
				channels.emplace_back("conda-forge");
			}
			ANPCX_TRY(program, Program());
			ANPCX_TRY(variables, SettingEnvironment(request.settings, Name, {}));
			std::vector<std::string> command{
				program.string(),     "create", "--yes", "--prefix", (request.directory / "env").string(),
				"--override-channels"
			};
			for (const auto& channel : channels) { command.insert(command.end(), { "--channel", channel }); }
			if (request.network == NetworkPolicy::Offline)
			{
				command.emplace_back("--offline");
			}
			for (const auto& requirement : declared->packages) { command.push_back(Spec(requirement)); }
			// The same command over an environment that is there would only spend time.
			std::string stamp;
			for (const auto& word : command) { stamp += word + "\n"; }
			const auto stampFile = request.directory / "anpcx-conda.stamp";
			std::error_code error;
			const auto isKept = (request.reuse != ReusePolicy::Refresh) &&
			    fs::exists(request.directory / "env/conda-meta", error) && (ReadFile(stampFile) == stamp);
			if (!isKept)
			{
				fs::remove(stampFile, error);
				fs::remove_all(request.directory / "env", error);
				ANPCX_CHECK(RunManager(command, { variables.begin(), variables.end() }));
				ANPCX_CHECK(WriteFile(stampFile, stamp));
			}
			return declared->packages.size();
		}

		Result<PackageEnvironment> EnvironmentConda(const PrepareRequest& request)
		{
			ANPCX_TRY(count, Install(request));
			if (count == 0)
			{
				return PackageEnvironment{};
			}
			const auto prefix = request.directory / "env";
			std::vector<InstalledPrefix> installed;
			for (const auto& requirement : std::get<DeclaredRequirements>(request.source).packages)
			{
				const std::vector<std::string> name{ requirement.name };
				installed.push_back({ .directory = prefix, .modules = CondaModules(prefix, name), .package = requirement.name });
			}
			return UsePrefixes(request, installed);
		}
	}

	// Nothing is locked here; this installs what the next build would.
	Result<std::optional<SyncResult>> CondaProvider::Sync(const SyncRequest& request)
	{
		ANPCX_TRY(count, Install(request));
		return SyncResult{ .dependencies = count, .status = EnvironmentStatus::Installed };
	}

	Result<PackageEnvironment> CondaProvider::Prepare(const PrepareRequest& request)
	{
		return EnvironmentConda(request);
	}

	Result<int> CondaProvider::Tool(const ProviderSettings& settings, const std::span<const std::string> arguments)
	{
		ANPCX_TRY(program, Program());
		ANPCX_TRY(environment, SettingEnvironment(settings, Name, {}));
		std::vector<std::string> command{ program.string() };
		command.insert(command.end(), arguments.begin(), arguments.end());
		return Run({ .arguments = command, .environment = { environment.begin(), environment.end() } });
	}

	bool CondaProvider::IsAvailable()
	{
		return Program().has_value();
	}
}
