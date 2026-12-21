#include <package/providers/pixi/Pixi.h>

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

		constexpr std::string_view Name{ "pixi" };

		Result<fs::path> Program()
		{
			auto found = Which("pixi");
			if (!found)
			{
				return Fail({ .message = "pixi is not found on PATH", .code = "tool-not-found" });
			}
			return *found;
		}

		Result<std::size_t> Install(const PrepareRequest& request)
		{
			const auto* const native = std::get_if<NativeManifest>(&request.source);
			if (native == nullptr)
			{
				const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
				if ((declared != nullptr) && !declared->packages.empty())
				{
					return Fail("pixi installs what pixi.toml lists; [dependencies] of anpcx.toml take --provider conda", ErrorKind::NotImplemented);
				}
				return 0;
			}
			ANPCX_TRY(program, Program());
			std::vector<std::string> command{ program.string(), "install", "--manifest-path",
				                              (request.root / "pixi.toml").string() };
			if (request.network == NetworkPolicy::Offline)
			{
				command.emplace_back("--offline");
			}
			ANPCX_CHECK(RunManager(command));
			return 1;
		}

		Result<PackageEnvironment> EnvironmentPixi(const PrepareRequest& request)
		{
			ANPCX_TRY(count, Install(request));
			if (count == 0)
			{
				return PackageEnvironment{};
			}
			ANPCX_TRY(program, Program());
			std::string listed;
			ANPCX_CHECK(RunManager(
			    { program.string(), "list", "--explicit", "--json", "--manifest-path", (request.root / "pixi.toml").string() },
			    {}, &listed));
			const auto packages = nlohmann::json::parse(listed, nullptr, false);
			std::vector<std::string> names;
			for (const auto& package : packages.is_array() ? packages : nlohmann::json::array())
			{
				names.push_back(package.value("name", std::string{}));
			}
			const auto prefix = request.root / ".pixi/envs/default";
			const std::vector<InstalledPrefix> installed{ { .directory = prefix, .modules = CondaModules(prefix, names) } };
			return UsePrefixes(request, installed);
		}
	}

	// Nothing is locked here; this installs what the next build would.
	Result<std::optional<SyncResult>> PixiProvider::Sync(const SyncRequest& request)
	{
		ANPCX_TRY(count, Install(request));
		return SyncResult{ .dependencies = count, .status = EnvironmentStatus::Installed };
	}

	Result<PackageEnvironment> PixiProvider::Prepare(const PrepareRequest& request)
	{
		return EnvironmentPixi(request);
	}

	Result<int> PixiProvider::Tool(const ProviderSettings& settings, const std::span<const std::string> arguments)
	{
		ANPCX_TRY(program, Program());
		ANPCX_TRY(environment, SettingEnvironment(settings, Name, {}));
		std::vector<std::string> command{ program.string() };
		command.insert(command.end(), arguments.begin(), arguments.end());
		return Run({ .arguments = command, .environment = { environment.begin(), environment.end() } });
	}

	bool PixiProvider::IsAvailable()
	{
		return Program().has_value();
	}
}
