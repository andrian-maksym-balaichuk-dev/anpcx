#include <application/SyncService.h>

#include <application/Planner.h>
#include <artifact/Cache.h>
#include <platform/FileSystem.h>

namespace anpcx
{
	namespace
	{
		enum class DependencyCommand : std::uint8_t
		{
			Sync,
			Lock,
			Graph
		};

		struct Resolution
		{
			BuildPlan plan;
			PrepareRequest request; // meaningful only with a provider
		};

		// What `sync`, `lock` and `update` share. Reads only.
		Result<Resolution> ResolveDependencies(
		    const Components& components,
		    const Project& project,
		    const BuildOptions& options,
		    const DependencyCommand command,
		    const NoteSink& notes = {})
		{
			ANPCX_TRY(plan, Resolve(components, project, options));
			if (notes)
			{
				notes(plan.notes);
			}
			const auto* const provider = plan.provider;
			if (provider == nullptr)
			{
				return Resolution{ .plan = std::move(plan) };
			}
			const auto unsupported = [&](const std::string_view verb) {
				return Fail(
				    std::string{ provider->descriptor.name } + " installs during `anpcx build`; `" + std::string{ verb } + "` is not implemented for it",
				    ErrorKind::NotImplemented);
			};
			switch (command)
			{
			case DependencyCommand::Sync:
				if (provider->sync == nullptr)
				{
					return unsupported("sync");
				}
				break;
			case DependencyCommand::Lock:
				if (provider->lock == nullptr)
				{
					return unsupported("lock");
				}
				break;
			case DependencyCommand::Graph:
				if (provider->graph == nullptr)
				{
					return unsupported("tree");
				}
				break;
			}
			// The same description a build uses, so that both prepare the same environment.
			const auto needs = plan.system->describePackages(project, plan.options);
			auto request = MakePrepareRequest(plan.source, *provider, plan.options, needs);
			return Resolution{ .plan = std::move(plan), .request = std::move(request) };
		}
	}

	Result<std::optional<Synchronized>>
	SynchronizeProject(const Components& components, const Project& project, const BuildOptions& options, const NoteSink& notes)
	{
		ANPCX_TRY(resolution, ResolveDependencies(components, project, options, DependencyCommand::Sync, notes));
		if (resolution.plan.provider == nullptr)
		{
			return std::optional<Synchronized>{};
		}
		ANPCX_TRY(inUse, HoldCache());
		static_cast<void>(inUse); // held to the end of the scope
		ANPCX_CHECK(PrepareState(project));
		ANPCX_TRY(lock, FileLock::Acquire(project.state / "lock"));
		static_cast<void>(lock); // held to the end of the scope
		ANPCX_CHECK(RecordEnvironment(project, resolution.plan.options));
		ANPCX_TRY(synced, resolution.plan.provider->sync(resolution.request));
		if (!synced)
		{
			return std::optional<Synchronized>{};
		}
		const auto hasType = resolution.plan.provider->descriptor.traits.Has(ProviderTrait::NeedsBuildType);
		return std::optional{ Synchronized{ .dependencies = synced->dependencies,
			                                .buildType = hasType ? resolution.request.buildType : BuildType::Default } };
	}

	Result<>
	EditProject(const Components& components, const Project& project, const BuildOptions& options, const SyncPolicy sync, const ManifestEdit& edit)
	{
		ANPCX_TRY(inUse, HoldCache());
		static_cast<void>(inUse); // held to the end of the scope
		ANPCX_CHECK(PrepareState(project));
		// Read, installed and written under one lock, or parallel edits lose each other's packages.
		ANPCX_TRY(lock, FileLock::Acquire(project.state / "lock"));
		static_cast<void>(lock); // held to the end of the scope
		const auto file = project.root / "anpcx.toml";
		const auto before = ReadFile(file).value_or("");
		ANPCX_TRY(text, edit(before));
		if (sync == SyncPolicy::AfterEdit)
		{
			auto changed = project;
			ANPCX_TRY(manifest, ParseManifest(text));
			ANPCX_CHECK(ResolveSettings(manifest, changed.root));
			changed.manifest = std::move(manifest);
			const auto install = [&]() -> Result<> {
				ANPCX_TRY(resolution, ResolveDependencies(components, changed, options, DependencyCommand::Sync));
				if (resolution.plan.provider != nullptr)
				{
					ANPCX_TRY(synced, resolution.plan.provider->sync(resolution.request));
					static_cast<void>(synced);
				}
				return {};
			};
			if (const auto installed = install(); !installed)
			{
				return Fail(
				    installed.error().message + "; anpcx.toml was left as it was (--no-sync edits it without installing)",
				    installed.error().kind);
			}
		}
		if (ReadFile(file).value_or("") != before)
		{
			return Fail("anpcx.toml was changed by someone else meanwhile; run the command again");
		}
		return WriteFile(file, text);
	}

	Result<std::optional<std::filesystem::path>>
	LockProject(const Components& components, const Project& project, const BuildOptions& options, const PinPolicy pins, const NoteSink& notes)
	{
		using Lockfile = std::optional<std::filesystem::path>;
		const std::string command{ (pins == PinPolicy::Keep) ? "lock" : "update" };
		ANPCX_TRY(resolution, ResolveDependencies(components, project, options, DependencyCommand::Lock, notes));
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
		ANPCX_CHECK(RecordEnvironment(project, resolution.plan.options));
		ANPCX_TRY(locked, resolution.plan.provider->lock({ .prepare = resolution.request, .pins = pins }));
		return locked ? Lockfile{ locked->lockfile } : Lockfile{};
	}

	Result<std::optional<ProjectGraph>>
	GraphDependencies(const Components& components, const Project& project, const BuildOptions& options)
	{
		ANPCX_TRY(resolution, ResolveDependencies(components, project, options, DependencyCommand::Graph));
		const auto* const provider = resolution.plan.provider;
		if (provider == nullptr)
		{
			return std::optional<ProjectGraph>{};
		}
		ANPCX_TRY(inUse, HoldCache());
		static_cast<void>(inUse); // held to the end of the scope
		ANPCX_CHECK(PrepareState(project));
		ANPCX_TRY(lock, FileLock::Acquire(project.state / "lock"));
		static_cast<void>(lock); // held to the end of the scope
		ANPCX_TRY(graph, provider->graph(resolution.request));
		if (!graph)
		{
			return std::optional<ProjectGraph>{};
		}
		return std::optional{ ProjectGraph{ .graph = std::move(*graph), .provider = provider->descriptor.name } };
	}
}
