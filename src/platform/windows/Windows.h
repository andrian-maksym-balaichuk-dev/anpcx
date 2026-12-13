#pragma once

// The Win32 headers without the macros that collide with ordinary names.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <memory>
#include <string>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief Closes a native handle.
	 */
	struct HandleCloser
	{
		/**
		 * @brief Closes it.
		 *
		 * @param handle An open handle.
		 */
		void operator()(const HANDLE handle) const noexcept
		{
			CloseHandle(handle);
		}
	};

	/**
	 * @brief Owns a native handle; null when there is none.
	 */
	using UniqueHandle = std::unique_ptr<void, HandleCloser>;

	/**
	 * @brief Takes over what CreateFile returned.
	 *
	 * @param file The handle, or INVALID_HANDLE_VALUE.
	 * @return The owner; null for an invalid one.
	 */
	[[nodiscard]] inline UniqueHandle OwnFile(const HANDLE file)
	{
		return UniqueHandle{ (file == INVALID_HANDLE_VALUE) ? nullptr : file };
	}

	/**
	 * @brief Converts anpcx's text for a Windows function. Strings are UTF-8 everywhere else.
	 *
	 * @param text UTF-8.
	 * @return UTF-16.
	 */
	[[nodiscard]] inline std::wstring Widen(const std::string_view text)
	{
		const auto size = static_cast<int>(text.size());
		std::wstring wide(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), size, nullptr, 0)), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, text.data(), size, wide.data(), static_cast<int>(wide.size()));
		return wide;
	}

	/**
	 * @brief Converts what a Windows function returned.
	 *
	 * @param text UTF-16.
	 * @return UTF-8.
	 */
	[[nodiscard]] inline std::string Narrow(const std::wstring_view text)
	{
		const auto size = static_cast<int>(text.size());
		std::string narrow(static_cast<std::size_t>(WideCharToMultiByte(CP_UTF8, 0, text.data(), size, nullptr, 0, nullptr, nullptr)), '\0');
		WideCharToMultiByte(CP_UTF8, 0, text.data(), size, narrow.data(), static_cast<int>(narrow.size()), nullptr, nullptr);
		return narrow;
	}
}
