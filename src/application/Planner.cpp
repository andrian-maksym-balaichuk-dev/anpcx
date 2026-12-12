#include <application/Planner.h>

#include <platform/Environment.h>
#include <platform/Process.h>
#include <registry/Registry.h>

#include <algorithm>
#include <optional>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;

		bool IsBuildSystem(const SystemEntry& system)
		{
			return !system.descriptor.traits.Has(SystemTrait::SingleFile);
		}

		bool Fits(const SystemEntry& system, const Project& project)
		{
			const auto& markers = system.descriptor.markers;
			return IsBuildSystem(system) &&
			    (std::ranges::any_of(markers, [&](const std::string_view file) { return project.Has(file); }) ||
			     (project.IsGenerated() && system.descriptor.traits.Has(SystemTrait::GeneratedProject)));
		}

		const ProviderEntry* FirstWith(const Components& components, const ProviderTrait trait)
		{
			const auto found = std::ranges::find_if(components.providers, [=](const ProviderEntry& entry) {
				return entry.descriptor.traits.Has(trait);
			});
			return (found == components.providers.end()) ? nullptr : &*found;
		}

		Result<const ProviderEntry*> Named(const Components& components, const std::string& id)
		{
			if (const auto* const provider = FindById(components.providers, id))
			{
				return provider;
			}
			return Fail("--provider is " + Choices(components.providers, [](const auto&) { return true; }), ErrorKind::Usage);
		}

		// Combinations that no system or provider should have to check itself.
		Result<> CheckOptions(const SystemEntry& system, const BuildOptions& options)
		{
			const auto& descriptor = system.descriptor;
			if (!options.preset.empty() && !IsValidName(options.preset))
			{
				return Fail("invalid preset name", ErrorKind::Usage);
			}
			const auto& generator = options.components.generator;
			const auto isRegistered = std::ranges::any_of(descriptor.generators, [&](const GeneratorBinding& binding) {
				return binding.name == generator;
			});
			const auto isForeignPreset = !options.preset.empty() && !descriptor.traits.Has(SystemTrait::Presets);
			const auto isForeignGenerator = !generator.empty() && !isRegistered && !descriptor.traits.Has(SystemTrait::AnyGenerator);
			if (!isForeignPreset && !isForeignGenerator)
			{
				return {};
			}
			const auto only =
			    descriptor.generators.empty() ? std::string_view{ "default" } : descriptor.generators.front().name;
			return Fail(std::string{ descriptor.name } + " builds take no --preset and only the " + std::string{ only } + " generator", ErrorKind::Usage);
		}

		// "vcpkg works with CMake only"
		std::string Incompatibility(const Components& components, const ProviderEntry& provider)
		{
			std::string usable;
			for (const auto& system : components.systems)
			{
				if (provider.descriptor.produces.Has(system.descriptor.consumes))
				{
					usable += usable.empty() ? "" : " and ";
					usable += system.descriptor.name;
				}
			}
			return std::string{ provider.descriptor.name } + " works with " + usable + " only";
		}

		Result<fs::path> FindCompiler(const fs::path& source)
		{
			const auto isC = source.extension() == ".c";
			auto name = GetEnvironment(isC ? "CC" : "CXX");
			if (name.empty())
			{
				name = isC ? "cc" : "c++";
			}
			auto compiler = Which(name);
			if (!compiler)
			{
				return Fail("compiler not found: " + name);
			}
			return std::move(*compiler);
		}

		std::optional<RegisteredGenerator> Installed(const Components& components, const GeneratorBinding& binding)
		{
			const auto* const entry = FindById(components.generators, binding.id.value);
			if ((entry == nullptr) || (entry->command == nullptr))
			{
				return std::nullopt;
			}
			auto program = Which(entry->descriptor.executables.front());
			if (!program)
			{
				return std::nullopt;
			}
			return RegisteredGenerator{ .entry = entry, .name = binding.name, .program = std::move(*program) };
		}

		GeneratorSelection SelectGenerator(const Components& components, const SystemEntry& system, const BuildOptions& options)
		{
			const auto& chosen = options.components.generator;
			const auto& descriptor = system.descriptor;
			if (!chosen.empty())
			{
				for (const auto& binding : descriptor.generators)
				{
					if (binding.name == chosen)
					{
						if (auto found = Installed(components, binding))
						{
							return std::move(*found);
						}
					}
				}
				return NativeGenerator{ .name = chosen };
			}
			const auto isFromEnvironment =
			    descriptor.traits.Has(SystemTrait::AnyGenerator) && !GetEnvironment("CMAKE_GENERATOR").empty();
			if (!options.preset.empty() || isFromEnvironment)
			{
				return DelegatedGenerator{};
			}
			for (const auto& binding : descriptor.generators)
			{
				if (auto found = Installed(components, binding))
				{
					return std::move(*found);
				}
			}
			return DelegatedGenerator{};
		}

		CacheSelection SelectCache(const Components& components, const Project& project, const BuildOptions& options)
		{
			const auto isAllowed = (options.policies.compilerCache == CachePolicy::Use) &&
			    (!project.manifest || (project.manifest->cache == CachePolicy::Use));
			CacheSelection selection{ .policy = isAllowed ? CachePolicy::Use : CachePolicy::Disabled };
			for (auto i = std::size_t{ 0 }; isAllowed && (selection.entry == nullptr) && (i < components.caches.size()); ++i)
			{
				if (auto program = Which(components.caches[i].descriptor.executables.front()))
				{
					selection.entry = &components.caches[i];
					selection.program = std::move(*program);
				}
			}
			return selection;
		}

		// A detected provider the system cannot use is left out, and said so; a named one is an error.
		Result<> ChooseProvider(const Components& components, const Project& project, const BuildOptions& options, BuildPlan& plan)
		{
			ANPCX_TRY(provider, SelectProvider(components, project, options.components.provider));
			if (provider == nullptr)
			{
				return {};
			}
			const auto& descriptor = provider->descriptor;
			if (project.IsGenerated() && !descriptor.traits.Has(ProviderTrait::Requirements))
			{
				const auto* const usable = FirstWith(components, ProviderTrait::Requirements);
				return Fail(
				    "anpcx.toml projects get dependencies from " +
				        std::string{ (usable != nullptr) ? usable->descriptor.name : "no provider" } + " only",
				    ErrorKind::NotImplemented);
			}
			const auto isExplicit = !options.components.provider.empty();
			if ((options.policies.network == NetworkPolicy::Offline) && !descriptor.traits.Has(ProviderTrait::Offline))
			{
				if (isExplicit)
				{
					return Fail("--offline is not supported with " + std::string{ descriptor.name }, ErrorKind::NotImplemented);
				}
				plan.notes.push_back(std::string{ descriptor.name } + " cannot run offline");
			}
			const auto consumes = plan.system->descriptor.consumes;
			if (descriptor.produces.Has(consumes))
			{
				plan.provider = provider;
				return {};
			}
			if (options.components.provider.empty())
			{
				plan.notes.push_back(std::string{ descriptor.manifestName } + " is ignored: " + Incompatibility(components, *provider));
				return {};
			}
			const auto other = std::ranges::find_if(components.providers, [&](const ProviderEntry& entry) {
				return entry.descriptor.produces.Has(consumes);
			});
			auto message = Incompatibility(components, *provider);
			if (other != components.providers.end())
			{
				message += "; use --provider " + std::string{ other->descriptor.id.value } + " with " +
				    std::string{ plan.system->descriptor.name };
			}
			return Fail(message, ErrorKind::NotImplemented);
		}
	}

	Result<Project> FindProject(const Components& components, const fs::path& from)
	{
		std::vector<std::string_view> buildFiles;
		for (const auto& system : components.systems)
		{
			buildFiles.insert(buildFiles.end(), system.descriptor.markers.begin(), system.descriptor.markers.end());
		}
		return FindProject(from, buildFiles);
	}

	Result<const SystemEntry*> SelectSystem(const Components& components, const Project& project, const std::string& system)
	{
		if (system.empty())
		{
			const auto found =
			    std::ranges::find_if(components.systems, [&](const SystemEntry& entry) { return Fits(entry, project); });
			if (found == components.systems.end())
			{
				return Fail("there is no build file here");
			}
			return &*found;
		}
		const auto* const entry = FindById(components.systems, system);
		if ((entry == nullptr) || !IsBuildSystem(*entry))
		{
			return Fail("--system is " + Choices(components.systems, IsBuildSystem), ErrorKind::Usage);
		}
		if (!Fits(*entry, project))
		{
			return Fail("there is no " + std::string{ entry->descriptor.markers.front() } + " here");
		}
		return entry;
	}

	Result<const ProviderEntry*> SelectProvider(const Components& components, const Project& project, const std::string& provider)
	{
		if (provider.empty())
		{
			// A generated project's dependencies are those of anpcx.toml, whatever else lies beside it.
			if (project.IsGenerated())
			{
				return FirstWith(components, ProviderTrait::Requirements);
			}
			const auto found = std::ranges::find_if(components.providers, [&](const ProviderEntry& entry) {
				return HasMarker(project.root, entry.descriptor.markers);
			});
			return (found == components.providers.end()) ? nullptr : &*found;
		}
		ANPCX_TRY(chosen, Named(components, provider));
		const auto isFromManifest = project.manifest && chosen->descriptor.traits.Has(ProviderTrait::Requirements);
		if (!HasMarker(project.root, chosen->descriptor.markers) && !isFromManifest)
		{
			return Fail("there is no " + std::string{ chosen->descriptor.manifestName } + " here");
		}
		return chosen;
	}

	BuildType ResolveBuildType(const Components& components, const Project& project, const BuildType chosen)
	{
		if (chosen != BuildType::Default)
		{
			return chosen;
		}
		if (project.IsGenerated())
		{
			return BuildType::Debug;
		}
		// Such packages need a build type to link against.
		const auto needsOne = std::ranges::any_of(components.providers, [&](const ProviderEntry& entry) {
			return entry.descriptor.traits.Has(ProviderTrait::NeedsBuildType) &&
			    HasMarker(project.root, entry.descriptor.markers);
		});
		return needsOne ? BuildType::Release : BuildType::Default;
	}

	PrepareRequest
	MakePrepareRequest(const BuildSource& source, const ProviderEntry& provider, const BuildOptions& options, const PackageNeeds& needs)
	{
		const auto* const project = ProjectOf(source);
		const auto chosen = options.configuration.buildType;
		const auto fallback = (project != nullptr) ? BuildType::Release : BuildType::Debug;
		const auto buildType = (chosen == BuildType::Default) ? fallback : chosen;

		PrepareRequest request{ .source = DeclaredRequirements{ .packages = needs.requirements },
			                    .directory = needs.directory,
			                    .output = (project != nullptr) ? needs.directory / "deps" / ToString(buildType) : needs.directory / "deps",
			                    .lockfile = needs.lockfile,
			                    .buildType = buildType,
			                    .standard = needs.standard,
			                    .integration = needs.integration,
			                    .selection = options.components.provider.empty() ? SelectionMode::Automatic : SelectionMode::Explicit,
			                    .lockPolicy = options.policies.lock,
			                    .network = options.policies.network,
			                    .reuse = options.policies.reuse };
		// An existing project's own manifest is authoritative; markers are in ascending precedence.
		if ((project != nullptr) && !project->IsGenerated())
		{
			for (const auto marker : provider.descriptor.markers)
			{
				if (std::filesystem::exists(project->root / marker))
				{
					request.source = NativeManifest{ .file = project->root / marker };
				}
			}
		}
		return request;
	}

	Result<BuildPlan> Resolve(const Components& components, const Project& project, const BuildOptions& options)
	{
		ANPCX_TRY(system, SelectSystem(components, project, options.components.system));
		ANPCX_CHECK(CheckOptions(*system, options));
		BuildPlan plan{ .source = project.IsGenerated() ? BuildSource{ GeneratedProject{ .project = project } } :
			                                              BuildSource{ ExistingProject{ .project = project } },
			            .system = system,
			            .configuration = options.configuration };
		plan.configuration.buildType = ResolveBuildType(components, project, options.configuration.buildType);
		ANPCX_CHECK(ChooseProvider(components, project, options, plan));
		return plan;
	}

	Result<BuildPlan> MakePlan(const Components& components, const Project& project, const BuildOptions& options)
	{
		ANPCX_TRY(plan, Resolve(components, project, options));
		plan.generator = SelectGenerator(components, *plan.system, options);
		plan.cache = SelectCache(components, project, options);
		return std::move(plan);
	}

	Result<BuildPlan> MakeFilePlan(const Components& components, SingleFile source, const BuildOptions& options)
	{
		const auto found =
		    std::ranges::find_if(components.systems, [](const SystemEntry& entry) { return !IsBuildSystem(entry); });
		if (found == components.systems.end())
		{
			return Fail("single files cannot be built", ErrorKind::NotImplemented);
		}
		const auto isUsable = [&](const ProviderEntry& entry) {
			return entry.descriptor.traits.Has(ProviderTrait::Requirements) &&
			    entry.descriptor.produces.Has(found->descriptor.consumes);
		};
		const ProviderEntry* provider = nullptr;
		if (const auto& id = options.components.provider; !id.empty())
		{
			ANPCX_TRY(named, Named(components, id));
			if (!isUsable(*named))
			{
				return Fail(std::string{ named->descriptor.name } + " does not serve single files", ErrorKind::NotImplemented);
			}
			provider = named;
		}
		else if (const auto first = std::ranges::find_if(components.providers, isUsable); first != components.providers.end())
		{
			provider = &*first;
		}
		ANPCX_TRY(compiler, FindCompiler(source.file));
		return BuildPlan{ .source = std::move(source),
			              .system = &*found,
			              .provider = provider,
			              .compiler = std::move(compiler),
			              .configuration = options.configuration };
	}
}
