# libtui POC implementation plan

Implements [POC.md](POC.md). Each step ends with `./nob ci` green. A step is
not started until the previous one passes.

## libmc at `4768334`

Checked against `deps/libmc` at `4768334421fb367ecacaabcb342b0e08f07e6335`.

| POC needs | libmc has |
| --- | --- |
| Handles that go stale | `Pool`, `PoolHandle`, `pool_alloc/get/free` in `mc/container/pool.h` |
| Z sort | `sort_stable(scratch, base, count, size, compare, context)` in `mc/container/sort.h` |
| Grid, diff, fade | `Screen`, `Cell`, `Rect`, `screen_cell/paint/glyph/text/fade/render/invalidate/resize` in `mc/term/screen.h` |
| Border kinds | `BorderKind` (`BORDER_NORMAL`, `BORDER_THICK`, …) in `mc/term/layout.h`. Reuse it. Use `BORDER_THICK` for focus |
| Text | `utf8_width`, `utf8_codepoint_width` in `utf8.h`, `unicode_nfc(arena, s)` in `unicode.h` |
| Input | `Event`, `input_decode`, SGR mouse in `mc/term/input.h` |
| Terminal | `terminal_open/close/size/wait/write/wake` in `mc/platform/terminal.h` |
| Colour | `color_depth_detect` honours `NO_COLOR` in `mc/term/style.h` |
| Signals | `signals_block`, `signal_watch_start` in `mc/platform/platform.h` |
| Memory check | `arena_bytes_used` in `mc/core/arena.h` |

Gaps and facts that shape the plan:

- `screen_paint` overwrites one half of a wide glyph. Confirmed in `src/term/screen.c`.
  `screen_glyph` already repairs the other half, so the POC workaround works.
- No escape constants for alternate screen, mouse reporting or cursor visibility.
  `input.h` defines `INPUT_KITTY_KEYS_ON`, so this has a precedent.
- No suspend. Raw mode clears `ISIG`, so Ctrl-C and Ctrl-Z arrive as key events.
  Stopping with `SIGTSTP` and re-entering raw mode on resume is an OS call.
- `Rect` only has `rect_inner` and `rect_contains`. Projection also needs intersect and inset.
- libmc has no `ci` command (`build`, `release`, `test`, `check`, `cross`, `clean`, `hash`).

## Decisions to confirm before step 0

1. **libmc PR**: add `rect_intersect` and `rect_inset`, the terminal mode
   escapes, and `terminal_suspend`. Rule 11 puts them in libmc. Pin libtui to
   the branch until it merges. Optionally fix the `screen_paint` wide-glyph edge
   in the same PR. Keep libtui's regression test either way.
2. **NFC with borrowed labels**: normalise into frame scratch when measuring and
   painting, so the UI arena never grows from label changes.
3. **Snapshot format**: `layers --snapshot WxH [event…]` prints the glyph grid to
   stdout, one line per row. Events are `key:<k>`, `click:<x>,<y>` and
   `resize:<w>x<h>`. Golden files are stored in `tests/snapshots/`.
4. **Forced error** for the tmux check: `layers --fail-after <frames>` returns an
   error from the main loop to exercise the restore path.
5. **No `install`**: libtui ships a static library and the example stays in `out/`.

## Step 0. Scaffold

- `git init`, `.gitignore` with `deps/`, `out/` and `nob`.
- `README.md` with the profile: C23, clang ≥ 18 or gcc ≥ 14, Level 2, targets
  `linux-x86_64`, `linux-aarch64`, `macos-aarch64`. Windows is excluded because libmc lacks it.
- `deps.lock` pins libmc to GitHub's archive of the commit, hashed by `./nob hash`.
- `tools/build.c` modelled on libmc's. It fetches libmc and runs its `nob`
  (debug or release). It compiles `src/*.c` one unit per module into
  `out/<flavor>/libtui.a`, and `tests/main.c` and `examples/layers.c` one unit each.
  Commands are `build`, `test`, `check` (warnings, `modern-c check`, tests under
  ASan and UBSan), `clean` and `ci` (all of them plus `zig cc` cross builds).
  Output follows `rich-terminal-ux`.

**Done when** a fresh clone passes `cc tools/build.c -o nob && ./nob ci`, and a
wrong hash in `deps.lock` is refused.

## Step 1. Tree

Files: `include/tui/tui.h`, `include/tui/element.h`, `src/tui.c`, `src/element.c`, `tests/main.c`.

- `tui_create(arena)` creates a `Pool` of nodes and a root. `Element` is `{owner, slot}`.
- Each node holds parent, first child, last child, next sibling, the spec, callbacks,
  computed geometry and pending-work flags (layout, order, paint).
- `element_create`, `element_add`, `element_detach`, `element_destroy`,
  `element_parent`, `element_first_child`, `element_next_sibling`.
- `element_add` validates everything before unlinking: both handles live
  (`ERR_NOT_FOUND`), the same UI, the child is not the root, no cycle
  (`ERR_INVALID_ARGUMENT`). Adding to the current parent is a no-op.
- Destroy frees the subtree in postorder. Setters mark work, and equal values do nothing.

**Tests**:
- Reparent a live subtree.
- A rejected cycle leaves both parents unchanged.
- Adding the root, or a child from another UI, is rejected.
- A destroyed subtree frees every slot.
- A reused slot rejects the old handle.

## Step 2. Layout

Files: `src/layout.c`, `include/tui/layout.h` (`ElementSpec`, `tui_cells/fit/fill`).

- Measure from the leaves up, arrange from the root down, then project
  (origin, bounds, clip, viewport) as in POC.md.
- Support relative offsets, absolute anchors (start, centre, end), border and
  padding, hidden subtrees, and the vertical scroller clamp.

**Tests**:
- The worked example at 80 × 24: Preview at `(22, 0)`, its content origin
  `(23, 1)`, A at `(25, 2)`, B at `(37, 5)`, overlap `[37, 47) × [5, 9)`.
- Odd fill splits give spare cells to earlier siblings.
- Zero space gives fill a size of 0.
- Absolute children take no space in their parent's size.
- Nested clips.
- Scroll is clamped again after a resize.

## Step 3. Composition

Files: `src/canvas.c`, `src/paint.c`, `include/tui/canvas.h`.

- Build the paint list: visible handles with their bounds and clips. Each
  sibling list is stable-sorted by `z` in frame scratch.
- `tui_frame(ui, scratch, screen)` paints only when work is pending.
- Opaque elements fill and transparent ones do not. Each border edge is
  clipped on its own.
- The canvas clips fill, glyph and text calls.
- Labels are NFC and measured with libmc widths. Wide glyphs at an overlay edge get the repair.
- The backdrop fades to the tint (skipped at 0), or uses `ATTR_DIM` under `NO_COLOR`.

**Tests**, checked with `screen_cell`:
- On equal `z`, the later sibling is on top.
- A meter at `z = 999` inside A stays under B.
- Removing an overlay reveals the card under it.
- A scrolled list invents no border.
- `æøå`, decomposed `å` and `界` render at both overlay edges and are whole
  again after the overlay moves.
- A second identical `screen_render` appends 0 bytes.

## Step 4. Interaction

Files: `src/input.c`, `src/focus.c`, `include/tui/input.h`.

- `tui_dispatch` refreshes stale geometry before each pointer event.
- Hit testing walks the paint list backwards and honours `pass_through`.
- Receivers get local coordinates. A press focuses the nearest focusable ancestor.
- The wheel bubbles to the nearest scroller. Keys bubble from focus up to the scope.
- Structural edits queue until dispatch returns.
- Tab and Shift-Tab follow tree order within the scope.
- Focus is repaired when the focused element is hidden, detached or stale.
- `tui_present` and `tui_dismiss` save and restore focus.

**Tests**:
- A click at `(40, 6)` hits B at `(3, 1)`. After `z`, it hits A at `(15, 4)`.
- Changing `z` leaves focus and Tab order unchanged.
- Under a modal, Tab stays in the dialog and an outside click reaches no card.
  Dismissal restores focus.
- A batch of mutations causes one paint.

## Step 5. Demo

File: `examples/layers.c`, using only the public API and libmc.

- Build the tree from POC.md. The meter is a custom element with its own
  `measure` and `paint`.
- Keys: arrows, `j`/`k`, Tab, Shift-Tab, `z`, `m`, `?`, Enter, Esc, `q`, Ctrl-C, Ctrl-Z.
- Below 60 × 15, show only the required and actual sizes.
- Host loop:
  1. `signals_block`, `terminal_open`, then `signal_watch_start`, whose
     callback calls `terminal_wake`.
  2. Enable the alternate screen, mouse reporting and a hidden cursor.
  3. Loop: `terminal_wait`, `input_decode`, `tui_dispatch`, `tui_frame`,
     `screen_render`, then one `terminal_write`.
  4. Restore every mode on every exit path.
- `--snapshot` runs the same tree without a TTY.

**Done when**:
- Snapshots at 80 × 24, 60 × 15 and 40 × 10 match their golden files, as does
  the scripted acceptance demo.
- Acceptance steps 1–5 pass by hand in tmux.
- After quit, Ctrl-C, suspend and resume, `SIGTERM` and `--fail-after`:
  - the terminal is back in cooked mode (`stty -a`);
  - the main screen and the cursor are back;
  - a click in the pane writes nothing.
- Idle input writes no frames.
- 10 000 presses of `m` leave `arena_bytes_used` of the UI arena unchanged.

## Sign-off

Report the commit SHA, each `./nob` command run and its result, plus anything left unverified.
