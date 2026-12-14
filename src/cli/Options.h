#pragma once

#include <application/SyncService.h>
#include <build/Request.h>
#include <cli/Tree.h>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace anpcx
{
	/**
	 * @brief How a command prints its result.
	 */
	enum class OutputFormat : std::uint8_t
	{
		Text,
		Json
	};

	/**
	 * @brief A parsed command line.
	 */
	struct Options
	{
		std::vector<std::string> words;       /**< the command and its operands */
		std::vector<std::string> packages;    /**< --with */
		std::vector<std::string> passthrough; /**< after "--" */
		BuildOptions build;
		TreeView tree;                          /**< --depth, --package and --invert */
		std::optional<std::size_t> runs;        /**< bench --runs */
		std::optional<std::size_t> warmup;      /**< bench --warmup */
		std::string scenario;                   /**< bench --scenario */
		std::string save;                       /**< bench --save */
		std::string prefix; /**< --prefix: where `install` copies to */
		std::string baseline;                   /**< bench --baseline */
		bool isBuildWanted{ false };            /**< optimize --build */
		bool isGlobal{ false };                 /**< toolchain --global */
		bool isEverything{ false };             /**< clean --all */
		bool isDryRun{ false };                 /**< clean, cache clean --dry-run */
		bool isWaiting{ false };                /**< cache clean --wait */
		std::string program;                    /**< how anpcx itself was started */
		std::string toolchainNote;              /**< what the toolchain selection did, for `why` */
		std::optional<Result<Project>> project; /**< the one around the working directory, once looked for */
		std::string topic;                      /**< why --provider, --rebuild, ... without the dashes */
		std::string compare;                    /**< bench --compare */
		std::string touch;                      /**< bench --touch */
		std::string apply;                      /**< optimize --apply */
		std::string focus;                      /**< optimize --dependencies or --memory */
		bool isCheckOnly{ false };              /**< self update --check */
		std::string wantedVersion;              /**< self update --version */
		OutputFormat format{ OutputFormat::Text };
		SyncPolicy sync{ SyncPolicy::AfterEdit };
	};

	/**
	 * @brief Parses the command line.
	 *
	 * @param arguments The arguments without the program name.
	 * @return The options, or a usage error.
	 */
	[[nodiscard]] Result<Options> ParseOptions(std::span<const std::string> arguments);
}
