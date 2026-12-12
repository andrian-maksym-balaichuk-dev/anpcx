# Security

## Trust model
Building a project runs its code: CMake scripts, compilers it selects, tests, and Conan recipes.
anpcx has no sandbox. Use `anpcx inspect` to look at an untrusted repository; it executes nothing.

anpcx runs tools without a shell, validates names and versions before writing them into generated
files, and writes its own files atomically. Archive download and extraction are done by Conan and
CMake, not by anpcx. Tools are found through `PATH`.

## Reporting
There is no public repository yet, so no private reporting channel. Add one before publishing.
