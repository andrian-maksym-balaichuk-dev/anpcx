---
name: git-commit
description: Use when committing or writing a commit message in this repo.
---

# Commit

Commit only when asked.

1. `git status` and `git diff --staged` to see what goes in.
2. Stage by path. No `git add -A` without reading the status first; never stage secrets or build folders.
3. One logical change per commit. Build and tests pass (`verify` skill).

## Message
```
type(scope): Summary in the imperative

- What changed and why, one bullet per point.
- Tests added or updated.
```
- Types: `feat`, `fix`, `refactor`, `test`, `docs`, `build`, `ci`, `chore`. Spell them exactly so.
- Scope is optional: `feat(osm): add transactional importer`.
- Subject under 72 characters, no trailing period. Bullets go in the body, not on the subject line.
- A small change needs no body.

## Never without being asked
`git push`, `--force`, `commit --amend` on pushed work, `rebase` of a shared branch, `reset --hard`, `--no-verify`.
