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
		// update leaves a whole anpcx at the executable's path.
		Result<> Replace(const fs::path& executable, const fs::path& replacement)
		{
			ANPCX_CHECK(Copy(executable, Beside(executable, ".previous")));
			auto error = MoveOver(replacement, executable);
			if (!error)
			{
				return {};
			}
			// Windows does not overwrite a running program but lets it be renamed.
			// shortcut: killed between the two renames, the path is empty; `.previous` holds the program.
			const auto aside = Beside(executable, ".old");
			std::error_code ignored;
			fs::remove(aside, ignored);
			fs::rename(executable, aside, error);
			if (error)
			{
				return Fail("cannot move " + executable.string() + " aside: " + error.message());
			}
			fs::rename(replacement, executable, error);
			if (error)
			{
				const auto reason = error.message();
				fs::rename(aside, executable, ignored);
				return Fail("cannot install " + executable.string() + ": " + reason);
			}
			fs::remove(aside, ignored);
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
		ANPCX_CHECK(CheckOwnership(installation.executable));
		auto executable = installation.executable;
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
			return Replace(executable, replacement);
		};
		const auto installed = install();
		fs::remove_all(staging, error);
		ANPCX_CHECK(installed);
		return executable;
	}

	Result<fs::path> Rollback(const fs::path& executable)
	{
		const auto previous = Beside(executable, ".previous");
		std::error_code error;
		if (!fs::is_regular_file(previous, error))
		{
			return Fail("there is no earlier anpcx beside " + executable.string());
		}
		ANPCX_CHECK(CheckOwnership(executable));
		ANPCX_TRY(lock, FileLock::Acquire(Beside(executable, ".lock")));
		static_cast<void>(lock); // held to the end of the scope
		const auto replacement = Beside(executable, ".rollback");
		// A copy: `.previous` stays until the running program has taken its place.
		ANPCX_CHECK(Copy(previous, replacement));
		ANPCX_CHECK(Replace(executable, replacement));
		return executable;
	}
}
