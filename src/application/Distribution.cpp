#include <application/Distribution.h>

#include <core/Hash.h>
#include <core/Text.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <ranges>
#include <set>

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

		// "./a/" and "a" are one entry, and on some file systems "A" is too.
		std::string Key(const std::string_view name)
		{
			auto key = fs::path{ name }.lexically_normal().generic_string();
			if (key.ends_with('/'))
			{
				key.pop_back();
			}
			std::ranges::transform(key, key.begin(), [](const unsigned char c) {
				return static_cast<char>((c == '\\') ? '/' : std::tolower(c));
			});
			return key;
		}

		// A symbolic link's target, relative to the link: ".." only in front, so that it cannot climb out through
		// another link.
		bool IsSafeTarget(const std::string_view name, const std::string_view target)
		{
			const fs::path path{ target };
			if (target.empty() || path.has_root_path() || target.contains('\\'))
			{
				return false;
			}
			auto isDescending = false;
			for (const auto& part : path)
			{
				if ((part == "..") && isDescending)
				{
					return false;
				}
				isDescending = isDescending || (part != "..");
			}
			const auto reached = (fs::path{ Key(name) }.parent_path() / path).lexically_normal();
			return reached.empty() || (*reached.begin() != "..");
		}

		struct ArchiveEntries
		{
			std::set<std::string> symbolic;  /**< symbolic links */
			std::vector<std::string> others; /**< files, directories, and both ends of a hard link */
			bool hasForeignName{ false };    /**< one that Key may not fold as the file system does */
		};

		Result<> Refuse(const std::string_view why, const std::string_view name)
		{
			return Fail("the archive " + std::string{ why } + ": " + std::string{ name }, ErrorKind::Failed);
		}

		// The target after "<name><arrow>"; empty unless that is in the line exactly once, as an owner's name can
		// hold it too.
		std::string_view TargetOf(const std::string_view line, const std::string_view name, const std::string_view arrow)
		{
			const auto marker = std::string{ name } + std::string{ arrow };
			const auto at = line.find(marker);
			return ((at == std::string_view::npos) || (line.rfind(marker) != at)) ? std::string_view{} :
			                                                                        line.substr(at + marker.size());
		}

		// One entry, as the long listing describes it.
		Result<> AddEntry(ArchiveEntries& found, const std::string_view name, const std::string_view line)
		{
			if (!IsSafeEntry(name))
			{
				return Refuse("has a file that would leave its directory", name);
			}
			found.hasForeignName = found.hasForeignName || name.contains('\\') ||
			    std::ranges::any_of(name, [](const char c) { return static_cast<unsigned char>(c) >= 0x80; });
			// A hard link that carries data is listed as a plain file.
			const auto isHard = line.contains(" link to ") || line.starts_with('h');
			if (line.starts_with('l'))
			{
				const auto target = TargetOf(line, name, " -> ");
				if (isHard || !IsSafeTarget(name, target) || !found.symbolic.insert(Key(name)).second)
				{
					return Refuse("has a link that leaves its directory", name);
				}
				return {};
			}
			found.others.push_back(Key(name));
			if (!isHard)
			{
				return {};
			}
			const auto target = TargetOf(line, name, " link to ");
			if (!IsSafeEntry(target))
			{
				return Refuse("has a hard link that leaves its directory", name);
			}
			found.others.push_back(Key(target));
			return {};
		}

		// Nothing is written through or over a symbolic link.
		Result<> CheckThroughLinks(const ArchiveEntries& found)
		{
			if (found.symbolic.empty())
			{
				return {};
			}
			if (found.hasForeignName)
			{
				return Fail("the archive mixes links with names that are not plain ASCII", ErrorKind::Failed);
			}
			const auto isBelow = [&](const std::string& entry) {
				for (auto slash = entry.find('/'); slash != std::string::npos; slash = entry.find('/', slash + 1))
				{
					if (found.symbolic.contains(entry.substr(0, slash)))
					{
						return true;
					}
				}
				return false;
			};
			for (const auto& entry : found.others)
			{
				if (isBelow(entry) || found.symbolic.contains(entry))
				{
					return Refuse("writes through a link", entry);
				}
			}
			for (const auto& link : found.symbolic)
			{
				if (isBelow(link))
				{
					return Refuse("writes through a link", link);
				}
			}
			return {};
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

	Result<> CheckEntries(const std::string_view names, const std::string_view details)
	{
		const auto entries = SplitLines(names);
		const auto described = SplitLines(details);
		if (entries.size() != described.size())
		{
			return Fail("the archive's two listings differ", ErrorKind::Failed);
		}
		ArchiveEntries found;
		for (std::size_t i{ 0 }; i < entries.size(); ++i)
		{
			if (const auto name = Trim(entries[i]); !name.empty())
			{
				ANPCX_CHECK(AddEntry(found, name, Trim(described[i])));
			}
		}
		return CheckThroughLinks(found);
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
		// Links show only in the long listing. shortcut: it unpacks the stream a second time.
		std::string details;
		auto describe = tar;
		describe.insert(describe.end(), { "tvf", archive.string() });
		ANPCX_TRY(described, Run({ .arguments = describe, .capture = &details }));
		if (described != 0)
		{
			return Fail("cannot read " + archive.string(), ErrorKind::Failed);
		}
		ANPCX_CHECK(CheckEntries(listing, details));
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
