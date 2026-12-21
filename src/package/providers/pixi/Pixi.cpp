#include <package/providers/pixi/Pixi.h>

#include <package/Settings.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>
#include <prefix/Prefix.h>

#include <nlohmann/json.hpp>

#include <sstream>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;

		constexpr std::string_view Name{ "pixi" };

		Result<fs::path> Program()
		{
			auto found = Which("pixi");
			if (!found)
			{
				return Fail({ .message = "pixi is not found on PATH", .code = "tool-not-found" });
			}
			return *found;
		}

		std::string_view Platform()
		{
			const auto isArm = CurrentArchitecture() == Architecture::Arm64;
			switch (CurrentHost())
			{
			case HostOS::MacOS: return isArm ? "osx-arm64" : "osx-64";
			case HostOS::Windows: return isArm ? "win-arm64" : "win-64";
			case HostOS::Linux: break;
			}
			return isArm ? "linux-aarch64" : "linux-64";
		}

		// "*" is any; anything else is a conda match spec, as the user wrote it.
		std::string Quoted(const std::string& text)
		{
			return nlohmann::json(text).dump();
		}

		// Where the project is: the user's own, or the one anpcx writes for the dependencies of anpcx.toml.
		struct Workspace
		{
			fs::path manifest;
			fs::path lockfile; // pixi's own
			fs::path environment;
			bool isDeclared{ false };
		};

		Result<Workspace> WorkspaceOf(const PrepareRequest& request)
		{
			if (std::holds_alternative<NativeManifest>(request.source))
			{
				return Workspace{ .manifest = request.root / "pixi.toml",
					              .lockfile = request.root / "pixi.lock",
					              .environment = request.root / ".pixi/envs/default" };
			}
			const auto& declared = std::get<DeclaredRequirements>(request.source);
			ANPCX_TRY(channels, SettingList(request.settings, Name, "channels"));
			if (channels.empty())
			{
				channels.emplace_back("conda-forge");
			}
			std::string text{ "[workspace]\nname = \"anpcx\"\nchannels = [" };
			for (const auto& channel : channels) { text += Quoted(channel) + ", "; }
			text += "]\nplatforms = [" + Quoted(std::string{ Platform() }) + "]\n\n[dependencies]\n";
			for (const auto& requirement : declared.packages)
			{
				const auto isAny = requirement.version.empty();
				text += Quoted(requirement.name) + " = " + Quoted(isAny ? std::string{ "*" } : requirement.version) + "\n";
			}
			const auto directory = request.directory / "pixi";
			// Written only when it differs, so that pixi does not see a change that is not one.
			if (ReadFile(directory / "pixi.toml") != text)
			{
				ANPCX_CHECK(WriteFile(directory / "pixi.toml", text));
			}
			return Workspace{ .manifest = directory / "pixi.toml",
				              .lockfile = directory / "pixi.lock",
				              .environment = directory / ".pixi/envs/default",
				              .isDeclared = true };
		}

		bool HasNothingToInstall(const PrepareRequest& request)
		{
			const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
			return (declared != nullptr) && declared->packages.empty();
		}

		// anpcx.lock is a copy of pixi's, kept where the other providers keep theirs.
		Result<> RestoreLock(const PrepareRequest& request, const Workspace& workspace)
		{
			if (!workspace.isDeclared || request.lockfile.empty())
			{
				return {};
			}
			const auto text = ReadFile(request.lockfile);
			if (!text)
			{
				if (request.lockPolicy == LockPolicy::Locked)
				{
					return Fail("--locked needs " + request.lockfile.string() + "; create it with `anpcx lock`", ErrorKind::Usage);
				}
				return {};
			}
			return WriteFile(workspace.lockfile, *text);
		}

		std::vector<std::string>
		PixiCommand(const fs::path& program, std::string verb, const PrepareRequest& request, const Workspace& workspace)
		{
			std::vector<std::string> command{ program.string(), std::move(verb), "--manifest-path", workspace.manifest.string() };
			if (request.network == NetworkPolicy::Offline)
			{
				command.emplace_back("--offline");
			}
			return command;
		}

		Result<std::size_t> Install(const PrepareRequest& request)
		{
			if (HasNothingToInstall(request))
			{
				return 0;
			}
			ANPCX_TRY(workspace, WorkspaceOf(request));
			ANPCX_CHECK(RestoreLock(request, workspace));
			ANPCX_TRY(program, Program());
			auto command = PixiCommand(program, "install", request, workspace);
			if (request.lockPolicy == LockPolicy::Locked)
			{
				command.emplace_back("--locked");
			}
			ANPCX_CHECK(RunManager(command));
			return 1;
		}

		Result<std::vector<std::string>> Direct(const PrepareRequest& request, const Workspace& workspace)
		{
			std::vector<std::string> names;
			if (const auto* const declared = std::get_if<DeclaredRequirements>(&request.source))
			{
				for (const auto& requirement : declared->packages) { names.push_back(requirement.name); }
				return names;
			}
			ANPCX_TRY(program, Program());
			auto command = PixiCommand(program, "list", request, workspace);
			command.insert(command.end(), { "--explicit", "--json" });
			std::string listed;
			ANPCX_CHECK(RunManager(command, {}, &listed));
			const auto packages = nlohmann::json::parse(listed, nullptr, false);
			for (const auto& package : packages.is_array() ? packages : nlohmann::json::array())
			{
				names.push_back(package.value("name", std::string{}));
			}
			return names;
		}

		Result<PackageEnvironment> EnvironmentPixi(const PrepareRequest& request)
		{
			ANPCX_TRY(count, Install(request));
			if (count == 0)
			{
				return PackageEnvironment{};
			}
			ANPCX_TRY(workspace, WorkspaceOf(request));
			ANPCX_TRY(names, Direct(request, workspace));
			std::vector<InstalledPrefix> installed;
			if (workspace.isDeclared)
			{
				for (const auto& name : names)
				{
					installed.push_back(
					    { .directory = workspace.environment,
					      .modules = CondaModules(workspace.environment, std::vector{ name }),
					      .package = name });
				}
			}
			else
			{
				installed.push_back({ .directory = workspace.environment, .modules = CondaModules(workspace.environment, names) });
			}
			return UsePrefixes(request, installed);
		}
	}

	Result<std::optional<SyncResult>> PixiProvider::Sync(const SyncRequest& request)
	{
		ANPCX_TRY(count, Install(request));
		return SyncResult{ .dependencies = count, .status = EnvironmentStatus::Installed };
	}

	// `lock` keeps what pixi.lock has; `update` solves again.
	Result<std::optional<LockResult>> PixiProvider::Lock(const LockRequest& request)
	{
		const auto& prepare = request.prepare;
		if (HasNothingToInstall(prepare))
		{
			return std::optional<LockResult>{};
		}
		ANPCX_TRY(workspace, WorkspaceOf(prepare));
		ANPCX_CHECK(RestoreLock(prepare, workspace));
		ANPCX_TRY(program, Program());
		auto command = PixiCommand(program, (request.pins == PinPolicy::Keep) ? "lock" : "update", prepare, workspace);
		if (request.pins == PinPolicy::Resolve)
		{
			command.emplace_back("--no-install");
		}
		ANPCX_CHECK(RunManager(command));
		if (!workspace.isDeclared)
		{
			return std::optional{ LockResult{ .lockfile = workspace.lockfile } };
		}
		const auto text = ReadFile(workspace.lockfile);
		if (!text)
		{
			return Fail("pixi wrote no " + workspace.lockfile.string());
		}
		ANPCX_CHECK(WriteFile(prepare.lockfile, *text));
		return std::optional{ LockResult{ .lockfile = prepare.lockfile } };
	}

	Result<std::optional<DependencyGraph>> PixiProvider::Graph(const SyncRequest& request)
	{
		if (HasNothingToInstall(request))
		{
			return std::optional<DependencyGraph>{};
		}
		ANPCX_CHECK(Install(request));
		ANPCX_TRY(workspace, WorkspaceOf(request));
		ANPCX_TRY(names, Direct(request, workspace));
		return std::optional{ CondaGraph(workspace.environment, names) };
	}

	// pixi.lock begins with its version; the lockfiles of the others are JSON.
	bool PixiProvider::OwnsLockfile(const std::string_view text)
	{
		return text.starts_with("version:");
	}

	Result<PackageEnvironment> PixiProvider::Prepare(const PrepareRequest& request)
	{
		return EnvironmentPixi(request);
	}

	Result<int> PixiProvider::Tool(const ProviderSettings& settings, const std::span<const std::string> arguments)
	{
		ANPCX_TRY(program, Program());
		ANPCX_TRY(environment, SettingEnvironment(settings, Name, {}));
		std::vector<std::string> command{ program.string() };
		command.insert(command.end(), arguments.begin(), arguments.end());
		return Run({ .arguments = command, .environment = { environment.begin(), environment.end() } });
	}

	bool PixiProvider::IsAvailable()
	{
		return Program().has_value();
	}
}
