#include <core/Hash.h>

#include <array>
#include <bit>
#include <cstdint>
#include <format>
#include <istream>

namespace anpcx
{
	namespace
	{
		constexpr std::size_t BlockBytes{ 64 };
		constexpr std::size_t LengthBytes{ 8 };

		// FIPS 180-4 round constants.
		constexpr std::array<std::uint32_t, BlockBytes> RoundConstants{
			0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
			0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
			0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
			0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
			0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
			0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
			0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
			0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
		};

		using State = std::array<std::uint32_t, 8>;

		void Compress(State& state, const std::string_view block)
		{
			std::array<std::uint32_t, BlockBytes> words{};
			for (auto i = std::size_t{ 0 }; i < BlockBytes; ++i)
			{
				words.at(i / 4) = (words.at(i / 4) << 8U) | static_cast<unsigned char>(block.at(i));
			}
			for (auto i = std::size_t{ 16 }; i < BlockBytes; ++i)
			{
				const auto previous = words.at(i - 15);
				const auto recent = words.at(i - 2);
				const auto s0 = std::rotr(previous, 7) ^ std::rotr(previous, 18) ^ (previous >> 3U);
				const auto s1 = std::rotr(recent, 17) ^ std::rotr(recent, 19) ^ (recent >> 10U);
				words.at(i) = words.at(i - 16) + s0 + words.at(i - 7) + s1;
			}
			auto work = state;
			for (auto i = std::size_t{ 0 }; i < BlockBytes; ++i)
			{
				const auto [a, b, c, d, e, f, g, h] = work;
				const auto sum1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
				const auto sum0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
				const auto first = h + sum1 + ((e & f) ^ (~e & g)) + RoundConstants.at(i) + words.at(i);
				const auto second = sum0 + ((a & b) ^ (a & c) ^ (b & c));
				work = { first + second, a, b, c, d + first, e, f, g };
			}
			for (auto i = std::size_t{ 0 }; i < state.size(); ++i) { state.at(i) += work.at(i); }
		}
	}

	namespace
	{
		constexpr State InitialState{ 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
			                          0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
		constexpr std::size_t ChunkBytes{ 1024 * BlockBytes };

		// Pads the last, incomplete part of a message of `total` bytes and returns the digest.
		std::string Finish(State state, const std::string_view tail, const std::uint64_t total)
		{
			std::string message{ tail };
			message.push_back('\x80');
			while (message.size() % BlockBytes != BlockBytes - LengthBytes) { message.push_back('\0'); }
			const auto bits = total * 8U;
			for (auto shift = 56U;; shift -= 8U)
			{
				message.push_back(static_cast<char>(bits >> shift));
				if (shift == 0U)
				{
					break;
				}
			}
			const std::string_view padded{ message };
			for (auto offset = std::size_t{ 0 }; offset < padded.size(); offset += BlockBytes)
			{
				Compress(state, padded.substr(offset, BlockBytes));
			}
			std::string hex;
			for (const auto word : state) { hex += std::format("{:08x}", word); }
			return hex;
		}

		// Returns what is left over after the whole blocks.
		std::string_view CompressBlocks(State& state, std::string_view data)
		{
			while (data.size() >= BlockBytes)
			{
				Compress(state, data.substr(0, BlockBytes));
				data.remove_prefix(BlockBytes);
			}
			return data;
		}
	}

	std::string Sha256(const std::string_view data)
	{
		auto state = InitialState;
		const auto tail = CompressBlocks(state, data);
		return Finish(state, tail, data.size());
	}

	std::string Sha256(std::istream& data)
	{
		auto state = InitialState;
		std::string chunk(ChunkBytes, '\0');
		std::uint64_t total{ 0 };
		while (true)
		{
			// read() stops short only at the end, so every chunk but the last is whole blocks.
			data.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
			const auto count = static_cast<std::size_t>(data.gcount());
			total += count;
			const auto tail = CompressBlocks(state, std::string_view{ chunk }.substr(0, count));
			if (count < chunk.size())
			{
				return Finish(state, tail, total);
			}
		}
	}
}
