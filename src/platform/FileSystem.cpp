#include <platform/FileSystem.h>

#include <platform/Host.h>
#include <platform/Native.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <sstream>

namespace anpcx
{
	namespace fs = std::filesystem;

	std::optional<std::string> ReadFile(const fs::path& path)
	{
		std::error_code error;
		std::ifstream input{ path, std::ios::binary };
		if (!input || !fs::is_regular_file(path, error))
		{
			return std::nullopt;
		}
		std::ostringstream text;
		text << input.rdbuf();
		return std::move(text).str();
	}

	namespace
	{
		// Longer than a line of any log anpcx follows.
		constexpr std::uintmax_t MarkedBytes{ 256 };

		std::string ReadFrom(std::ifstream& input, const std::uintmax_t offset)
		{
			input.seekg(static_cast<std::streamoff>(offset));
			return { std::istreambuf_iterator<char>{ input }, {} };
		}
	}

	FileMark MarkEnd(const fs::path& path)
	{
		std::error_code error;
		const auto size = fs::file_size(path, error);
		auto input = std::make_shared<std::ifstream>(path, std::ios::binary);
		if (error || !*input)
		{
			return {};
		}
		const auto offset = size - std::min(size, MarkedBytes);
		if (CurrentHost() == HostOS::Windows)
		{
			auto snapshot = ReadFrom(*input, 0);
			return { .size = size, .tail = snapshot.substr(static_cast<std::size_t>(offset)), .snapshot = std::move(snapshot) };
		}
		auto tail = ReadFrom(*input, offset);
		return { .size = size, .tail = std::move(tail), .held = std::move(input) };
	}

	std::optional<std::string> ReadMarked(const FileMark& mark)
	{
		if (!mark.held)
		{
			return mark.snapshot;
		}
		mark.held->clear(); // reading to the end set its flags
		return ReadFrom(*mark.held, 0);
	}

	std::optional<std::string> ReadAppended(const fs::path& path, const FileMark& mark)
	{
		std::ifstream input{ path, std::ios::binary };
		if (!input)
		{
			return (mark.size == 0) ? std::optional{ std::string{} } : std::nullopt;
		}
		auto rest = ReadFrom(input, mark.size - mark.tail.size());
		if (!rest.starts_with(mark.tail))
		{
			return std::nullopt;
		}
		rest.erase(0, mark.tail.size());
		return rest;
	}

	Result<> WriteFile(const fs::path& path, const std::string_view content)
	{
		if (ReadFile(path) == content)
		{
			return {};
		}
		std::error_code error;
		if (path.has_parent_path())
		{
			fs::create_directories(path.parent_path(), error);
		}
		const auto temporary = TemporarySibling(path);
		{
			std::ofstream output{ temporary, std::ios::binary };
			output << content;
			output.close();
			if (!output)
			{
				fs::remove(temporary, error);
				return Fail("cannot write " + path.string());
			}
		}
		error = MoveOver(temporary, path);
		if (error)
		{
			const auto message = error.message();
			fs::remove(temporary, error);
			return Fail("cannot write " + path.string() + ": " + message);
		}
		return {};
	}

	fs::path TemporarySibling(const fs::path& path)
	{
		// Not the process id alone: containers sharing a cache reuse process ids.
		auto temporary = path;
		temporary += ".tmp" + std::to_string(ProcessId()) + "-" +
		    std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
		return temporary;
	}

	std::string FileStamp(const fs::path& path)
	{
		std::error_code error;
		const auto real = fs::canonical(path, error);
		if (error)
		{
			return path.string() + ":missing";
		}
		const auto size = fs::file_size(real, error);
		const auto time = fs::last_write_time(real, error).time_since_epoch().count();
		return real.string() + ":" + std::to_string(size) + ":" + std::to_string(static_cast<long long>(time));
	}
}
