#include <package/providers/nix/Nix.h>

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

		constexpr std::string_view Name{ "nix" };

		Result<fs::path> Program()
		{
			auto found = Which("nix");
			if (!found)
			{
				return Fail({ .message = "nix is not found on PATH", .code = "tool-not-found" });
			}
			return *found;
		}

		Result<std::vector<InstalledPrefix>> Prefixes(const PrepareRequest& request)
		{
			const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
			if (declared == nullptr)
			{
				return Fail("Nix installs what [dependencies] of anpcx.toml lists", ErrorKind::NotImplemented);
			}
			ANPCX_TRY(flake, SettingText(request.settings, Name, "flake"));
			std::vector<InstalledPrefix> installed;
			for (const auto& requirement : declared->packages)
			{
				if (!requirement.version.empty() && (requirement.version != "*"))
				{
					return Fail("a flake has one version of " + requirement.name + "; write \"*\" and pin the flake instead", ErrorKind::Usage);
				}
				ANPCX_TRY(program, Program());
				std::vector<std::string> command{ program.string(),
					                              "--extra-experimental-features",
					                              "nix-command flakes",
					                              "build",
					                              "--no-link",
					                              "--print-out-paths",
					                              (flake.empty() ? std::string{ "nixpkgs" } : flake) + "#" + requirement.name + "^*" };
				if (request.network == NetworkPolicy::Offline)
				{
					command.emplace_back("--offline");
				}
				std::string output;
				ANPCX_CHECK(RunManager(command, {}, &output));
				// One line for each output of the package: the headers and the libraries are apart.
				std::istringstream lines{ output };
				for (std::string line; std::getline(lines, line);)
				{
					installed.push_back({ .directory = line, .modules = PrefixModules(line), .package = requirement.name });
				}
			}
			return installed;
		}

		Result<std::size_t> Install(const PrepareRequest& request)
		{
			ANPCX_TRY(installed, Prefixes(request));
			return installed.size();
		}

		Result<PackageEnvironment> EnvironmentNix(const PrepareRequest& request)
		{
			ANPCX_TRY(installed, Prefixes(request));
			if (installed.empty())
			{
				return PackageEnvironment{};
			}
			return UsePrefixes(request, installed);
		}
	}

	// Nothing is locked here; this installs what the next build would.
	Result<std::optional<SyncResult>> NixProvider::Sync(const SyncRequest& request)
	{
		ANPCX_TRY(count, Install(request));
		return SyncResult{ .dependencies = count, .status = EnvironmentStatus::Installed };
	}

	Result<PackageEnvironment> NixProvider::Prepare(const PrepareRequest& request)
	{
		return EnvironmentNix(request);
	}

	Result<int> NixProvider::Tool(const ProviderSettings& settings, const std::span<const std::string> arguments)
	{
		ANPCX_TRY(program, Program());
		ANPCX_TRY(environment, SettingEnvironment(settings, Name, {}));
		std::vector<std::string> command{ program.string() };
		command.insert(command.end(), arguments.begin(), arguments.end());
		return Run({ .arguments = command, .environment = { environment.begin(), environment.end() } });
	}

	bool NixProvider::IsAvailable()
	{
		return Program().has_value();
	}
}
