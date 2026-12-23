# Notes

Notes for agents and the owner that belong in no other document: why the tools are set up as they are. They load only when read; AGENTS.md names this file.

## Tools

- The build scripts define `SHUC_COMPILE_DATABASE`, so shuild writes `compile_commands.json` in each repository's folder: the command that compiles each C file, of the last build. `.github/scripts/check.sh` runs clang-tidy on it, through a copy in `build/tidy/` without gcc's `-fanalyzer`, which clang does not have. clangd reads the same database, so editors with clangd, and Claude Code through a clangd plugin, see each file's real flags; git ignores `.clangd`, so each person's own drops gcc's flags with `CompileFlags: { Remove: [-fanalyzer, -fno-analyzer] }`.
- OpenECS's `.luarc.json` leaves `include/ecs.lua` out of the workspace, as the build's copy is in its library and LuaLS would see each class twice; the check `Lua (LuaLS)`, which runs without a build, checks it.
- The check `Lua (LuaLS)` and `check.sh` both read `.github/luarc.json`, with `--configpath`, in place of the `.luarc.json` that the build writes for editors, in OpenECS, std and the examples alike; std's and the examples' name `../include`, OpenECS's `ecs.lua`, as a library. LuaLS also reads the build's `.luarc.json` for each setting that the named file leaves out, so `.github/luarc.json` gives every setting that the build's does, `workspace.ignoreDir` too, which otherwise left out std's types in a built checkout. So a check that passes here passes there.
- The core's build gives the dependencies' headers as system headers (`-isystem`), so clang-tidy leaves their macros alone, such as stb_ds's `arrput`.
- In a cloud session of Claude Code, `.agents/hooks/session-start.sh` installs at its start what the build, `check.sh` and the tests need, and checks out the submodules; elsewhere it does nothing.
- The plugin `clangd-lsp` gives Claude Code clangd's errors after each edit, from `compile_commands.json`. It needs `clangd` on the PATH and works only in local sessions; cloud sessions start no language servers. Each person installs it once with `claude plugin install clangd-lsp@claude-plugins-official --scope project`, and drops gcc's flags in a `.clangd` of their own (above).
- `check.sh` checks Lua files with LuaLS over the whole folder, because LuaLS, up to 3.19.2, finds nothing in a file that it checks alone, and prints every problem, as the check does, since a change to one file can break another.
- `check.sh` skips clang-tidy on `src/base/Sanitizers.c`: it includes gcc's sanitizer headers, which clang does not have.
- Checks that are off in `.clang-tidy`, because they only flagged ordinary C here:
  - `bugprone-multi-level-implicit-pointer-conversion`: `void *` with `memcpy`, `qsort` and stb_ds.
  - `bugprone-assignment-in-if-condition`, its newer name `bugprone-assignment-in-selection-statement`, and `bugprone-inc-dec-in-conditions`: deliberate, in chains of `||` and `&&`.
  - `bugprone-signed-bitwise`: flags (`int`) tested against enum values, such as `event->modifiers & ECSModifier_Shift`.
  - `bugprone-narrowing-conversions`: gcc's `-Wconversion` covers it.
  - `bugprone-branch-clone`: branches in a fixed order that do the same thing for different reasons.
  - `cert-err33-c`: unchecked `fprintf` and `fputs` to stderr. `SHUWUR` marks the results that must be checked.
  - `misc-include-cleaner`: the core includes through glue headers such as `stb/stbSDL3.h`.
- `readability-function-cognitive-complexity` ignores what macros expand to (`IgnoreMacros`). stb_ds's `arrput`, `SDL_assert`, Clay's `CLAY` and `SHUResult_String` expand into nested conditionals that a reader never sees; counted, they put almost every function that uses them over the threshold.
- Names that the naming checks cannot tell apart: a function pointer is PascalCase as a field, parameter or variable, so any PascalCase parameter or variable passes. A table of constants inside a function is UPPER_CASE, so any UPPER_CASE variable passes.
- clang-format splits chained conditionals, `a ? b : c ? d : e`, onto aligned lines; no option keeps them on one line without changing other code. `StatementMacros` names macros that make whole definitions, such as `ECSIMenus_WorkspaceFunctions`.
- The check `Format` uses clang-format 18, Ubuntu 24.04's. Another version may format some lines differently; format with 18. `check.sh`, `format.sh` and the hook `format.sh` run the clang-format that `CLANG_FORMAT` names, so one installed beside a newer one is used, such as PyPI's: `python3 -m venv ~/.local/clang-format-18 && ~/.local/clang-format-18/bin/pip install clang-format==18.1.8`, then `CLANG_FORMAT=~/.local/clang-format-18/bin/clang-format`.

## Agents

- The files are laid out for Claude Code and Antigravity alike. Each reads `AGENTS.md`: Claude Code when a folder has no `CLAUDE.md`, from its version 2.1.277. Neither reads the other's settings, so `.claude/settings.json` and `.agents/hooks.json` run the same scripts of `.agents/hooks/`.
- Antigravity reads the `AGENTS.md` of its workspace and of the folders above it up to the repository's root, but not those of the folders below. So OpenECS's `AGENTS.md` says to read `std/AGENTS.md` and `examples/AGENTS.md` before working there.
- Antigravity reads skills from `.agents/skills/`, and Claude Code only from `.claude/skills/`, so `.claude/skills` is a link to `.agents/skills/`. On Windows, git checks a link out as a link only with `core.symlinks` on.
- Antigravity runs the commands of `.agents/hooks.json` in `.agents/`, so their paths start there, and gives a hook no folder of the project in its environment. It gives the edited file's path as `toolCall.args.Path`, and Claude Code as `tool_input.file_path`; `format.sh` reads either.
- Antigravity has no rule in a project's files that keeps it out of a folder, as `.claude/settings.json`'s `deny` does for Claude Code, so `guard.sh` refuses its edits under `dependencies/`. A hook that fails lets the edit through.
- `session-start.sh` runs only in Claude Code's cloud sessions, which Antigravity has none of.
- One task per session; clear the context between unrelated tasks (Claude Code's `/clear`).
- Plan work across several files first, and review the plan before the code (Claude Code's plan mode, Antigravity's `--mode plan`).
- Review in a fresh session, not in the session that wrote the code.
- `.agents/skills/` holds the procedures that only some tasks need: verify, measure, release, submodule-bump, interface-change, pull-requests, plugin, review and audit. They load only when a task needs them, so they cost nothing otherwise.
