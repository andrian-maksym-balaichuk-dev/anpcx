#include <cli/Options.h>

#include <charconv>

namespace anpcx
{
	namespace
	{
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
			else if (argument == "--version")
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
			    (argument == "--generator") || (argument == "--resolution") || (argument == "-j");
		}

		Result<> ApplyValue(Options& options, const std::string_view argument, const std::string& value)
		{
			auto& build = options.build;
			if (argument == "--preset")
			{
				build.preset = value;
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
			else if (argument == "--generator")
			{
				build.components.generator = value;
			}
			else if (argument == "--resolution")
			{
				const auto mode = ParseResolutionMode(value);
				if (!mode)
				{
					return Fail("--resolution is compatible, newest or exact", ErrorKind::Usage);
				}
				build.policies.resolution = *mode;
			}
			else if (argument == "--with")
			{
				options.packages.push_back(value);
			}
			else
			{
				auto jobs = 0;
				// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): from_chars takes a pointer range
				const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), jobs);
				// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): the end of the same range
				if ((error != std::errc{}) || (end != value.data() + value.size()) || (jobs <= 0))
				{
					return Fail("-j needs a positive number", ErrorKind::Usage);
				}
				build.configuration.jobs = static_cast<Jobs>(jobs);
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
			if (ApplySwitch(options, argument))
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
				return Fail("unknown option " + argument + " (see `anpcx --help`)", ErrorKind::Usage);
			}
			else
			{
				options.words.push_back(argument);
			}
		}
		return options;
	}
}
