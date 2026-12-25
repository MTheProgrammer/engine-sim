---
name: release
description: Cut the next version of this fork - work out the version, write notes for the games that embed it, tag it and publish the GitHub Release. Use when asked to release, tag or version the simulator, to ask what the next release would contain, or for "/release minor". Not for merging a PR.
argument-hint: "[major|minor|patch|vX.Y.Z]"
---

Cut the next release of `MTheProgrammer/engine-sim`. $ARGUMENTS may force the step or the exact version; by default work
it out from the changes. A pushed tag and a published release are public, and games pin to them: **show the plan and get
a clear yes before step 4.**

Always pass `-R MTheProgrammer/engine-sim` to `gh`: this is a fork, and without it `gh` can pick the upstream repo.

## 1. Preconditions

```bash
git fetch --tags --prune origin
git status -sb                                                       # clean, on master, level with origin/master
gh run list -R MTheProgrammer/engine-sim --branch master --commit "$(git rev-parse HEAD)" --json databaseId,name
gh run view <id> -R MTheProgrammer/engine-sim --json jobs --jq '.jobs[] | [.conclusion, .name] | @tsv'   # for each run
gh pr list -R MTheProgrammer/engine-sim                              # anything that should go in first?
```

Stop and say so if the tree is dirty, HEAD is not `origin/master`, or a Linux or Windows job did not succeed. Go by the
jobs, not by the run: GitHub often has no macOS runner, which cancels those jobs and marks the whole run `failure`.
macOS itself is covered by such a job that did succeed, or by `scripts/check.sh` on a Mac: say which.

## 2. Range and version

```bash
LAST=$(git tag --merged HEAD --sort=-v:refname | grep -E '^v[0-9]+\.[0-9]+\.[0-9]+$' | head -1)
FROM=${LAST:-85f7c3b}                                                # no release yet: where the fork left upstream
git log --first-parent --oneline "$FROM"..HEAD
git diff --stat "$FROM"..HEAD -- include es scripting cmake/Sources.cmake
```

Nothing in the range: stop. The commits do not follow Conventional Commits, so read the diff, not the subjects:

- **Breaking**: a host has to change something. A public function in `include/` or a script node or parameter changed or
  removed, a new source file for hosts with their own source list, a new required dependency.
- **Feature**: new API, script parameter, tool, engine or key; also a change of how existing engines sound or how much
  torque they make, since hosts balance volume and data against that.
- **Fix**: the rest.

Below 1.0, breaking and feature both raise the minor number and a fix raises the patch number. From 1.0 on, breaking
raises the major number. Going to 1.0.0 is the user's decision only. With no release yet, propose `v0.2.0`: the version
inherited from upstream is `0.1.12a`. If the user asked for a smaller step than the changes call for, say so and ask.

## 3. Notes

For people who embed the simulator. Leave out empty sections, and claim nothing that the diff does not show:

```markdown
<one sentence: what this release is about>

## Breaking changes
- <what changed>: <what to do about it>

## Changes to sound and torque
- <engines affected, and by how much if it was measured>

## New
## Fixed

## Updating a game
- Pin commit `<full hash>`.
- <new sources (use cmake/Sources.cmake), new dependencies, scripts to generate again>

Known limits: <what is not tested or is off by default, and why>
```

Compile an embedding host against the new headers if one is on this machine, without changing it; otherwise write that
this was not tried.

**Show the version, the reason for it, the title and the notes, and ask.** Say that yes means: a version PR, then a
public tag and a GitHub Release.

## 4. Version, tag, publish

The application shows its version in the window title, so it has to match the tag.

1. If `s_buildVersion` in `src/engine_sim_application.cpp` differs from the version without its `v`, change it on a
   branch, run `scripts/check.sh`, and open a PR. The user merges it. Then start again at step 1 and use the new commit's
   hash in the notes.
2. Tag the merged commit and publish, with the notes in a temporary file. `--cleanup=whitespace` keeps the headings,
   which git otherwise drops as comments:

```bash
git tag -a vX.Y.Z --cleanup=whitespace -F <notes>
git push origin vX.Y.Z
gh release create vX.Y.Z -R MTheProgrammer/engine-sim --verify-tag --title "vX.Y.Z: <headline>" --notes-file <notes>
```

- Never move or reuse a pushed tag: games may have pinned it. A mistake gets a new patch version.
- This is a source release. GitHub's source archives lack the submodules, so the notes point to
  `git clone --recurse-submodules`. Do not attach a binary unless asked: it has to carry SDL2 and the licence texts, and
  pass `scripts/check_licenses.py --build <dir> --binary <app>`.

## 5. Report

The release's URL, the version, the commit to pin, and what a host has to change.
