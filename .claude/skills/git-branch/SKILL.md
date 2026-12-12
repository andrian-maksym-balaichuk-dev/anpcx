---
name: git-branch
description: Use when creating, switching, syncing or deleting a git branch, or opening a pull request.
---

# Branch and switch

## Names
`type/short-kebab-description`, with the commit types: `feat/road-importer`, `fix/empty-span-crash`.

## New branch
```bash
git status                      # know what is uncommitted
git switch main && git pull --ff-only
git switch -c feat/my-change
```

## Switch
- `git switch <branch>`; `git switch -` returns to the previous one.
- With uncommitted work: commit it, or `git stash push -u -m "why"` and `git stash pop` on return.
- Never discard changes to make a switch work (`switch -f`, `restore .`, `clean -fd`) without asking.

## Sync
`git fetch && git rebase origin/main` for a branch only you use. Merge if others use it.

## Pull request
Only when asked. Title like a commit subject; body says what changed, why, and how it was tested.

## Delete
`git branch -d <branch>` after the merge. `-D` only when asked.
