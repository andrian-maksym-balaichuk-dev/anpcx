#include <anpcx/core/Sha256.h>

#include <gtest/gtest.h>

#include <string>

namespace
{
	struct Vector
	{
		std::string input;
		std::string digest;
	};

	class Sha256Vectors : public ::testing::TestWithParam<Vector>
	{};
}

TEST_P(Sha256Vectors, GivenAStandardInputWhenHashedThenMatchesTheStandardDigest)
{
	// Given
	const auto& vector = GetParam();

	// When
	const auto digest = anpcx::Sha256(vector.input);

	// Then
	EXPECT_EQ(digest, vector.digest);
}

INSTANTIATE_TEST_SUITE_P(
    Fips,
    Sha256Vectors,
    ::testing::Values(
        Vector{ "", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" },
        Vector{ "abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" },
        Vector{ std::string(1000000, 'a'), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0" }));
