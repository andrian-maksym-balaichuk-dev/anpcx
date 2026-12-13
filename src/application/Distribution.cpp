#include <application/Distribution.h>

#include <core/Hash.h>
#include <core/Text.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>

#include <algorithm>
#include <fstream>
#include <ranges>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;

		// Above the largest LLVM release.
		constexpr std::string_view MostBytes{ "5000000000" };

		// CMake's own tar reads zip everywhere; GNU tar does not.
		Result<std::vector<std::string>> Archiver()
		{
			if (const auto cmake = Which("cmake"))
			{
				return std::vector<std::string>{ cmake->string(), "-E", "tar" };
			}
			if (const auto tar = Which("tar"))
			{
				return std::vector<std::string>{ tar->string() };
			}
			return Fail("unpacking needs cmake or tar on PATH");
		}

		bool StaysBelow(const fs::path& path, const fs::path& directory)
		{
			const auto relative = path.lexically_relative(directory);
			return !relative.empty() && (*relative.begin() != "..");
		}
	}

	fs::path DataDirectory()
	{
		if (const auto own = GetEnvironment("ANPCX_DATA_DIR"); !own.empty())
		{
			return own;
		}
		if (CurrentHost() == HostOS::Windows)
		{
			const auto local = GetEnvironment("LOCALAPPDATA");
			return local.empty() ? fs::path{} : fs::path{ local } / "anpcx/data";
		}
		if (const auto data = GetEnvironment("XDG_DATA_HOME"); !data.empty())
		{
			return fs::path{ data } / "anpcx";
		}
		const auto home = GetEnvironment("HOME");
		return home.empty() ? fs::path{} : fs::path{ home } / ".local/share/anpcx";
	}

	Result<> Download(const std::string& url, const fs::path& file)
	{
		const auto curl = Which("curl");
		if (!curl)
		{
			return Fail("downloading needs curl on PATH");
		}
		ANPCX_TRY(
		    code,
		    Run({ .arguments = { curl->string(), "--fail", "--location", "--silent", "--show-error", "--proto", "=https,file", "--proto-redir",
		                         "=https", "--max-filesize", std::string{ MostBytes }, "--output", file.string(), url },
		          .output = OutputRouting::Stderr }));
		return (code == 0) ? Result<>{} : Result<>{ Fail("cannot download " + url, ErrorKind::Failed) };
	}

	bool IsSafeEntry(const std::string_view name)
	{
		if (name.empty() || name.starts_with('/') || name.starts_with('\\') || ((name.size() > 1) && (name[1] == ':')))
		{
			return false;
		}
		return std::ranges::none_of(std::views::split(name, '/'), [](const auto& part) {
			const std::string_view text{ part.begin(), part.end() };
			return (text == "..") || text.contains("..\\") || text.ends_with("\\..");
		});
	}

	Result<> Extract(const fs::path& archive, const fs::path& directory)
	{
		ANPCX_TRY(tar, Archiver());
		std::string listing;
		auto list = tar;
		list.insert(list.end(), { "tf", archive.string() });
		ANPCX_TRY(listed, Run({ .arguments = list, .capture = &listing }));
		if (listed != 0)
		{
			return Fail("cannot read " + archive.string(), ErrorKind::Failed);
		}
		for (const auto line : SplitLines(listing))
		{
			if (!line.empty() && !IsSafeEntry(line))
			{
				return Fail(archive.string() + " has a file that would leave its directory: " + std::string{ line }, ErrorKind::Failed);
			}
		}
		std::error_code error;
		fs::create_directories(directory, error);
		if (error)
		{
			return Fail("cannot create " + directory.string() + ": " + error.message());
		}
		// cmake -E tar unpacks into the working directory.
		const auto previous = fs::current_path();
		auto unpack = tar;
		unpack.insert(unpack.end(), { "xf", fs::absolute(archive).string() });
		fs::current_path(directory);
		const auto code = Run({ .arguments = unpack, .output = OutputRouting::Stderr });
		fs::current_path(previous);
		if (!code || (*code != 0))
		{
			return Fail("cannot unpack " + archive.string(), ErrorKind::Failed);
		}
		const auto root = fs::canonical(directory);
		for (fs::recursive_directory_iterator it{ root, error }, end; !error && (it != end); it.increment(error))
		{
			if (it->is_symlink(error))
			{
				const auto target = fs::read_symlink(it->path(), error);
				if (target.is_absolute() || !StaysBelow((it->path().parent_path() / target).lexically_normal(), root))
				{
					return Fail(archive.string() + " has a link that leaves its directory: " + it->path().string(), ErrorKind::Failed);
				}
			}
		}
		return {};
	}

	Result<> CheckDigest(const fs::path& file, const std::string& digest)
	{
		std::ifstream stream{ file, std::ios::binary };
		if (!stream)
		{
			return Fail("cannot read " + file.string());
		}
		const auto actual = Sha256(stream);
		if (actual != digest)
		{
			return Fail(file.filename().string() + " has the checksum " + actual + ", not the published " + digest, ErrorKind::Failed);
		}
		return {};
	}

	Result<> CheckSignature(const fs::path& file, const fs::path& signature, const std::string& publicKey)
	{
		const auto keygen = Which("ssh-keygen");
		if (!keygen)
		{
			return Fail("checking a signature needs ssh-keygen on PATH");
		}
		auto signers = signature;
		signers += ".signers";
		ANPCX_CHECK(WriteFile(signers, "anpcx-release " + publicKey + "\n"));
		std::string output;
		ANPCX_TRY(
		    code,
		    Run({ .arguments = { keygen->string(), "-Y", "verify", "-f", signers.string(), "-I", "anpcx-release", "-n",
		                         "anpcx", "-s", signature.string() },
		          .capture = &output,
		          .input = file }));
		return (code == 0) ?
		    Result<>{} :
		    Result<>{ Fail("the signature of " + file.filename().string() + " is not trusted", ErrorKind::Failed) };
	}

	fs::path FindFile(const fs::path& directory, const std::string_view name)
	{
		std::error_code error;
		for (fs::recursive_directory_iterator it{ directory, error }, end; !error && (it != end); it.increment(error))
		{
			if (it->path().filename() == name)
			{
				return it->path();
			}
		}
		return {};
	}
}
