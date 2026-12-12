#include <application/BuildService.h>

#include <artifact/Cache.h>
#include <platform/Process.h>

#include <chrono>

namespace anpcx
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		// What the package hook of one build borrows and records.
		struct Preparation
		{
			const BuildPlan& plan;       // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members)
			const BuildOptions& options; // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members)
			Seconds spent{ 0 };
			EnvironmentStatus status{ EnvironmentStatus::Reused };

			static Result<PackageEnvironment> Call(void* context, const PackageNeeds& needs)
			{
				auto& self = *static_cast<Preparation*>(context);
				const auto* const provider = self.plan.provider;
				if (provider == nullptr)
				{
					if (!needs.requirements.empty())
					{
						return Fail("no registered provider installs these dependencies", ErrorKind::NotImplemented);
					}
					return PackageEnvironment{};
				}
				const auto start = Clock::now();
				ANPCX_TRY(environment, provider->prepare(MakePrepareRequest(self.plan.source, *provider, self.options, needs)));
				self.spent = Clock::now() - start;
				self.status = environment.status;
				return environment;
			}
		};

		// Every provider's: a user's own toolchain can read them without that provider being selected.
		std::vector<std::string_view> ProviderVariables(const Components& components)
		{
			std::vector<std::string_view> names;
			for (const auto& provider : components.providers)
			{
				const auto& own = provider.descriptor.buildVariables;
				names.insert(names.end(), own.begin(), own.end());
			}
			return names;
		}
	}

	Result<BuildResult> Execute(const Components& components, const BuildPlan& plan, const BuildOptions& options)
	{
		auto chosen = options;
		chosen.configuration = plan.configuration;
		const auto variables = ProviderVariables(components);
		Preparation preparation{ .plan = plan, .options = chosen };
		const BuildRequest request{ .source = plan.source,
			                        .options = chosen,
			                        .packages = { .context = &preparation, .call = &Preparation::Call },
			                        .generator = plan.generator,
			                        .cache = plan.cache,
			                        .compiler = plan.compiler,
			                        .generators = components.generators,
			                        .caches = components.caches,
			                        .providerVariables = variables };

		// A single file takes its own locks next to its binaries.
		std::optional<FileLock> inUse;
		std::optional<FileLock> lock;
		if (const auto* const project = ProjectOf(plan.source))
		{
			ANPCX_CHECK(PrepareState(*project));
			ANPCX_TRY(cache, HoldCache());
			inUse = std::move(cache);
			ANPCX_TRY(own, FileLock::Acquire(project->state / "lock"));
			lock = std::move(own);
		}
		ANPCX_TRY(result, plan.system->build(request));
		if (inUse)
		{
			result.lease = std::move(inUse);
		}
		result.dependencyTime = preparation.spent;
		result.dependencies = preparation.status;
		result.peakChildKib = PeakChildMemoryKib();
		result.notes = plan.notes;
		return std::move(result);
	}

	Result<BuildResult> Build(const Components& components, const Project& project, const BuildOptions& options)
	{
		ANPCX_TRY(plan, MakePlan(components, project, options));
		return Execute(components, plan, options);
	}

	Result<BuildResult>
	BuildFile(const Components& components, const std::filesystem::path& file, const std::vector<std::string>& packages, const BuildOptions& options)
	{
		ANPCX_TRY(plan, MakeFilePlan(components, { .file = file, .packages = packages }, options));
		return Execute(components, plan, options);
	}
}
