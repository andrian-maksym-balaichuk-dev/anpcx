#include <anpcx/core/Sha256.h>

#include <gtest/gtest.h>

TEST(Sha256, GivenEmptyInputWhenHashedThenMatchesTheStandardVector)
{
	EXPECT_EQ(Anpcx::Sha256(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
}

TEST(Sha256, GivenShortInputWhenHashedThenMatchesTheStandardVector)
{
	EXPECT_EQ(Anpcx::Sha256("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST(Sha256, GivenManyBlocksWhenHashedThenMatchesTheStandardVector)
{
	EXPECT_EQ(Anpcx::Sha256(std::string(1000000, 'a')), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}
