---
name: code-comments
description: Use before writing, editing or reviewing any code comment in this repo.
---

# Code comments

## Before you write one
- Write a comment only for something the reader can't work out from the code, types and names.
- First try a better name or a clearer structure. Write the comment only if that still isn't enough.
- Check it against the code: it must match what the code does now.

## What to write about
Why the code exists or looks the way it does, never what it does.
- A function that behaves differently from what the reader would expect. Name the function and say what it actually does.
- Ownership or pointer details, such as a copy holding stale pointers that are ignored on purpose.
- A call left out on purpose. Say where that work happens instead.
- Safe repeat calls the caller would doubt.
- An order requirement: "Set X before calling Y; Y reads X."
- Why a return value that looks wrong is correct.
- A workaround. Name the concrete limit behind it (tool, version, bug).

## How to write it
- Name things directly. Don't use "this", "that" or "it" without saying what they refer to.
- One line where possible.
- Put it next to the code that depends on it. Implementation notes go in the .cpp, not on a field in the header.
- Describe the code as it is now, not features you plan to add.

## Don't write
- What the name, the (void) or the visible code already says.
- Patterns used across the whole module.
- Who calls the code.
- Comments about how readable the code is.

## Headers
Every type and function in a header has a Doxygen block. Fields use a trailing `/**< */` where the name is not enough.
A function that implements a documented contract uses `@copydoc Type::member`.
Add `@throws` only for something that really throws.

```cpp
/**
 * @brief Executes an external process.
 *
 * @param command Command to execute.
 * @return Process execution result.
 * @throws ProcessError If execution cannot start.
 */
```
