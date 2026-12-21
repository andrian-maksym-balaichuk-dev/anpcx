"""Fails when a source under src/ includes a module it must not depend on."""
import pathlib
import re
import sys

SRC = pathlib.Path(__file__).resolve().parent.parent / "src"
BASE = {"model", "integration", "core", "config", "platform", "artifact", "toolchain"}
CONTRACTS = {"registry", "integration", "package", "generator", "acceleration", "workspace", "build", "tool"}
# module -> the modules and single headers it may include; a concrete component may always include itself.
ALLOWED = {
    "core": {"core"},
    "platform": {"core", "platform"},
    "artifact": {"core", "platform", "artifact"},
    "toolchain": {"core", "model", "platform", "registry", "toolchain"},
    "toolchain/compilers": {"toolchain"},
    "registry": {"core", "platform", "registry"},
    "integration": {"core", "integration"},
    "acceleration": {"core", "model", "registry", "acceleration"},
    "acceleration/caches": {"core", "model", "acceleration"},
    "config": {"core", "config", "model"},
    "workspace": {"core", "config", "platform", "artifact", "workspace"},
    "package": {"core", "model", "config", "registry", "integration", "package"},
    "package/providers": BASE | {"package", "prefix"},
    "prefix": BASE | {"package", "prefix"},
    "model": {"model"},
    "generator": {"model", "registry", "generator"},
    "generator/generators": {"core", "model", "generator"},
    "tool": {"registry", "tool"},
    "tool/tools": {"tool"},
    "build": {"core", "platform", "model", "toolchain"} | CONTRACTS,
    "build/systems": BASE | {"workspace", "build", "registry", "acceleration"},
    "application": BASE | CONTRACTS | {"application"},
    "composition": {"application", "composition"},
    "cli": BASE | {"workspace", "package", "build", "registry", "application", "composition", "cli"},
}
# Concrete components: nothing but the registry generated into the build tree may name one.
COMPONENTS = ("providers", "systems", "generators", "caches", "compilers", "tools")


def area(path):
    """'package/providers/conan' for a component, else the top module."""
    parts = path.split("/")
    if len(parts) > 3 and parts[1] in COMPONENTS:
        return "/".join(parts[:3])
    return parts[0]


def main():
    violations = []
    for file in sorted(SRC.rglob("*")):
        if file.suffix not in (".h", ".cpp"):
            continue
        name = file.relative_to(SRC).as_posix()
        own = area(name)
        is_component = own.count("/") == 2
        allowed = ALLOWED["/".join(own.split("/")[:2]) if is_component else own]
        for included in re.findall(r"^\s*#include <([a-z]+/[^>]+)>", file.read_text(), re.MULTILINE):
            target = area(included)
            if target.count("/") == 2:
                is_allowed = target == own
            else:
                # Anything that is not a module of ours, e.g. <nlohmann/json.hpp>, is allowed.
                is_allowed = target in allowed or included in allowed or target not in ALLOWED
            if not is_allowed:
                violations.append(f"{name} includes <{included}>")
    print("\n".join(violations) or "dependencies are as declared")
    return 1 if violations else 0


if __name__ == "__main__":
    sys.exit(main())
