#include <package/providers/spack/Spack.h>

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

		constexpr std::string_view Name{ "spack" };

		Result<fs::path> Program()
		{
			auto found = Which("spack");
			if (!found)
			{
				return Fail({ .message = "spack is not found on PATH", .code = "tool-not-found" });
			}
			return *found;
		}

		std::string Spec(const Requirement& requirement)
		{
			const auto isAny = requirement.version.empty() || (requirement.version == "*");
			return isAny ? requirement.name : requirement.name + "@" + requirement.version;
		}

		Result<std::vector<InstalledPrefix>> Prefixes(const PrepareRequest& request)
		{
			const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
			if (declared == nullptr)
			{
				return Fail("Spack installs what [dependencies] of anpcx.toml lists", ErrorKind::NotImplemented);
			}
			std::vector<InstalledPrefix> installed;
			for (const auto& requirement : declared->packages)
			{
				ANPCX_TRY(program, Program());
				ANPCX_CHECK(RunManager({ program.string(), "install", Spec(requirement) }));
				std::string output;
				ANPCX_CHECK(RunManager({ program.string(), "location", "--install-dir", Spec(requirement) }, {}, &output));
				const fs::path prefix{ output.substr(0, output.find_last_not_of("\r\n") + 1) };
				installed.push_back({ .directory = prefix, .modules = PrefixModules(prefix), .package = requirement.name });
			}
			return installed;
		}

		Result<std::size_t> Install(const PrepareRequest& request)
		{
			ANPCX_TRY(installed, Prefixes(request));
			return installed.size();
		}

		Result<PackageEnvironment> EnvironmentSpack(const PrepareRequest& request)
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
	Result<std::optional<SyncResult>> SpackProvider::Sync(const SyncRequest& request)
	{
		ANPCX_TRY(count, Install(request));
		return SyncResult{ .dependencies = count, .status = EnvironmentStatus::Installed };
	}

	Result<PackageEnvironment> SpackProvider::Prepare(const PrepareRequest& request)
	{
		return EnvironmentSpack(request);
	}

	Result<int> SpackProvider::Tool(const ProviderSettings& settings, const std::span<const std::string> arguments)
	{
		ANPCX_TRY(program, Program());
		ANPCX_TRY(environment, SettingEnvironment(settings, Name, {}));
		std::vector<std::string> command{ program.string() };
		command.insert(command.end(), arguments.begin(), arguments.end());
		return Run({ .arguments = command, .environment = { environment.begin(), environment.end() } });
	}

	bool SpackProvider::IsAvailable()
	{
		return Program().has_value();
	}
}
