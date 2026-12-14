#include <application/SelfService.h>

#include <application/Distribution.h>
#include <config/Manifest.h>
#include <core/Text.h>
#include <platform/FileLock.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Native.h>
#include <platform/Process.h>

#include <nlohmann/json.hpp>

#include <ranges>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;

		fs::path Beside(const fs::path& executable, const std::string_view suffix)
		{
			auto path = executable;
			path += suffix;
			return path;
		}

		// A package manager's files are its own to update.
		Result<> CheckOwnership(const fs::path& executable)
		{
			const auto text = executable.generic_string();
			for (const std::string_view owned :
			     { "/Cellar/", "/usr/bin/", "/nix/store/", "/.conan2/", "/snap/", "/scoop/", "/chocolatey/" })
			{
				if (text.contains(owned))
				{
					return Fail(text + " belongs to a package manager; update anpcx with it");
				}
			}
			if (!IsWritable(executable.parent_path()))
			{
				return Fail("cannot write into " + executable.parent_path().string() + "; update anpcx the way you installed it");
			}
			return {};
		}

		// A whole copy or none, keeping the permissions.
		Result<> Copy(const fs::path& from, const fs::path& to)
		{
			const auto temporary = TemporarySibling(to);
			std::error_code error;
			fs::copy_file(from, temporary, error);
			if (!error)
			{
				error = MoveOver(temporary, to);
			}
			if (error)
			{
				const auto reason = error.message();
				fs::remove(temporary, error);
				return Fail("cannot copy " + from.string() + " to " + to.string() + ": " + reason);
			}
			return {};
		}

		// The earlier program is kept first, then the new one takes its place in one step, so that an interrupted
		// update leaves a whole anpcx at the executable's path. Not for Windows, where a running program stays put.
		Result<> Replace(const fs::path& executable, const fs::path& replacement)
		{
			ANPCX_CHECK(Copy(executable, Beside(executable, ".previous")));
			if (const auto error = MoveOver(replacement, executable))
			{
				return Fail("cannot install " + executable.string() + ": " + error.message());
			}
			return {};
		}

		constexpr std::string_view VersionsSuffix{ ".versions" };

		std::string Recorded(const fs::path& stable, const std::string_view name)
		{
			return std::string{ Trim(ReadFile(Beside(stable, VersionsSuffix) / name).value_or("")) };
		}

		// Empty names the installed program itself.
		fs::path VersionProgram(const fs::path& stable, const std::string& version)
		{
			return version.empty() ? stable : Beside(stable, VersionsSuffix) / version / stable.filename();
		}

		// Each file is written whole or not at all, and `current` last: whatever stops this, one version is active.
		Result<> Activate(const fs::path& stable, const std::string& version)
		{
			const auto current = Recorded(stable, "current");
			if (current == version)
			{
				return {};
			}
			ANPCX_CHECK(WriteFile(Beside(stable, VersionsSuffix) / "previous", current));
			return WriteFile(Beside(stable, VersionsSuffix) / "current", version);
		}

		// The new version stands beside the others; nothing that runs is touched.
		Result<> InstallVersion(const fs::path& stable, const fs::path& replacement, const std::string& version)
		{
			const auto program = VersionProgram(stable, version);
			std::error_code error;
			if (!fs::exists(program, error))
			{
				fs::create_directories(program.parent_path(), error);
				ANPCX_CHECK(Copy(replacement, program));
			}
			ANPCX_CHECK(Activate(stable, version));
			// Older versions go; one that still runs cannot be removed and is left for the next update.
			const auto previous = Recorded(stable, "previous");
			std::vector<fs::path> old;
			for (fs::directory_iterator it{ Beside(stable, VersionsSuffix), error }, end; !error && (it != end); it.increment(error))
			{
				const auto name = it->path().filename().string();
				if (it->is_directory(error) && (name != version) && (name != previous))
				{
					old.push_back(it->path());
				}
			}
			for (const auto& directory : old) { fs::remove_all(directory, error); }
			return {};
		}

		// Fetches, verifies and unpacks the release, and returns its executable.
		Result<fs::path> Stage(const SelfInstallation& installation, const std::string& version, const fs::path& staging)
		{
			const auto isWindows = CurrentHost() == HostOS::Windows;
			const auto name = "anpcx-" + version + "-" + installation.platform + (isWindows ? ".zip" : ".tar.gz");
			const auto url = installation.releases + "/v" + version + "/" + name;
			const auto archive = staging / name;
			const auto checksum = staging / (name + ".sha256");
			const auto signature = staging / (name + ".sha256.sig");
			ANPCX_CHECK(Download(url + ".sha256", checksum));
			ANPCX_CHECK(Download(url + ".sha256.sig", signature));
			// The signed file names the archive, so an older or foreign one cannot be passed off as this release.
			ANPCX_CHECK(CheckSignature(checksum, signature, installation.publicKey));
			const auto line = ReadFile(checksum).value_or("");
			const auto space = line.find(' ');
			if ((space == std::string::npos) || !std::string_view{ line }.substr(space).contains(name))
			{
				return Fail("the signed checksum is not the one of " + name, ErrorKind::Failed);
			}
			ANPCX_CHECK(Download(url, archive));
			ANPCX_CHECK(CheckDigest(archive, line.substr(0, space)));
			ANPCX_CHECK(Extract(archive, staging / "content"));
			auto executable = FindFile(staging / "content", isWindows ? "anpcx.exe" : "anpcx");
			std::error_code error;
			if (executable.empty() || !fs::is_regular_file(executable, error))
			{
				return Fail(name + " has no anpcx in it", ErrorKind::Failed);
			}
			std::string output;
			ANPCX_TRY(code, Run({ .arguments = { executable.string(), "version" }, .capture = &output }));
			if ((code != 0) || (Trim(output) != "anpcx " + version))
			{
				return Fail("the downloaded anpcx does not run as " + version, ErrorKind::Failed);
			}
			return executable;
		}
	}

	bool IsOlder(const std::string_view version, const std::string_view other)
	{
		const auto numbers = [](const std::string_view text) {
			std::vector<long> result;
			for (const auto part : std::views::split(text, '.'))
			{
				auto number = 0L;
				for (const auto digit : part)
				{
					if ((digit < '0') || (digit > '9'))
					{
						break;
					}
					number = (number * 10) + (digit - '0');
				}
				result.push_back(number);
			}
			return result;
		};
		return numbers(version) < numbers(other);
	}

	Result<std::string> LatestVersion(const SelfInstallation& installation)
	{
		const auto file = TemporarySibling(fs::temp_directory_path() / "anpcx-latest.json");
		if (const auto fetched = Download(installation.latest, file); !fetched)
		{
			return Fail(fetched.error().message + "; is a release published?", fetched.error().kind);
		}
		const auto release = nlohmann::json::parse(ReadFile(file).value_or(""), nullptr, false);
		std::error_code error;
		fs::remove(file, error);
		auto tag = release.is_object() ? release.value("tag_name", "") : std::string{};
		if (!tag.starts_with('v') || !IsValidVersion(tag.substr(1)))
		{
			return Fail("the latest release cannot be read from " + installation.latest);
		}
		return tag.substr(1);
	}

	fs::path StableProgram(const fs::path& executable)
	{
		const auto versions = executable.parent_path().parent_path();
		return (versions.extension() == VersionsSuffix) ? versions.parent_path() / versions.stem() : executable;
	}

	fs::path ActiveProgram(const fs::path& stable)
	{
		const auto version = Recorded(stable, "current");
		if (version.empty() || !IsValidVersion(version) || version.contains('/'))
		{
			return stable;
		}
		const auto program = VersionProgram(stable, version);
		std::error_code error;
		return fs::is_regular_file(program, error) ? program : stable;
	}

	std::optional<int> HandOver(const fs::path& executable, const std::span<const std::string> arguments)
	{
		const auto isRollback = (arguments.size() >= 2) && (arguments[0] == "self") && (arguments[1] == "rollback");
		const auto active = ActiveProgram(executable);
		if (isRollback || (active == executable))
		{
			return std::nullopt;
		}
		std::vector<std::string> command{ active.string() };
		command.insert(command.end(), arguments.begin(), arguments.end());
		// shortcut: Ctrl+C ends this process and with it the version's job; forward it if cleanup on Ctrl+C matters.
		const auto code = Run({ .arguments = command });
		return code ? std::optional{ *code } : std::nullopt;
	}

	Result<fs::path> Update(const SelfInstallation& installation, const std::string& version)
	{
		if (installation.publicKey.empty())
		{
			return Fail("this anpcx was built without a release key, so it cannot verify an update", ErrorKind::NotImplemented);
		}
		if (!IsValidVersion(version) || version.contains('/'))
		{
			return Fail("'" + version + "' is not a version", ErrorKind::Usage);
		}
		auto executable = installation.isVersioned ? StableProgram(installation.executable) : installation.executable;
		ANPCX_CHECK(CheckOwnership(executable));
		ANPCX_TRY(lock, FileLock::Acquire(Beside(executable, ".lock")));
		static_cast<void>(lock); // held to the end of the scope
		// Beside the executable, so that moving it there stays on one file system.
		const auto staging = Beside(executable, ".staging");
		std::error_code error;
		fs::remove_all(staging, error);
		fs::create_directories(staging, error);
		if (error)
		{
			return Fail("cannot create " + staging.string() + ": " + error.message());
		}
		const auto install = [&]() -> Result<> {
			ANPCX_TRY(replacement, Stage(installation, version, staging));
			return installation.isVersioned ? InstallVersion(executable, replacement, version) :
			                                  Replace(executable, replacement);
		};
		const auto installed = install();
		fs::remove_all(staging, error);
		ANPCX_CHECK(installed);
		return executable;
	}

	Result<fs::path> Rollback(const fs::path& executable, const bool isVersioned)
	{
		const auto stable = isVersioned ? StableProgram(executable) : executable;
		const auto previous = isVersioned ? Beside(stable, VersionsSuffix) / "previous" : Beside(stable, ".previous");
		std::error_code error;
		if (!fs::is_regular_file(previous, error))
		{
			return Fail("there is no earlier anpcx beside " + stable.string());
		}
		ANPCX_CHECK(CheckOwnership(stable));
		ANPCX_TRY(lock, FileLock::Acquire(Beside(stable, ".lock")));
		static_cast<void>(lock); // held to the end of the scope
		if (isVersioned)
		{
			ANPCX_CHECK(Activate(stable, Recorded(stable, "previous")));
			return stable;
		}
		const auto replacement = Beside(stable, ".rollback");
		// A copy: `.previous` stays until the running program has taken its place.
		ANPCX_CHECK(Copy(previous, replacement));
		ANPCX_CHECK(Replace(stable, replacement));
		return stable;
	}
}
