#include <package/providers/xrepo/Xrepo.h>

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

		constexpr std::string_view Name{ "xrepo" };

		Result<fs::path> Program()
		{
			auto found = Which("xrepo");
			if (!found)
			{
				return Fail({ .message = "xrepo is not found on PATH", .code = "tool-not-found" });
			}
			return *found;
		}

		std::vector<std::string> Command(const fs::path& program, const std::vector<std::string>& verb, const Requirement& requirement)
		{
			std::vector<std::string> command{ program.string() };
			command.insert(command.end(), verb.begin(), verb.end());
			// "name version" is one argument of xrepo's.
			const auto isAny = requirement.version.empty() || (requirement.version == "*");
			command.push_back(isAny ? requirement.name : requirement.name + " " + requirement.version);
			return command;
		}

		Result<std::size_t> Install(const PrepareRequest& request)
		{
			const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
			if (declared == nullptr)
			{
				return Fail("xrepo installs what [dependencies] of anpcx.toml lists", ErrorKind::NotImplemented);
			}
			for (const auto& requirement : declared->packages)
			{
				ANPCX_TRY(program, Program());
				ANPCX_CHECK(RunManager(Command(program, { "install", "--yes" }, requirement)));
			}
			return declared->packages.size();
		}

		Result<PackageEnvironment> EnvironmentXrepo(const PrepareRequest& request)
		{
			ANPCX_TRY(count, Install(request));
			if (count == 0)
			{
				return PackageEnvironment{};
			}
			if (KindOf(request.integration) != IntegrationKind::CompilerFlags)
			{
				return Fail("xrepo gives compiler flags only", ErrorKind::NotImplemented);
			}
			ANPCX_TRY(program, Program());
			CompilerFlags flags;
			for (const auto& requirement : std::get<DeclaredRequirements>(request.source).packages)
			{
				std::string output;
				ANPCX_CHECK(RunManager(Command(program, { "fetch", "--cflags", "--ldflags" }, requirement), {}, &output));
				// Colour codes would become arguments.
				for (std::size_t at{ 0 }; (at = output.find('\x1b')) != std::string::npos;)
				{
					output.erase(at, output.find('m', at) - at + 1);
				}
				for (std::size_t start{ 0 }; (start = output.find_first_not_of(" \r\n\t", start)) != std::string::npos;)
				{
					const auto end = std::min(output.find_first_of(" \r\n\t", start), output.size());
					const auto word = output.substr(start, end - start);
					const auto isLink = word.starts_with("-l") || word.starts_with("-L") || word.starts_with("-Wl,") ||
					    (word == "-framework");
					(isLink ? flags.link : flags.compile).push_back(word);
					start = end;
				}
			}
			return PackageEnvironment{ .integration = std::move(flags) };
		}
	}

	// Nothing is locked here; this installs what the next build would.
	Result<std::optional<SyncResult>> XrepoProvider::Sync(const SyncRequest& request)
	{
		ANPCX_TRY(count, Install(request));
		return SyncResult{ .dependencies = count, .status = EnvironmentStatus::Installed };
	}

	Result<PackageEnvironment> XrepoProvider::Prepare(const PrepareRequest& request)
	{
		return EnvironmentXrepo(request);
	}

	Result<int> XrepoProvider::Tool(const ProviderSettings& settings, const std::span<const std::string> arguments)
	{
		ANPCX_TRY(program, Program());
		ANPCX_TRY(environment, SettingEnvironment(settings, Name, {}));
		std::vector<std::string> command{ program.string() };
		command.insert(command.end(), arguments.begin(), arguments.end());
		return Run({ .arguments = command, .environment = { environment.begin(), environment.end() } });
	}

	bool XrepoProvider::IsAvailable()
	{
		return Program().has_value();
	}
}
