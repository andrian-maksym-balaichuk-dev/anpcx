#include <cli/Options.h>

#include <cli/Tools.h>
#include <composition/Registry.h>

#include <algorithm>
#include <array>
#include <charconv>

namespace anpcx
{
	namespace
	{
		// These spell other options elsewhere, so they are topics only after `why`.
		bool ApplyTopic(Options& options, const std::string_view argument)
		{
			constexpr std::array Topics{ "--provider",      "--compiler", "--generator", "--system",
				                         "--configuration", "--cache",    "--rebuild" };
			if (options.words.empty() || (options.words.front() != "why") || !std::ranges::contains(Topics, argument))
			{
				return false;
			}
			options.topic = argument.substr(2);
			return true;
		}

		// The switches that only say yes to one command.
		using Flag = std::pair<std::string_view, bool Options::*>;
		constexpr std::array Flags{ Flag{ "--check", &Options::isCheckOnly }, Flag{ "--all", &Options::isEverything },
			                        Flag{ "--dry-run", &Options::isDryRun }, Flag{ "--wait", &Options::isWaiting }, Flag{ "--build", &Options::isBuildWanted },
			                        Flag{ "--global", &Options::isGlobal } };

		bool ApplySwitch(Options& options, const std::string_view argument)
		{
			auto& build = options.build;
			if ((argument == "--release") || (argument == "--debug"))
			{
				build.configuration.buildType = (argument == "--release") ? BuildType::Release : BuildType::Debug;
			}
			else if (argument == "--json")
			{
				options.format = OutputFormat::Json;
			}
			else if (argument == "--no-sync")
			{
				options.sync = SyncPolicy::None;
			}
			else if ((argument == "--locked") || (argument == "--frozen"))
			{
				build.policies.lock = LockPolicy::Locked;
				if (argument == "--frozen")
				{
					build.policies.network = NetworkPolicy::Offline;
				}
			}
			else if (argument == "--offline")
			{
				build.policies.network = NetworkPolicy::Offline;
			}
			else if (argument == "--invert")
			{
				options.tree.isInverted = true;
			}
			else if ((argument == "--dependencies") || (argument == "--memory"))
			{
				options.focus = argument.substr(2);
			}
			else if (const auto* const flag = std::ranges::find(Flags, argument, &Flag::first); flag != Flags.end())
			{
				options.*(flag->second) = true;
			}
			else if (argument == "--refresh")
			{
				build.policies.reuse = ReusePolicy::Refresh;
			}
			else if (argument == "--no-cache")
			{
				build.policies.compilerCache = CachePolicy::Disabled;
			}
			else if ((argument == "-h") || (argument == "--help"))
			{
				options.words.insert(options.words.begin(), "help");
			}
			else if ((argument == "--version") && (options.words != std::vector<std::string>{ "self", "update" }))
			{
				options.words.insert(options.words.begin(), "version");
			}
			else
			{
				return false;
			}
			return true;
		}

		bool IsValueOption(const std::string_view argument)
		{
			return (argument == "--preset") || (argument == "--target") || (argument == "--build-dir") ||
			    (argument == "--with") || (argument == "--provider") || (argument == "--system") ||
			    (argument == "--mode") || (argument == "--compiler-cache") || (argument == "--generator") ||
			    (argument == "--depth") || (argument == "--package") || (argument == "--runs") ||
			    (argument == "--warmup") || (argument == "--scenario") || (argument == "--compare") ||
			    (argument == "--touch") || (argument == "--apply") || (argument == "--version") ||
			    (argument == "--save") || (argument == "--baseline") || (argument == "--prefix") ||
			    (argument == "--target-triple") || (argument == "--resolution") ||
			    (argument == "--env") || (argument == "--compiler") || (argument == "-j");
		}

		// The options that only keep their text.
		using TextValue = std::pair<std::string_view, std::string Options::*>;
		constexpr std::array TextValues{
			TextValue{ "--scenario", &Options::scenario },     TextValue{ "--compare", &Options::compare },
			TextValue{ "--touch", &Options::touch },           TextValue{ "--apply", &Options::apply },
			TextValue{ "--version", &Options::wantedVersion }, TextValue{ "--save", &Options::save },
			TextValue{ "--baseline", &Options::baseline },     TextValue{ "--prefix", &Options::prefix }
		};

		Result<BuildOwner> ParseMode(const std::string_view value)
		{
			if ((value != "legacy") && (value != "native"))
			{
				return Fail("--mode is legacy or native", ErrorKind::Usage);
			}
			return (value == "native") ? BuildOwner::Native : BuildOwner::Legacy;
		}

		Result<ResolutionMode> ParseResolution(const std::string_view value)
		{
			const auto mode = ParseResolutionMode(value);
			if (!mode)
			{
				return Fail("--resolution is compatible, newest or exact", ErrorKind::Usage);
			}
			return *mode;
		}

		// The options that take a positive number.
		Result<> ApplyNumber(Options& options, const std::string_view argument, const std::string& value)
		{
			auto& build = options.build;
			auto number = 0;
			// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): from_chars takes a pointer range
			const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
			// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): the end of the same range
			if ((error != std::errc{}) || (end != value.data() + value.size()) || (number < ((argument == "--warmup") ? 0 : 1)))
			{
				return Fail(std::string{ argument } + " needs a positive number", ErrorKind::Usage);
			}
			if (argument == "--depth")
			{
				options.tree.depth = static_cast<std::size_t>(number);
			}
			else if (argument == "--runs")
			{
				options.runs = static_cast<std::size_t>(number);
			}
			else if (argument == "--warmup")
			{
				options.warmup = static_cast<std::size_t>(number);
			}
			else
			{
				build.configuration.jobs = static_cast<Jobs>(number);
			}
			return {};
		}

		Result<> ApplyValue(Options& options, const std::string_view argument, const std::string& value)
		{
			auto& build = options.build;
			if (argument == "--preset")
			{
				build.preset = value;
			}
			else if (argument == "--target-triple")
			{
				build.triple = value;
			}
			else if (argument == "--target")
			{
				build.target = value;
			}
			else if (argument == "--build-dir")
			{
				build.buildDirectory = value;
			}
			else if (argument == "--provider")
			{
				build.components.provider = value;
			}
			else if (argument == "--system")
			{
				build.components.system = value;
			}
			else if (argument == "--env")
			{
				build.environmentName = value;
			}
			else if (argument == "--compiler")
			{
				build.compiler = value;
			}
			else if (argument == "--compiler-cache")
			{
				build.components.cache = value;
			}
			else if (argument == "--generator")
			{
				build.components.generator = value;
			}
			else if (argument == "--mode")
			{
				ANPCX_TRY(mode, ParseMode(value));
				build.mode = mode;
			}
			else if (argument == "--resolution")
			{
				ANPCX_TRY(mode, ParseResolution(value));
				build.policies.resolution = mode;
			}
			else if (argument == "--with")
			{
				options.packages.push_back(value);
			}
			else if (argument == "--package")
			{
				options.tree.package = value;
			}
			else if (const auto* const text = std::ranges::find(TextValues, argument, &TextValue::first);
			         text != TextValues.end())
			{
				options.*(text->second) = value;
			}
			else
			{
				return ApplyNumber(options, argument, value);
			}
			return {};
		}
	}

	Result<Options> ParseOptions(const std::span<const std::string> arguments)
	{
		Options options;
		for (auto i = std::size_t{ 0 }; i < arguments.size(); ++i)
		{
			const auto& argument = arguments[i];
			if (argument == "--")
			{
				const auto rest = arguments.subspan(i + 1);
				options.passthrough.assign(rest.begin(), rest.end());
				break;
			}
			if (ApplyTopic(options, argument) || ApplySwitch(options, argument))
			{
				continue;
			}
			if (IsValueOption(argument))
			{
				if (i + 1 >= arguments.size())
				{
					return Fail(argument + " needs a value", ErrorKind::Usage);
				}
				ANPCX_CHECK(ApplyValue(options, argument, arguments[++i]));
			}
			else if (argument.starts_with("-D") && (argument.size() > 2))
			{
				options.build.definitions.push_back(argument.substr(2));
			}
			else if (argument.starts_with('-'))
			{
				return Fail(
				    { .message = "unknown option " + argument + " (see `anpcx --help`)",
				      .kind = ErrorKind::Usage,
				      .code = "unknown-option",
				      .suggestion = { "anpcx", "--help" } });
			}
			else
			{
				options.words.push_back(argument);
				// What follows a component's name is for its program, options and all.
				if ((options.words.size() == 1) && FindTool(DefaultComponents(), argument))
				{
					const auto rest = arguments.subspan(i + 1);
					options.passthrough.assign(rest.begin(), rest.end());
					break;
				}
			}
		}
		return options;
	}
}
