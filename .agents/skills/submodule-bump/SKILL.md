---
name: submodule-bump
description: Move OpenECS's std/ and examples/ submodules to a newer commit of their repository. Use after a pull request into OpenECS-std's or OpenECS-examples' dev is merged, when OpenECS needs a change made there, or for a release.
---

# Move the submodules

A submodule names one commit of its repository's `dev`, or of `main` for a release, or the head of a branch of the same name until that branch is merged; OpenECS moves it forward in a pull request (DESIGN.md, section 17.7). Never change any other submodule without asking the owner.

1. On an OpenECS branch from `dev`, move each submodule that changed:

   ```sh
   git -C std fetch origin dev && git -C std checkout --detach origin/dev && git -C std submodule update --init --recursive
   git -C examples fetch origin dev && git -C examples checkout --detach origin/dev && git -C examples submodule update --init --recursive
   ```

   Do not run `git submodule update` on `std` or `examples` from OpenECS afterwards: it checks out the commits that OpenECS records, which undoes the move until it is committed.

   For a change that spans the repositories, check out the head of the branch of the same name instead (the pull-requests skill). Merged with a merge commit, that head stays in `dev`, so the submodule needs no second move.

2. Verify with the verify skill: the new commits must build and pass the tests with OpenECS.
3. Commit with one line per moved submodule that says what it brings, such as `- std/ moves to OpenECS-std's dev: the panels plugin`.
4. Push and open the pull request into OpenECS's `dev`.
