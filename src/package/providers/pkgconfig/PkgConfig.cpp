#include <package/providers/pkgconfig/PkgConfig.h>

#include <package/Settings.h>
#include <platform/Host.h>
#include <platform/Process.h>

#include <algorithm>
#include <utility>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;

		constexpr std::array ReservedVariables{ std::string_view{ "PKG_CONFIG_PATH" } };
		constexpr std::string_view Name{ "pkg-config" };
		const std::string Separator{ (CurrentHost() == HostOS::Windows) ? ";" : ":" };

		std::optional<fs::path> FindProgram()
		{
			const auto found = Which("pkg-config");
			return found ? found : Which("pkgconf");
		}

		// "1.2" is a minimum, as pkg-config files are usually asked for; an operator is kept.
		Result<std::vector<std::string>> Query(const Requirement& requirement)
		{
			std::vector<std::string> words{ requirement.name };
			const auto& version = requirement.version;
			if (version.empty() || (version == "*"))
			{
				return words;
			}
			const auto digits = version.find_first_of("0123456789");
			auto operation = version.substr(0, digits);
			std::erase(operation, ' ');
			auto text = version.substr((digits == std::string::npos) ? version.size() : digits);
			constexpr std::array<std::string_view, 5> Operations{ ">=", "<=", "=", "<", ">" };
			if (text.empty() || text.find_first_of("*<>=~^ ,|") != std::string::npos ||
			    (!operation.empty() && !std::ranges::contains(Operations, operation)))
			{
				return Fail("pkg-config takes a version like 1.2, >=1.2 or *, not " + version + " (for " + requirement.name + ")", ErrorKind::Usage);
			}
			words.push_back(operation.empty() ? ">=" : operation);
			words.push_back(std::move(text));
			return words;
		}

		struct Setup
		{
			fs::path program;
			Environment environment;
			bool isStatic{ false };
		};

		Result<Setup> Prepared(const PrepareRequest& request)
		{
			static constexpr std::array<std::string_view, 2> Own{ "path", "static" };
			ANPCX_CHECK(CheckKeys(request.settings, Name, Own));
			Setup setup;
			ANPCX_TRY(variables, SettingEnvironment(request.settings, Name, ReservedVariables));
			setup.environment = { variables.begin(), variables.end() };
			if (const auto found = request.settings.find("static"); found != request.settings.end())
			{
				if (!found->is_boolean())
				{
					return BadSetting(Name, "static takes true or false");
				}
				setup.isStatic = found->get<bool>();
			}
			ANPCX_TRY(paths, SettingList(request.settings, Name, "path"));
			std::string joined;
			for (const auto& path : paths)
			{
				const auto absolute = fs::path{ path }.is_absolute() ? fs::path{ path } : request.root / path;
				joined += (joined.empty() ? "" : Separator) + absolute.string();
			}
			if (const auto inherited = GetEnvironment("PKG_CONFIG_PATH"); !inherited.empty())
			{
				joined += (joined.empty() ? "" : Separator) + inherited;
			}
			if (!joined.empty())
			{
				setup.environment["PKG_CONFIG_PATH"] = joined;
			}
			const auto program = FindProgram();
			if (!program)
			{
				return Fail({ .message = "pkg-config is not found on PATH", .code = "tool-not-found" });
			}
			setup.program = *program;
			return setup;
		}

		Result<std::vector<std::string>> Ask(const Setup& setup, const std::string_view what, const std::vector<std::string>& modules)
		{
			std::vector<std::string> command{ setup.program.string(), "--print-errors", std::string{ what } };
			if (setup.isStatic)
			{
				command.emplace_back("--static");
			}
			command.insert(command.end(), modules.begin(), modules.end());
			std::string output;
			ANPCX_TRY(code, Run({ .arguments = command, .environment = setup.environment, .capture = &output, .areErrorsCaptured = true }));
			if (code != 0)
			{
				return Fail(
				    "pkg-config cannot resolve the dependencies: " + output +
				        "install the library with your system's package manager, or name the directory of its .pc file "
				        "in "
				        "[providers.pkg-config] path",
				    ErrorKind::Failed);
			}
			return SplitPkgConfigOutput(output);
		}

		Result<std::vector<std::string>> Modules(const PrepareRequest& request)
		{
			const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
			if (declared == nullptr)
			{
				return Fail("pkg-config has no manifest of its own; list its modules under [dependencies]", ErrorKind::NotImplemented);
			}
			ANPCX_CHECK(CheckResolution(request));
			std::vector<std::string> modules;
			for (const auto& requirement : declared->packages)
			{
				ANPCX_TRY(words, Query(requirement));
				modules.insert(modules.end(), words.begin(), words.end());
			}
			return modules;
		}
	}

	std::vector<std::string> SplitPkgConfigOutput(const std::string_view text)
	{
		std::vector<std::string> words;
		std::string word;
		auto quote = '\0';
		for (std::size_t i{ 0 }; i < text.size(); ++i)
		{
			const auto c = text[i];
			if ((c == '\\') && (i + 1 < text.size()) && (quote != '\''))
			{
				word += text[++i];
			}
			else if (quote != '\0')
			{
				if (c == quote)
				{
					quote = '\0';
				}
				else
				{
					word += c;
				}
			}
			else if ((c == '"') || (c == '\''))
			{
				quote = c;
			}
			else if ((c == ' ') || (c == '\n') || (c == '\r') || (c == '\t'))
			{
				if (!word.empty())
				{
					words.push_back(std::exchange(word, {}));
				}
			}
			else
			{
				word += c;
			}
		}
		if (!word.empty())
		{
			words.push_back(std::move(word));
		}
		return words;
	}

	Result<PackageEnvironment> PkgConfigProvider::Prepare(const PrepareRequest& request)
	{
		ANPCX_TRY(setup, Prepared(request));
		ANPCX_TRY(modules, Modules(request));
		PackageEnvironment environment;
		if (modules.empty())
		{
			return environment;
		}
		if (KindOf(request.integration) != IntegrationKind::CompilerFlags)
		{
			return Fail("pkg-config gives compiler flags only", ErrorKind::NotImplemented);
		}
		ANPCX_TRY(compile, Ask(setup, "--cflags", modules));
		ANPCX_TRY(link, Ask(setup, "--libs", modules));
		environment.integration = CompilerFlags{ .compile = std::move(compile), .link = std::move(link) };
		return environment;
	}

	// Nothing is installed; this says whether every module can be found.
	Result<std::optional<SyncResult>> PkgConfigProvider::Sync(const SyncRequest& request)
	{
		const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
		if (declared == nullptr)
		{
			return std::optional<SyncResult>{};
		}
		ANPCX_TRY(setup, Prepared(request));
		ANPCX_TRY(modules, Modules(request));
		if (!modules.empty())
		{
			ANPCX_CHECK(Ask(setup, "--cflags", modules));
		}
		return SyncResult{ .dependencies = declared->packages.size(), .status = EnvironmentStatus::Reused };
	}

	Result<int> PkgConfigProvider::Tool(const ProviderSettings& settings, const std::span<const std::string> arguments)
	{
		const auto program = FindProgram();
		if (!program)
		{
			return Fail({ .message = "pkg-config is not found on PATH", .code = "tool-not-found" });
		}
		ANPCX_TRY(environment, SettingEnvironment(settings, Name, ReservedVariables));
		std::vector<std::string> command{ program->string() };
		command.insert(command.end(), arguments.begin(), arguments.end());
		return Run({ .arguments = command, .environment = { environment.begin(), environment.end() } });
	}

	bool PkgConfigProvider::IsAvailable()
	{
		return FindProgram().has_value();
	}
}
