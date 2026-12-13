#include <package/providers/conan/Conflict.h>

#include <nlohmann/json.hpp>

#include <algorithm>

namespace anpcx
{
	namespace
	{
		using Json = nlohmann::json;

		std::string_view NameOf(const std::string_view reference)
		{
			return reference.substr(0, reference.find('/'));
		}

		std::string VersionOf(const std::string_view reference)
		{
			const auto slash = reference.find('/');
			return (slash == std::string_view::npos) ? std::string{} : std::string{ reference.substr(slash + 1) };
		}

		Conflict::Side ReadSide(const Json& branch)
		{
			const auto by = branch.value("src_ref", "");
			return { .by = (by == "None") ? std::string{} : by, .wants = branch.at("require").at("require") };
		}
	}

	std::optional<Conflict> ParseConflict(const std::string_view graph)
	try
	{
		const auto error = Json::parse(graph).at("graph").at("error");
		if (error.at("type") != "conflict")
		{
			return std::nullopt;
		}
		return Conflict{ .package = error.at("name"), .sides = { ReadSide(error.at("branch1")), ReadSide(error.at("branch2")) } };
	}
	catch (const Json::exception&)
	{
		return std::nullopt;
	}

	std::optional<std::string> Relax(Relaxation& relaxation, const Conflict& conflict)
	{
		auto& packages = relaxation.packages;
		const auto find = [&](const std::string_view name) {
			return std::ranges::find(packages, name, &Requirement::name);
		};
		const auto shared = find(conflict.package);
		if ((shared != packages.end()) && (shared + 1 != packages.end()) && IsRange(shared->version) &&
		    relaxation.moved.insert(conflict.package).second)
		{
			std::rotate(shared, shared + 1, packages.end());
			return "asking for " + conflict.package + " after the packages that need it";
		}
		if (!relaxation.mayHoldBack)
		{
			return std::nullopt;
		}
		// The second side is the one Conan reached later, so the one to give way first.
		for (const auto* const side : { &conflict.sides.back(), &conflict.sides.front() })
		{
			const auto found = find(NameOf(side->by));
			if (side->by.empty() || (found == packages.end()) ||
			    ((found->version != "*") && !relaxation.narrowed.contains(found->name)))
			{
				continue;
			}
			// "name/1.0@user/channel" also has a user, which a range does not take.
			const auto version = VersionOf(side->by);
			auto bound = "<" + version.substr(0, version.find_first_of("@#"));
			if (found->version == bound) // Conan ignored it, as a lockfile can make it
			{
				continue;
			}
			found->version = std::move(bound);
			relaxation.narrowed.insert(found->name);
			return "trying " + found->name + " older than " + found->version.substr(1) + " because of " + conflict.package;
		}
		return std::nullopt;
	}

	std::string Explain(const Conflict& conflict, const std::vector<Requirement>& declared)
	{
		const auto own = std::ranges::find(declared, conflict.package, &Requirement::name);
		std::string text{ "no versions satisfy every requirement of " + conflict.package + ":" };
		std::string other;
		for (const auto& side : conflict.sides)
		{
			const auto isOwn = side.by.empty() && (own != declared.end());
			text += "\n  " + (side.by.empty() ? std::string{ "you ask for " } : side.by + " needs ") +
			    (isOwn ? conflict.package + "@" + own->version : side.wants);
			if (!side.by.empty())
			{
				other = VersionOf(side.wants);
			}
		}
		if ((own != declared.end()) && !other.empty() && !IsRange(other) && !other.starts_with('['))
		{
			return text + "\nask for " + conflict.package + "@" + other + ", or leave its version out";
		}
		return text + "\ngive one of the packages that need it an older version with <package>@<version>";
	}
}
