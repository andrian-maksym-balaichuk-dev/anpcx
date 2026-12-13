#include <platform/FileSystem.h>

#include <platform/Native.h>
#include <platform/windows/Windows.h>

#include <fstream>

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
		return error;
	}

	std::string ChangeStamp(const std::filesystem::path& path)
	{
		auto stamp = FileStamp(path);
		const auto file = CreateFileW(
		    path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
		    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file != INVALID_HANDLE_VALUE)
		{
			FILE_BASIC_INFO information{};
			if (GetFileInformationByHandleEx(file, FileBasicInfo, &information, sizeof(information)) != 0)
			{
				stamp += ":" + std::to_string(information.ChangeTime.QuadPart);
			}
			CloseHandle(file);
		}
		return stamp;
	}

	bool IsWritable(const std::filesystem::path& directory)
	{
		// Permissions are access lists, so trying is the only reliable question.
		const auto probe = TemporarySibling(directory / "probe");
		const auto file =
		    CreateFileA(probe.string().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
		if (file == INVALID_HANDLE_VALUE)
		{
			return false;
		}
		CloseHandle(file);
		return true;
	}
}
