#include <TestSupport.h>

#include <build/systems/direct/Inputs.h>

#include <nlohmann/json.hpp>

namespace
{
	namespace fs = std::filesystem;

	class Inputs : public anpcx::test::SandboxTest
	{
	protected:
		std::optional<std::string> Record(const std::string& header)
		{
			const auto source = File("main.cpp", "int main() {}\n");
			return anpcx::RecordInputs(
			    { .source = source, .headers = { File("asks.h", header).string() }, .startedAt = fs::file_time_type::max() });
		}
	};

	class Probe : public Inputs, public testing::WithParamInterface<const char*>
	{
	};

	TEST_P(Probe, GivenAProbeForALiteralNameWhenRecordedThenTheNameIsLookedFor)
	{
		// Given
		const std::string header{ GetParam() };

		// When
		const auto record = Record(header);

		// Then
		ASSERT_TRUE(record.has_value());
		const auto wanted = nlohmann::json::parse(record.value_or("{}")).at("headers").get<std::vector<std::string>>();
		EXPECT_TRUE(std::ranges::contains(wanted, "extra.h")) << record.value_or("");
	}

	INSTANTIATE_TEST_SUITE_P(
	    Spellings, Probe,
	    testing::Values(
	        "#if __has_include(\"extra.h\")\n#endif\n", "#if __has_include ( <extra.h> )\n#endif\n",
	        "#if __has_include_next(<extra.h>)\n#endif\n", "#if FMT_HAS_INCLUDE(<extra.h>)\n#endif\n"));

	TEST_F(Inputs, GivenAProbeThatTakesItsNameFromAMacroWhenRecordedThenTheBinaryIsNeverReused)
	{
		// Given
		const std::string header{ "#define ASK(name) __has_include(name)\n" };

		// When
		const auto record = Record(header);

		// Then
		EXPECT_FALSE(record.has_value());
	}
}
