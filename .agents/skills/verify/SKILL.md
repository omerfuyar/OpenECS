---
name: verify
description: Build and test OpenECS, OpenECS-std or OpenECS-examples, from a fresh checkout too. Use before a commit or a push, or when asked to build, test, check or verify a change. It sets up the submodules and packages, runs check.sh, the Debug build and the examples' tests, and reads failures without reading whole logs.
---

# Verify a change

Work from OpenECS's folder; OpenECS-std and OpenECS-examples are checked out in its `std/` and `examples/` (DESIGN.md, section 17.7).

## 1. Set up a fresh checkout, once

- If `dependencies/SDL/` is empty, run `git submodule update --init --recursive` (README.md).
- If there is no `build/Debug/`, install the packages with `.github/scripts/install-linux.sh`: gcc 14, cmake, ninja, SDL's system libraries and sway. Without sudo, as root, run its commands without `sudo`.
- The first Debug build compiles SDL and the other dependencies, which takes minutes: run it in the background. Later builds keep them.

## 2. Before each commit

Run the check script of the repository you changed: `.github/scripts/check.sh` in OpenECS, `std/` or `examples/`. It formats the changed C files and checks them with clang-tidy, checks the changed Lua files with the Lua language server, and prints only problems. clang-tidy needs a Debug build.

The Lua check runs only when `lua-language-server` is on the PATH. Install the version that the check `Lua (LuaLS)` uses, `LUALS_VERSION` in `.github/workflows/checks.yml`, once:

```sh
mkdir -p ~/.local/luals && curl -sSL https://github.com/LuaLS/lua-language-server/releases/download/3.19.2/lua-language-server-3.19.2-linux-x64.tar.gz | tar -xz -C ~/.local/luals
ln -sf ~/.local/luals/bin/lua-language-server ~/.local/bin/lua-language-server
```

## 3. Before pushing

A round is pushed once (AGENTS.md, Git), so run here, once, everything the checks run on Linux; only Windows is left to them (DESIGN.md, section 19.3). Each script prints only problems.

1. `.github/scripts/build.sh D` builds Debug with the static analyzer and the sanitizers, and the examples. It prints the last 40 lines of `build/shuild.log` only when it fails.
2. `.github/scripts/test.sh` runs every example's test with shuild's `--test`, and prints the log of each test that fails. While fixing one example, name it to run its tests alone: `.github/scripts/test.sh c12_sketch`; run them all once before pushing.
3. `.github/scripts/test-wayland.sh` runs the tests on Wayland, in sway.
4. `.github/scripts/desktop.sh build/Debug/bin/OpenECS` and `.github/scripts/definitions.sh build/Debug/bin/OpenECS`.
5. `.github/scripts/compilers.sh`, then `.github/scripts/build.sh R`, the Release build.
6. `.github/scripts/format.sh` in OpenECS, `std/` and `examples/` that the change touches, with clang-format 18 as `CLANG_FORMAT` (`.agents/notes.md`), and `.github/scripts/check.sh` in each of them: with no files named it checks what differs from `dev`.

## Reading failures

- Search logs instead of reading them: `grep -nE "(error|warning):" build/shuild.log | grep -v dependencies/`.
- Run one example's tests again: `.github/scripts/test.sh <example>`, such as `c12_sketch`; or one test file: `build/Debug/bin/OpenECS --test build/Debug/bin/examples/<example>/test.lua`.
- A failure is a fact to explain, not a flake to run again. Fix its cause.
