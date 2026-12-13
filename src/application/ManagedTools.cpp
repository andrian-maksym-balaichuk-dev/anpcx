#include <application/ManagedTools.h>

#include <application/Distribution.h>
#include <application/SelfService.h>
#include <config/Manifest.h>
#include <platform/Environment.h>
#include <platform/FileLock.h>
#include <platform/FileSystem.h>
#include <platform/Process.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <set>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Json = nlohmann::json;

		constexpr std::string_view Sha256Prefix{ "sha256:" };

		struct Project
		{
			std::string_view tool;
			std::string_view repository;
			std::string_view tagPrefix;
		};

		constexpr std::array Projects{ Project{ .tool = "llvm", .repository = "llvm/llvm-project", .tagPrefix = "llvmorg-" },
			                           Project{ .tool = "ninja", .repository = "ninja-build/ninja", .tagPrefix = "v" },
			                           Project{ .tool = "cmake", .repository = "Kitware/CMake", .tagPrefix = "v" } };

		// The names each project gives its archives. `host` is one of the three.
		std::string NinjaName(const HostOS host, const bool isArm)
		{
			if (host == HostOS::MacOS)
			{
				return "ninja-mac.zip";
			}
			if (host == HostOS::Linux)
			{
				return isArm ? "ninja-linux-aarch64.zip" : "ninja-linux.zip";
			}
			return isArm ? "ninja-winarm64.zip" : "ninja-win.zip";
		}

		std::string CMakeName(const std::string& version, const HostOS host, const bool isArm)
		{
			if (host == HostOS::MacOS)
			{
				return "cmake-" + version + "-macos-universal.tar.gz";
			}
			if (host == HostOS::Linux)
			{
				return "cmake-" + version + (isArm ? "-linux-aarch64.tar.gz" : "-linux-x86_64.tar.gz");
			}
			return "cmake-" + version + (isArm ? "-windows-arm64.zip" : "-windows-x86_64.zip");
		}

		// LLVM publishes no macOS build for Intel.
		std::string LlvmName(const std::string& version, const HostOS host, const bool isArm)
		{
			if (host == HostOS::MacOS)
			{
				return isArm ? "LLVM-" + version + "-macOS-ARM64.tar.xz" : std::string{};
			}
			if (host == HostOS::Linux)
			{
				return "LLVM-" + version + (isArm ? "-Linux-ARM64.tar.xz" : "-Linux-X64.tar.xz");
			}
			return "clang+llvm-" + version + (isArm ? "-aarch64" : "-x86_64") + "-pc-windows-msvc.tar.xz";
		}

		// "clang@21" is what one asks for; the release is called LLVM.
		std::pair<std::string, std::string> Split(const std::string_view spec)
		{
			const auto at = spec.find('@');
			std::string tool{ spec.substr(0, at) };
			tool = (tool == "clang") ? "llvm" : tool;
			return { tool, (at == std::string_view::npos) ? std::string{} : std::string{ spec.substr(at + 1) } };
		}

		bool Matches(const std::string_view version, const std::string_view wanted)
		{
			return wanted.empty() || (version == wanted) ||
			    (version.starts_with(wanted) && (version.substr(wanted.size()).starts_with('.')));
		}

		// `ANPCX_CATALOG_URL` names a directory with "<tool>.json" files in place of GitHub.
		Result<std::string> Catalog(const Project& project, const fs::path& directory)
		{
			const auto own = GetEnvironment("ANPCX_CATALOG_URL");
			const auto url = own.empty() ?
			    "https://api.github.com/repos/" + std::string{ project.repository } + "/releases?per_page=40" :
			    own + "/" + std::string{ project.tool } + ".json";
			const auto file = directory / (std::string{ project.tool } + ".json");
			ANPCX_CHECK(Download(url, file));
			return ReadFile(file).value_or("");
		}

		// "cmake" and "4.0" of "cmake-4.0".
		std::pair<std::string_view, std::string_view> Parts(const std::string_view name)
		{
			const auto dash = name.rfind('-');
			return { name.substr(0, dash), (dash == std::string_view::npos) ? std::string_view{} : name.substr(dash + 1) };
		}

		fs::path ToolsDirectory()
		{
			const auto data = DataDirectory();
			return data.empty() ? data : data / "toolchains";
		}

		Result<> Unpack(const ReleaseAsset& asset, const fs::path& staging, const fs::path& target)
		{
			const auto archive = staging / asset.name;
			ANPCX_CHECK(Download(asset.url, archive));
			ANPCX_CHECK(CheckDigest(archive, asset.digest));
			const auto content = staging / "content";
			ANPCX_CHECK(Extract(archive, content));
			std::error_code error;
			// An archive with one folder is that folder.
			auto source = content;
			std::vector<fs::path> entries;
			for (const auto& entry : fs::directory_iterator{ content, error }) { entries.push_back(entry.path()); }
			if ((entries.size() == 1) && fs::is_directory(entries.front(), error))
			{
				source = entries.front();
			}
			fs::rename(source, target, error);
			return error ? Result<>{ Fail("cannot install into " + target.string() + ": " + error.message()) } : Result<>{};
		}
	}

	std::string AssetName(const std::string_view tool, const std::string_view version, const HostOS host, const Architecture architecture)
	{
		const auto isArm = architecture == Architecture::Arm64;
		const auto isKnownHost = (host == HostOS::MacOS) || (host == HostOS::Linux) || (host == HostOS::Windows);
		if (!isKnownHost || (!isArm && (architecture != Architecture::X64)))
		{
			return {};
		}
		if (tool == "ninja")
		{
			return NinjaName(host, isArm);
		}
		if (tool == "cmake")
		{
			return CMakeName(std::string{ version }, host, isArm);
		}
		return (tool == "llvm") ? LlvmName(std::string{ version }, host, isArm) : std::string{};
	}

	Result<ReleaseAsset> SelectAsset(const std::string& catalog, const std::string_view tool, const std::string_view version)
	try
	{
		const auto* const project = std::ranges::find(Projects, tool, &Project::tool);
		if (project == Projects.end())
		{
			return Fail("anpcx installs llvm (or clang), ninja and cmake", ErrorKind::Usage);
		}
		for (const auto& release : Json::parse(catalog))
		{
			const auto tag = release.value("tag_name", "");
			if (release.value("prerelease", false) || !tag.starts_with(project->tagPrefix))
			{
				continue;
			}
			const auto number = tag.substr(project->tagPrefix.size());
			const auto wanted = AssetName(tool, number, CurrentHost(), CurrentArchitecture());
			if (!Matches(number, version) || !IsValidVersion(number) || wanted.empty())
			{
				continue;
			}
			for (const auto& asset : release.at("assets"))
			{
				const auto digest = asset.find("digest");
				if ((asset.value("name", "") == wanted) && (digest != asset.end()) && digest->is_string() &&
				    digest->get<std::string>().starts_with(Sha256Prefix))
				{
					return ReleaseAsset{ .version = number,
						                 .name = wanted,
						                 .url = asset.at("browser_download_url"),
						                 .digest = digest->get<std::string>().substr(Sha256Prefix.size()) };
				}
			}
		}
		return Fail("no release of " + std::string{ tool } + (version.empty() ? "" : " " + std::string{ version }) + " has a checksummed archive for this machine");
	}
	catch (const Json::exception&)
	{
		return Fail("the list of " + std::string{ tool } + " releases cannot be read");
	}

	std::vector<ManagedTool> ManagedInstallations()
	{
		std::vector<ManagedTool> found;
		const auto root = ToolsDirectory();
		std::error_code error;
		for (fs::directory_iterator it{ root, error }, end; !root.empty() && !error && (it != end); it.increment(error))
		{
			const auto name = it->path().filename().string();
			if (it->is_directory(error) && !name.starts_with('.'))
			{
				found.push_back({ .name = name, .directory = it->path() });
			}
		}
		std::ranges::sort(found, [](const ManagedTool& left, const ManagedTool& right) {
			const auto [tool, version] = Parts(left.name);
			const auto [other, otherVersion] = Parts(right.name);
			return (tool != other) ? (tool < other) : IsOlder(otherVersion, version);
		});
		return found;
	}

	std::vector<fs::path> ManagedProgramDirectories()
	{
		std::vector<fs::path> directories;
		std::string previous;
		for (const auto& tool : ManagedInstallations())
		{
			const std::string name{ Parts(tool.name).first };
			// A compiler is chosen with `toolchain use`, not by PATH.
			if ((name != "llvm") && (name != previous))
			{
				directories.push_back(ProgramDirectory(tool));
				previous = name;
			}
		}
		return directories;
	}

	fs::path ProgramDirectory(const ManagedTool& tool)
	{
		std::error_code error;
		// cmake's macOS archive is an application bundle.
		for (const auto* const below : { "bin", "CMake.app/Contents/bin", "" })
		{
			const auto directory = tool.directory / below;
			if (fs::is_directory(directory, error))
			{
				return directory;
			}
		}
		return {};
	}

	Result<ManagedTool> InstallTool(const std::string_view spec)
	{
		const auto [tool, version] = Split(spec);
		const auto* const project = std::ranges::find(Projects, std::string_view{ tool }, &Project::tool);
		if (project == Projects.end())
		{
			return Fail("anpcx installs llvm (or clang), ninja and cmake; for other compilers use your system's tools", ErrorKind::Usage);
		}
		const auto root = ToolsDirectory();
		if (root.empty())
		{
			return Fail("there is no directory to install into; set HOME or ANPCX_DATA_DIR");
		}
		std::error_code error;
		const auto staging = root / ".staging";
		fs::create_directories(root, error);
		ANPCX_TRY(lock, FileLock::Acquire(root / ".lock"));
		static_cast<void>(lock); // held to the end of the scope
		fs::remove_all(staging, error);
		fs::create_directories(staging, error);
		if (error)
		{
			return Fail("cannot create " + staging.string() + ": " + error.message());
		}
		const auto install = [&]() -> Result<ManagedTool> {
			ANPCX_TRY(catalog, Catalog(*project, staging));
			ANPCX_TRY(asset, SelectAsset(catalog, tool, version));
			ManagedTool installed{ .name = tool + "-" + asset.version, .directory = root / (tool + "-" + asset.version) };
			if (!fs::exists(installed.directory))
			{
				ANPCX_CHECK(Unpack(asset, staging, installed.directory));
			}
			return installed;
		};
		auto installed = install();
		fs::remove_all(staging, error);
		return installed;
	}

	std::optional<FileLock> HoldTools()
	{
		// Not a listing: the caller lists the tools once, under this lease.
		std::error_code error;
		if (!fs::exists(ToolsDirectory(), error))
		{
			return std::nullopt;
		}
		auto lease = FileLock::Acquire(ToolsDirectory() / ".lease", FileLock::Mode::Shared);
		// Tools another user installed, or on a read-only disk, are used without one.
		return lease ? std::optional{ std::move(*lease) } : std::nullopt;
	}

	Result<fs::path> RemoveTool(const std::string_view spec)
	{
		const auto [tool, version] = Split(spec);
		const auto name = tool + "-" + version;
		const auto all = ManagedInstallations();
		// Only a name found in the list can be removed, so no path from the user is ever deleted.
		const auto found = std::ranges::find(all, name, &ManagedTool::name);
		if (version.empty() || (found == all.end()))
		{
			return Fail("anpcx installed no " + std::string{ spec } + "; name one as <tool>@<version> from `anpcx toolchain list`", ErrorKind::Usage);
		}
		// Not `.lock`: an install holds that for the length of a download.
		// `.lock` first: waiting for an install while holding the lease would stop every other command.
		ANPCX_TRY(lock, FileLock::Acquire(found->directory.parent_path() / ".lock"));
		ANPCX_TRY(unused, FileLock::Acquire(found->directory.parent_path() / ".lease"));
		static_cast<void>(lock);   // held to the end of the scope
		static_cast<void>(unused); // held to the end of the scope
		std::error_code error;
		fs::remove_all(found->directory, error);
		if (error)
		{
			return Fail("cannot remove " + found->directory.string() + ": " + error.message());
		}
		return found->directory;
	}
}
