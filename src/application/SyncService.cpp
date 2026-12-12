#include <application/SyncService.h>

#include <application/Planner.h>
#include <artifact/Cache.h>

namespace anpcx
{
	namespace
	{
		struct Resolution
		{
			BuildPlan plan;
			PrepareRequest request; // meaningful only with a provider
		};

		// What `sync`, `lock` and `update` share. Reads only.
		Result<Resolution>
		ResolveDependencies(const Components& components, const Project& project, const BuildOptions& options, const std::string_view command)
		{
			ANPCX_TRY(plan, Resolve(components, project, options));
			const auto* const provider = plan.provider;
			if (provider == nullptr)
			{
				return Resolution{ .plan = std::move(plan) };
			}
			const auto isSync = command == "sync";
			if ((isSync && (provider->sync == nullptr)) || (!isSync && (provider->lock == nullptr)))
			{
				// A detected one is simply left to the build.
				if (isSync && options.components.provider.empty())
				{
					plan.provider = nullptr;
					return Resolution{ .plan = std::move(plan) };
				}
				return Fail(
				    std::string{ provider->descriptor.name } + " installs during `anpcx build`; `" +
				        std::string{ command } + "` is not implemented for it",
				    ErrorKind::NotImplemented);
			}
			auto chosen = options;
			chosen.configuration = plan.configuration;
			PackageNeeds needs{ .directory = project.state, .lockfile = project.root / "anpcx.lock" };
			if (project.IsGenerated() && project.manifest)
			{
				for (const auto& [name, version] : project.manifest->dependencies)
				{
					needs.requirements.push_back({ .name = name, .version = version });
				}
				needs.standard = project.manifest->standard;
			}
			needs.integration = DefaultIntegration(plan.system->descriptor.consumes);
			auto request = MakePrepareRequest(plan.source, *provider, chosen, needs);
			return Resolution{ .plan = std::move(plan), .request = std::move(request) };
		}
	}

	Result<std::optional<Synchronized>>
	SynchronizeProject(const Components& components, const Project& project, const BuildOptions& options)
	{
		ANPCX_TRY(resolution, ResolveDependencies(components, project, options, "sync"));
		if (resolution.plan.provider == nullptr)
		{
			return std::optional<Synchronized>{};
		}
		ANPCX_TRY(inUse, HoldCache());
		static_cast<void>(inUse); // held to the end of the scope
		ANPCX_CHECK(PrepareState(project));
		ANPCX_TRY(lock, FileLock::Acquire(project.state / "lock"));
		static_cast<void>(lock); // held to the end of the scope
		ANPCX_TRY(synced, resolution.plan.provider->sync(resolution.request));
		if (!synced)
		{
			return std::optional<Synchronized>{};
		}
		return std::optional{ Synchronized{ .dependencies = synced->dependencies, .buildType = resolution.request.buildType } };
	}

	Result<std::optional<std::filesystem::path>>
	LockProject(const Components& components, const Project& project, const BuildOptions& options, const PinPolicy pins)
	{
		using Lockfile = std::optional<std::filesystem::path>;
		const std::string command{ (pins == PinPolicy::Keep) ? "lock" : "update" };
		ANPCX_TRY(resolution, ResolveDependencies(components, project, options, command));
		if (resolution.plan.provider == nullptr)
		{
			return Lockfile{};
		}
		if (options.policies.lock == LockPolicy::Locked)
		{
			return Fail("`anpcx " + command + "` changes anpcx.lock and cannot be --locked", ErrorKind::Usage);
		}
		ANPCX_TRY(inUse, HoldCache());
		static_cast<void>(inUse); // held to the end of the scope
		ANPCX_CHECK(PrepareState(project));
		ANPCX_TRY(lock, FileLock::Acquire(project.state / "lock"));
		static_cast<void>(lock); // held to the end of the scope
		ANPCX_TRY(locked, resolution.plan.provider->lock({ .prepare = resolution.request, .pins = pins }));
		return locked ? Lockfile{ locked->lockfile } : Lockfile{};
	}
}
