#pragma once

#include <core/Result.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief Where anpcx keeps what the user asked it to install. Not the cache, which `cache clean` empties.
	 *
	 * @return The directory; empty when the user has no home.
	 */
	[[nodiscard]] std::filesystem::path DataDirectory();

	/**
	 * @brief Fetches a file with curl, over https or from a local file.
	 *
	 * @param url Where from.
	 * @param file Where to.
	 * @return An error when curl is missing or fails.
	 */
	[[nodiscard]] Result<> Download(const std::string& url, const std::filesystem::path& file);

	/**
	 * @brief Unpacks an archive into an empty directory. Refuses names and links that would lead outside of it.
	 *
	 * @param archive A zip or tar archive whose origin was verified.
	 * @param directory Where to; it is created.
	 * @return An error when it cannot be unpacked safely.
	 */
	[[nodiscard]] Result<> Extract(const std::filesystem::path& archive, const std::filesystem::path& directory);

	/**
	 * @brief Whether a name inside an archive stays inside the directory it is unpacked into.
	 *
	 * @param name The name.
	 * @return True when it does.
	 */
	[[nodiscard]] bool IsSafeEntry(std::string_view name);

	/**
	 * @brief Judges an archive's listing before anything is unpacked. Refused: a name that leaves the directory, a link
	 *        that points outside it or through another link, an entry below a symbolic link or of the same name, and a
	 *        link line that cannot be read.
	 *
	 * @param names The output of `tar tf`.
	 * @param details The output of `tar tvf`, line by line the same entries.
	 * @return Why it is refused.
	 */
	[[nodiscard]] Result<> CheckEntries(std::string_view names, std::string_view details);

	/**
	 * @brief Compares a file with a SHA-256 digest.
	 *
	 * @param file The file.
	 * @param digest Lowercase hex.
	 * @return An error when it differs or the file cannot be read.
	 */
	[[nodiscard]] Result<> CheckDigest(const std::filesystem::path& file, const std::string& digest);

	/**
	 * @brief Checks an `ssh-keygen -Y sign -n anpcx` signature.
	 *
	 * @param file What was signed.
	 * @param signature The signature file.
	 * @param publicKey The only key that is trusted, as in `id.pub`.
	 * @return An error when the signature is not that key's.
	 */
	[[nodiscard]] Result<>
	CheckSignature(const std::filesystem::path& file, const std::filesystem::path& signature, const std::string& publicKey);

	/**
	 * @brief The first file of a name below a directory.
	 *
	 * @param directory Where to look.
	 * @param name The file name.
	 * @return Its path; empty when there is none.
	 */
	[[nodiscard]] std::filesystem::path FindFile(const std::filesystem::path& directory, std::string_view name);
}
