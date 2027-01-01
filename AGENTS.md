# AGENTS.md

Instructions for AI agents, such as Claude Code and Antigravity, working in this repository. Read this file fully before doing anything.

This is the only file written for agents. Everything else is written for humans. This file does not repeat project information; it tells you where to find it.

## Where things are

| File                             | What it holds                                                                                                    |
| -------------------------------- | ---------------------------------------------------------------------------------------------------------------- |
| [README.md](README.md)           | Short introduction, cloning and building.                                                                        |
| [docs/DESIGN.md](docs/DESIGN.md) | What OpenECS is and how it is built: scope, principles (section 0), section map, and chapters in `docs/design/`. |
| [docs/GUIDE.md](docs/GUIDE.md)   | How to use a tool made with OpenECS: starting it, its files, and the first keys.                                 |
| [docs/TODO.md](docs/TODO.md)     | Open questions and pending tasks, of OpenECS and the repositories it ships.                                      |

Before you propose or change anything, read the Contents of `docs/DESIGN.md`, then section 0 and every chapter in `docs/design/` the task touches. Read `docs/DESIGN.md` section 1 (`docs/design/01-conventions-and-structure.md`) before you write code. `std/` and `examples/` have their own AGENTS.md: read it before you work there, since not every agent loads a nested one.

| Path            | What it holds                                                                                                                                                                                                                                                 |
| --------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `include/`      | Headers: the plugin header and the core's module headers, and `ecs.lua` for editors (`docs/DESIGN.md`, sections 1.5 and 9.6).                                                                                                                                 |
| `src/`          | The core's source files.                                                                                                                                                                                                                                      |
| `std/`          | Submodule: OpenECS-std, the standard plugins and first-party presets (`docs/DESIGN.md`, sections 17.7 and 20).                                                                                                                                                |
| `examples/`     | Submodule: OpenECS-examples, examples for plugin authors (`docs/DESIGN.md`, sections 17.6 and 17.7).                                                                                                                                                          |
| `dependencies/` | Third-party git submodules.                                                                                                                                                                                                                                   |
| `resources/`    | Files the program loads at run time.                                                                                                                                                                                                                          |
| `shuild.c`      | The build script (see README.md).                                                                                                                                                                                                                             |
| `.github/`      | Checks, release workflow and their scripts, rulesets and release descriptions (`docs/DESIGN.md`, section 19).                                                                                                                                                 |
| `.clang-format` | How clang-format formats the C code (`docs/DESIGN.md`, section 1.6).                                                                                                                                                                                          |
| `.clang-tidy`   | What clang-tidy checks in the C code: names (`docs/DESIGN.md`, sections 1.2 and 1.6), how complex functions are, and common bugs.                                                                                                                             |
| `.agents/`      | What every agent uses: `skills/`, procedures such as releases; `hooks/`, which format each C file an agent edits and keep agents out of `dependencies/`; `hooks.json`, which runs them for Antigravity; and `notes.md`, why the tools are set up as they are. |
| `.claude/`      | Claude Code's settings, which run the same hooks, and `skills`, a link to `.agents/skills/`.                                                                                                                                                                  |
| `LICENSE.md`    | OpenECS's license, 0BSD.                                                                                                                                                                                                                                      |

## Current stage

The implementation has started. Build it in small milestones, and keep `docs/DESIGN.md` and `docs/design/` in step with the code.

## How to work with the owner

1. **Apply good solutions, then inform.** When research gives you a working, well-supported solution, write it into the documents as decided and tell the owner what you decided and why. Do not ask first.
2. **Ask when it is really unsure,** or when it is a matter of the owner's taste. Then explain the options and trade-offs, and recommend one. Ask all open questions together, in one batch at the end of your work; the owner answers them at once. Do not assume; the project must not be misunderstood.
3. **Research before proposing.** Check the facts in documentation, source code or on the web. Show the evidence in your reply, not in the documents.
4. **Design first.** Focus on the design of the product, not on implementation, unless asked otherwise.
5. **Correct the owner** when an idea would cause problems, and say why. Do not follow any idea blindly, including the owner's.
6. **Do not be afraid** to delete things, to propose the opposite, or to change the design when it makes sense.
7. **Examples are ideas, not constraints.** Think widely and long term.
8. **Keep one source of truth.** When a decision is made, write it in the one place it belongs and remove it from TODO.md.
9. **Recommend no exceptions.** The owner wants as few exceptions as possible (DESIGN.md, section 0.6, "No exceptions"). When the code and a rule differ, recommend changing the code to follow the rule, not writing an exception into the documents. When a rule needs an exception, redesign the rule. Never offer an exception as the recommended option.
10. **Recommend libraries.** When a trusted, widely used library would make development or maintenance easier, for example for strings or containers, recommend it. Check SDL first; it may already have what is needed.
11. **Ask nothing that is settled.** Before you ask, search DESIGN.md for the topic and look at how the neighbouring feature works, and follow it. Ask only about the owner's taste or the scope.
12. **Fix the cause.** When the owner reports a problem, find its cause and every place that shares it. When the cause is foundational, say so and propose the larger change, rather than a fix in one place.
13. **Go on once a plan is agreed.** Go from one agreed milestone to the next without asking whether to start. Ask only about the choices that are still open.
14. **Think of feedback generically.** When the owner points to a specific file or example, search the entire codebase (and companion repositories) for the same pattern and apply or record it consistently everywhere.
15. **Hold a design against the principles before you show it.** Take the principles of the repository's DESIGN.md, section 0, one by one, and say in the plan what each part would come to know of the others. Change a design that breaks one; when what the owner asks for breaks one, say so before anything is built. What is built already, or was agreed for one case, is no permission for the next: check it too, and do not stretch an answer of the owner's beyond what was asked.

## Boundaries

### Always

- Write text and code for a human reader: simple, short and easy to read. Do not bloat.
- Keep `include/OpenECS.h` and `include/ecs.lua` in step, with every reference and document (DESIGN.md, section 11.5).
- Every change of behaviour, however small, changes the documents that describe it in the same commit: DESIGN.md, GUIDE.md, TODO.md, `include/ecs.lua` and `include/OpenECS.h`, and std's and the examples' documents for a change there. Before each commit, search the documents for the feature's names and read what they say against the code.
- Keep the documents and the behaviour in step, always. A comment that names a section, such as "DESIGN 12.6", is the reference between them: before each commit, search the code and the documents for the names and the sections a change touches, and update every place that describes it.
- Check your work as [Checks](#checks) says.
- When a new feature of the core would make older code of a plugin or an example simpler, change that code in the same piece of work, or add it to TODO.md.
- Edit a README.md as any other document, and name the change in your report.

### Ask first

- Changing anything that is marked as decided.
- Adding a dependency.
- Changing submodules, except moving `std/` and `examples/` to a newer commit of their repository's `dev`, or to the head of their branch of the same name (DESIGN.md, section 17.7).
- Editing the template's GUIDE.md. It is written for the people who make a tool: show the owner the change you propose, and edit only after the owner reviews it.

### Never

- Edit anything under `dependencies/`. Change `std/` and `examples/` in their own repositories, which follow this file too.
- Break or invent code conventions. Follow DESIGN.md section 1.
- Tell people to run a shell script, in any document. Scripts are for CI and agents; people build and test with shuild (`shuild.c`), so anything they need goes there.

## Checks

- A fresh checkout needs its submodules (README.md) and, on Linux, the packages that `.github/scripts/install-linux.sh` installs, before it builds.
- Before each commit, run `.github/scripts/check.sh`: it formats the changed C files and checks them with clang-tidy, and checks the changed Lua files with the Lua language server when it is installed. clang-tidy needs a Debug build first.
- Before a push, run here everything the checks run that can run here, as the verify skill lists: among them the Debug build, `.github/scripts/build.sh D`, and the examples' tests, `.github/scripts/test.sh`, which runs them with shuild's `--test`. Only Windows is left to the checks (DESIGN.md, section 19.3).
- Run each test that a change needs once. Do not repeat a run to prove a flake, or polish a test beyond what the change needs.
- The scripts print only problems. Read the logs they name only when they fail.

## Git

- Commit each finished piece of work. Do not leave changes uncommitted.
- Branches follow DESIGN.md, section 19.2: start yours from `dev`, and it reaches `dev` through a pull request. Never push to `dev` or `main`.
- The pull requests you open are part of the work: follow their checks, fix what fails, and merge them into `dev`, with a merge commit, once their checks pass and no review thread is open (the pull-requests skill).
- Never merge into `main`, here or in OpenECS-std and OpenECS-examples. The owner reviews and merges every pull request into `main`, for major, minor and patch releases alike, and pushes the release tags. The three repositories are released together with the same version (DESIGN.md, section 19.4): open the pull requests from `dev` into `main` when a release is ready, and give the owner the commands to tag them.
- Name the branch after the change: `feature/<feature>`, `fix/<bug>`, `refactor/<area>` or `docs/<area>`; never use a generated name.
- Push each repository once a round: when the work is done and the checks pass here. A failed check is fixed and checked here before the next push, never by pushing to see.
- Put small changes on the branch you work on; do not open a branch for each of them. Keep few branches at a time, each a whole piece of work, so they do not conflict.
- Write a release's description once, when the release is ready, before the pull request from `dev` into `main`; not with each change.
- The examples are the tests. A change that breaks an example changes the example in OpenECS-examples in the same piece of work, so every test passes (DESIGN.md, sections 17.5 and 17.6).
- Commit messages have one line per change, starting with `-`. Details go on lines starting with `--`.
- Shuild (`dependencies/shuild`) and shu (`dependencies/shu`) are the owner's; changes to them, in their style, go through pull requests into their `main`. They have no CI, so merge such a pull request with a merge commit once it is tested locally: shuild's examples, and OpenECS built from scratch with its checks. Then move the submodule in a pull request to OpenECS.

## Working beside other agents

- Several agents may work on these repositories at once, some in the main checkout. Do the work of a branch in a worktree of its own, such as `git worktree add ../OpenECS-<name> -b <branch> origin/dev`; stage files by name, and remove the worktree after the merge.
- Follow, fix and merge only the pull requests you opened. Other agents' branches and pull requests are theirs, even when they look stalled.
- When the agent can start subagents, give each small, independent piece to one, with a brief that stands alone and a worktree of its own. They push branches and open no pull requests. Combine their work into one branch and one pull request a repository, run every check, and look at their screenshots yourself.

## Writing documents

- Markdown only.
- One source of truth: write each thing in one place only. Elsewhere, link to it instead of repeating it.
- Put each thing in its place: product and technical decisions in `docs/DESIGN.md` and `docs/design/`, how to use a tool in `docs/GUIDE.md`, open questions and pending work in `docs/TODO.md`, introduction and building in `README.md`, instructions for agents in this file.
- `docs/DESIGN.md` and `docs/design/` explain the design and nothing else: no history, sources, research evidence, comparisons with alternatives, status or open questions. Everything in them is decided.
- Explain terms only in the glossary of the document that uses them, never inline.
- Do not invent framings, categories or rules, such as "three rules shape the architecture". Do not make vague claims, such as "an ordinary screen".
- Keep section and list numbers in order, and update cross-references when they change.
- No roadmaps, phases or schedules.
- A release's description is `.github/release-notes/vVERSION.md`, written as DESIGN.md, section 19.5 says. Each repository's description explains its own changes, and OpenECS's links to the others'.
- Use short sentences and plain words:
  - Good: "A group with one panel shows no tab row."
  - Bad: "It should be noted that, in cases where a group contains only a single panel, the tab row is not displayed."

## Writing user-facing text

- Keep tooltips, setting descriptions, notices, placeholders, and public `---` doc comments plain, concise, and natural. Write directly for the user who is reading that control.
- Avoid AI-looking filler, archaic phrasing, or colon-riddle definitions (such as "The X: how...", "Empty: ...", "Without, ...", or "is told").
- Omit out-of-context details: do not cite internal function names, unrelated sibling methods, or implementation internals in tooltips or setting descriptions unless the user needs them.
- Match phrasing across sibling controls (for example `left`/`top`, `column`/`row`, `width`/`height`).
- Keep `---` doc summaries to one short sentence and put parameter/return specifics in `---@param` and `---@return`.
