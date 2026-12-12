---
name: cpp-code
description: Use when writing, refactoring or reviewing C++ in this repo - naming, layout, file structure, ownership, API design, switch and enums, errors, modern C++23.
---

# C++ code

`.clang-format` and `.clang-tidy` enforce much of this. Follow the rest by hand. Existing code wins over a general habit.

## Files
- Headers and sources together in `src/<module>/`. Only templates and `constexpr` bodies stay in headers.
- PascalCase names: `src/<module>/Turns.h`, `Turns.cpp`, `tests/unit/<module>/TurnsTest.cpp`.
- `#pragma once` in every header.
- Angle-bracket includes, in blocks separated by one blank line:
  1. `<pch.h>` (only if the project has one), then the file's own header.
  2. Other project headers.
  3. Standard library.
- `using namespace` only in a `.cpp`, after the includes. Never in a header.

## Naming
| What | Style | Example |
|---|---|---|
| Namespace | lowercase, always | `anpcx`, `anpcx::detail` |
| Type, enum value | PascalCase | `anpcx::Turns`, `Turn::Unknown` |
| Function | PascalCase, a verb or a question | `Classify`, `HasAny`, `ArrowsOf` |
| Constant | PascalCase with the unit | `HalfTurnDegrees`, `StraightMaxDegrees` |
| Local, parameter | camelCase | `fromStart`, `toEnd` |
| Private member | `m_` prefix | `m_count` |

## Layout
- Tabs. Allman braces. 120 columns.
- Indent namespace contents. Write nested namespaces as `a::b::c`.
- Braces on every `if`, `for` and `while`. A tiny loop may be one line: `while (x > max) { x -= step; }`.
- Parenthesise each comparison in a compound condition: `if ((a < 2) || (b < 2))`.
- Parenthesise a ternary condition: `return (turn > 0.0) ? Turn::Left : Turn::Right;`.

## Functions
- File-local helpers and constants go in an anonymous namespace at the top of the `.cpp`.
- No magic numbers: a named `constexpr` with brace init, `constexpr double PositionScale{ 100000.0 };`.
- Guard clauses first and return early. No `else` after `return`.
- `const` on by-value parameters in definitions and on every local that does not change.
- `auto` when the right side shows the type: `auto toEnd = std::size_t{ 1 };`.
- Prefix `++i` and `--i`.
- One function, one job. Split it when a comment is needed to separate its halves.

## Interfaces
- `[[nodiscard]]` on every function whose result is the point of the call.
- `explicit` on single-argument constructors.
- `std::span` and `std::string_view` for read-only sequences and text.
- `noexcept` on moves, `swap` and functions that cannot fail.
- Return values, not out-parameters.
- `constexpr` where compile-time evaluation is possible.

## Ownership and lifetime
- RAII for every resource. No naked `new` or `delete`.
- `std::unique_ptr` owns; a raw pointer or reference only observes.
- Rule of zero. If one special member is needed, declare all five.
- A stored view or reference needs a stated lifetime.

## Switch and enums
- `enum class`, never a plain `enum`. Add an `Unknown` or `None` value when "no answer" is valid.
- List every enumerator. `-Wswitch-enum` flags a missing one even with a `default:`.
- `default:` asserts and returns the safe value, to catch out-of-range values:

```cpp
switch (turn)
{
case Turn::Left: return Go::Left;
case Turn::Right: return Go::Right;
case Turn::Unknown: return Go::None;
default:
	assert(false);
	return Go::None;
}
```
- Deliberate fallthrough is marked `[[fallthrough]];`.

## Errors
- A result the caller expects, such as "cannot classify", is a value: an `Unknown` enumerator, `std::optional`, or `std::expected` when the reason matters.
- Exceptions for failures the caller cannot expect. Destructors do not throw.
- `assert` for programmer errors only, never for input validation.

## Modern C++23
| Instead of | Use |
|---|---|
| raw loop for search, count, transform | `std::ranges` algorithms and views |
| `printf`, `iostream` formatting | `std::format`, `std::print` |
| pointer plus length | `std::span` |
| error codes with out-parameters | `std::expected` |
| SFINAE | concepts and `requires` |
| `M_PI`, hand-written constants | `std::numbers` |
| hand-written `==` and `<` | defaulted `operator<=>` |

## Comments
Follow the `code-comments` skill. A short line on why, above the code: `// Counter-clockwise is a left turn`.
