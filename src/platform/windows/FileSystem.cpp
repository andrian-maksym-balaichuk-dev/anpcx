#include <platform/FileSystem.h>

#include <platform/Native.h>
#include <platform/windows/Windows.h>

namespace anpcx
{
	namespace
	{
		constexpr int ReplaceAttempts{ 50 };
		constexpr DWORD ReplaceDelayMilliseconds{ 20 };
	}

	int ProcessId()
	{
		return static_cast<int>(GetCurrentProcessId());
	}

	// A reader or a virus scanner holding the target makes this fail for a moment.
	std::error_code MoveOver(const std::filesystem::path& from, const std::filesystem::path& to)
	{
		std::error_code error;
		for (auto attempt = 0; attempt < ReplaceAttempts; ++attempt)
		{
			std::filesystem::rename(from, to, error);
			if (!error)
			{
				break;
			}
			Sleep(ReplaceDelayMilliseconds);
		}
		std::error_code ignored;
		if (error && std::filesystem::is_regular_file(to, ignored))
		{
			// A program that is running cannot be replaced, but it can be renamed. Whoever cleans up the temporary
			// files next deletes it.
			const auto aside = TemporarySibling(to);
			std::filesystem::rename(to, aside, error);
			if (error)
			{
				return error;
			}
			std::filesystem::rename(from, to, error);
			if (error)
			{
				std::filesystem::rename(aside, to, ignored);
				return error;
			}
			std::filesystem::remove(aside, ignored);
		}
		return error;
	}

	std::string ChangeStamp(const std::filesystem::path& path)
	{
		auto stamp = FileStamp(path);
		const auto file = OwnFile(CreateFileW(
		    path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
		    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
		FILE_BASIC_INFO information{};
		if (file && (GetFileInformationByHandleEx(file.get(), FileBasicInfo, &information, sizeof(information)) != 0))
		{
			stamp += ":" + std::to_string(information.ChangeTime.QuadPart);
		}
		return stamp;
	}

	bool IsWritable(const std::filesystem::path& directory)
	{
		// Permissions are access lists, so trying is the only reliable question.
		const auto probe = TemporarySibling(directory / "probe");
		return OwnFile(CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, nullptr)) != nullptr;
	}
}
