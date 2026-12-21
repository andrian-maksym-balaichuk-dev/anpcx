#include <application/SupportService.h>

#include <application/Planner.h>
#include <platform/Process.h>

#include <algorithm>

namespace anpcx
{
	namespace
	{
		Availability ToAvailability(const bool isFound)
		{
			return isFound ? Availability::Available : Availability::Missing;
		}

		template <class Descriptor> ComponentSupport Component(const Descriptor& descriptor, const bool isAnyEnough = false)
		{
			const auto found = [](const std::string_view program) { return Which(program).has_value(); };
			const auto isInstalled = isAnyEnough ? std::ranges::any_of(descriptor.executables, found) :
			                                       std::ranges::all_of(descriptor.executables, found);
			return { .id = descriptor.id.value,
				     .name = descriptor.name,
				     .availability = ToAvailability(isInstalled),
				     .support = descriptor.support };
		}

		void AddIf(std::vector<std::string_view>& features, const bool isSupported, const std::string_view name)
		{
			if (isSupported)
			{
				features.push_back(name);
			}
		}

		ComponentSupport DescribeProvider(const Components& components, const ProviderEntry& entry)
		{
			auto support = Component(entry.descriptor);
			support.availability = ToAvailability(entry.isAvailable());
			const auto& traits = entry.descriptor.traits;
			AddIf(support.features, entry.sync != nullptr, "sync");
			AddIf(support.features, entry.lock != nullptr, "lock");
			AddIf(support.features, entry.graph != nullptr, "tree");
			AddIf(support.features, traits.Has(ProviderTrait::Requirements), "requirements");
			AddIf(support.features, traits.Has(ProviderTrait::Offline), "offline");
			for (const auto& system : components.systems)
			{
				AddIf(support.worksWith, entry.descriptor.produces.Has(system.descriptor.consumes), system.descriptor.id.value);
			}
			return support;
		}

		ComponentSupport DescribeSystem(const SystemEntry& entry)
		{
			auto support = Component(entry.descriptor, entry.descriptor.traits.Has(SystemTrait::AnyExecutable));
			const auto& traits = entry.descriptor.traits;
			AddIf(support.features, entry.test != nullptr, "test");
			AddIf(support.features, entry.findExecutable != nullptr, "run");
			AddIf(support.features, traits.Has(SystemTrait::Presets), "presets");
			AddIf(support.features, traits.Has(SystemTrait::AnyGenerator), "any-generator");
			AddIf(support.features, traits.Has(SystemTrait::GeneratedProject), "generated-project");
			AddIf(support.features, traits.Has(SystemTrait::SingleFile), "single-file");
			for (const auto& binding : entry.descriptor.generators) { support.worksWith.push_back(binding.id.value); }
			return support;
		}

		ComponentSupport DescribeGenerator(const GeneratorEntry& entry)
		{
			auto support = Component(entry.descriptor);
			AddIf(support.features, entry.command != nullptr, "direct-execution");
			AddIf(support.features, entry.steps != nullptr, "step-timings");
			AddIf(support.features, !entry.descriptor.dependencyLog.empty(), "strict-headers");
			AddIf(support.features, entry.descriptor.traits.Has(GeneratorTrait::MultiConfiguration), "multi-configuration");
			return support;
		}

		ComponentSupport DescribeCache(const CacheEntry& entry)
		{
			auto support = Component(entry.descriptor);
			AddIf(support.features, entry.read != nullptr, "statistics");
			AddIf(support.features, !entry.jsonArguments.empty(), "cache-stats");
			return support;
		}
	}

	namespace
	{
		// A name says little: `g++` is Apple Clang on macOS, so the compiler is asked.
		ComponentSupport DescribeCompiler(const CompilerEntry& entry)
		{
			auto support = Component(entry.descriptor);
			support.availability = Availability::Missing;
			for (const auto name : entry.descriptor.executables)
			{
				const auto program = Which(name);
				if (!program)
				{
					continue;
				}
				const auto macros = CompilerMacros(*program, Language::Cxx);
				if (macros && (macros->driver == entry.driver) && entry.identifies(macros->macros))
				{
					support.availability = Availability::Available;
					break;
				}
				support.availability = Availability::Incompatible;
			}
			support.features = { "single-file" };
			return support;
		}
	}

	SupportReport DescribeSupport(const Components& components)
	{
		EnsureCompiler(components, Language::Cxx);
		SupportReport report;
		for (const auto& entry : components.providers)
		{
			report.providers.push_back(DescribeProvider(components, entry));
		}
		for (const auto& entry : components.systems) { report.systems.push_back(DescribeSystem(entry)); }
		for (const auto& entry : components.generators) { report.generators.push_back(DescribeGenerator(entry)); }
		for (const auto& entry : components.caches) { report.caches.push_back(DescribeCache(entry)); }
		for (const auto& entry : components.compilers) { report.compilers.push_back(DescribeCompiler(entry)); }
		for (const auto& entry : components.tools) { report.tools.push_back(Component(entry.descriptor)); }
		return report;
	}
}
