# Working on Bloodstream

For humans and agents (Claude Code, Codex, and Antigravity all read this file). Keep this file under 8 KiB with zero `file:line` refs or broken paths; query live symbols and docs with `blood map` and `blood show` instead of copying inventories into markdown.

## Blood reference

Read the local Blood checkout (`~/repos/github/blood` by default) before writing or reviewing Blood code:

- Syntax, ownership, idioms, CLI, and `std` signatures: `skills/blood/SKILL.md`
- Style, naming, package layout, and visibility: `docs/style.md`
- Architecture invariants and review bar: `docs/invariants.md`
- Native GPU UI (`pkg/ui` and Linux `wgpu-native`/Wayland host): `pkg/ui/AGENTS.md` and `pkg/ui/linux/AGENTS.md`

## Maintainer lab notes

Maintainers keep planning, architecture, and workflow notes in `bloodstream-lab` (and personal machine/hardware notes in a separate private Forgejo repo).

- If a sibling `../bloodstream-lab/README.md` exists (such as inside a multi-repo T3 Code workspace) or `~/.config/bloodstream/lab-path` points to it, run `git -C <path> pull --ff-only` and read `<path>/README.md` before starting work. If `~/.config/bloodstream/private-lab-path` (or a tracked `bloodstream-lab-private` folder) is also present, pull and read its `README.md` too.
- Never copy lab contents, internal workflows, personal hardware details, LAN IPs, hostnames, or signing credentials into this public repo.

## Workflow and gates

Use a separate `--db` per worktree so concurrent branches never contend on a Blood store.

- **Fresh checkout:** run `blood pkg fetch` once to download the packages pinned in `package.lock`.
- **Inner loop:** edit and run targeted `blood test` (runs only reaching tests; fast).
- **Finish gate (once before opening a PR):**

```sh
blood check
blood lint
blood test
blood build
```

## Architecture and Blood invariants

- **Write everything in Blood:** engine, UI, packages, tests, and repo tooling live in Blood (`package.blood` / `workspace.blood`), not ad-hoc `.sh` or `.py` scripts. Keep CI YAML thin.
- **Use Blood's batteries first:** check `std` and `pkg/` (`ui`, `gpu`, `shader`, `audio`, `image`, `color`, `ffv1`, `flac`, `objc`, `abi`, `http`, `jsonrpc`, `config`, `log`, `metrics`, `verify`, `lua`, `watch`) before hand-rolling helpers or codecs.
- **Zero `unsafe` in pure Blood packages:** keep core packages `caps: []` with no `std.Unsafe`. Isolate C/OS/media FFI (`allow_ffi: true`, `std.Unsafe`) strictly into dedicated leaf host/driver packages at clean capability boundaries (e.g., FFmpeg, macOS AVFoundation/VideoToolbox/CoreAudio, Linux V4L2/DMA-BUF/PipeWire). Never oversell FFI boundaries as sandboxed.
- **Effects at the edges:** keep transforms, scene graph math, mux/sync logic, and state machines pure. Put I/O, clocks, capture devices, encoders, and windows behind typed `needs { ... }` services wired via `provide { ... }` at entry or in tests. Name services by their exact noun (never `*Service`, `*Backend`, or `*Provider`) and layers as `.Live`, `.Memory`, `.Sim`, `.Stub`, `.Null`, or `.Test`.
- **Headless engine first, Pi 5 as a first-class target:** core media/compositor packages must build and run without a desktop window so Bloodstream runs cleanly on headless Linux and Raspberry Pi 5 (`linux-arm64`, zero-copy DMA-BUF/V4L2 where available).
- **Verify deeply, measure before optimizing:**
  - Stage UI tests headlessly via `ui.FakeShell` and `ui.Tape` before live window tests.
  - Use property-based tests (`std.Tape`) and model checking (`pkg/verify`) for state machines, schedulers, and ring buffers.
  - Enforce `@budget(max_heap_allocs: 0)` in private test helpers for real-time audio callbacks and warm compositor/UI frames.
  - Profile with `blood profile` and `blood bench --compare` before optimizing; add no speculative fast paths.
- **Pre-alpha, zero back-compat:** delete superseded APIs, flags, and codecs cleanly along with callers, tests, and docs in one commit—no `@deprecated` shims or dead compat layers.
- **One canonical owner & three-round review stop:** extend the owning module instead of mirroring logic locally. If a PR keeps accumulating fixes past review round 3, stop patching and simplify or replace the approach.

## Style and naming

Follow Blood's `docs/style.md` (enforced with `blood-lint.json` `{"lexicon": true}`):

- Write `pub` on exported items and exported `pub struct` fields, and `priv` on hidden items and fields; never leave new helpers bare.
- No trailing `;`, no `let mut`, no `as` casts, no `/* */` comments.
- Declare `needs { ... }` and `fails { ... }` after `-> ReturnType`; avoid runtime-trapping `pub` constructors.
- Make illegal states unrepresentable: flat arenas with typed `Ordinal` IDs (no `Vec<Self>`), `@derive(Copy)` enums (`<= 64` B) over `bool` mode flags, `Option<T>` over sentinels.
- Use `Owner.Companion` naming, drop namespace stutter, and write `///` comments only for contracts the signature omits.

## Commits, PRs, and clean-room rules

- Commit subjects: `area: what changed`, lowercase. No AI `Co-authored-by` or attribution trailers.
- Keep PRs small and focused; one PR per change.
- Clean-room implementation: never copy code from `obs-studio` (GPLv2) or other GPL sources, and never use OBS trademarks or logos.
