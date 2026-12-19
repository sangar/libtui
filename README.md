# libtui

A proof of concept of a retained-mode terminal UI library on top of
[libmc](https://github.com/sangar/libmc). An application builds a tree of
elements once, keeps handles to the ones it changes, and feeds decoded input
to the tree. libtui measures and arranges the tree, composites it into a
`Screen`, and routes input by the same geometry and stacking order.

libtui also owns the drawing that full-screen programs share, with or without
elements: `tui/screen.h`, a grid of cells that writes only what changed, and
`tui/draw.h`, panels, meters, braille graphs and sparklines. On the tree it
builds widgets, each an element: a list, hints, a dialog, a toast, a text field
and a log view. `tui/theme.h` ships five themes (tokyo-night, dracula, nord,
gruvbox, catppuccin), reads theme files and follows one as something else
rewrites it. `tui/session.h` runs the tree on the terminal: it sets the modes,
runs the loop at the tree's colour depth, draws animation at a rate of its own,
suspends on Ctrl-Z and restores the terminal however the run ends. It also
reports the terminal's background colour, lends the terminal to another program
and wakes when asked. `tui/keys.h` reads, matches and names the keys an
application lets its users choose, and `tui/text.h` is an editing buffer, with
readline's keys and wrapping, for an application that draws its own input.
`tui/image.h` shows pictures where nothing covers them, in kitty's and iTerm2's
protocols. `tui/scroll.h` keeps the place in a list of entries that grow,
rewrap and expire. `tui/headless.h` is for tests: it draws frames without a
terminal and writes a screen as text to compare. libmc keeps what moves bytes
to and from a terminal: raw mode, input, colours and escapes.

## Profile

| | |
|---|---|
| Language | C23 |
| Compilers | clang 18 or later (primary), gcc 14 or later |
| Targets | `linux-x86_64`, `linux-aarch64`, `macos-aarch64` |
| Cross builds | [zig](https://ziglang.org) 0.15.2, pinned in `mise.toml` |
| Profile | Modern C Level 2 |

Windows is excluded because libmc has no Windows platform layer.

No compiler extensions are used. libmc is pinned in `deps.lock` and fetched
by the build; nothing else needs installing.

## Building

```sh
cc tools/build.c -o nob
./nob build      # out/debug/libtui.a, out/debug/tests and out/debug/layers, with ASan and UBSan
./nob test       # unit tests, then the snapshots in tests/snapshots/
./nob check      # the modern-c checker, then the tests
./nob cross      # libtui.a and the example for every target with zig cc
./nob ci         # check, then cross
./nob bless      # rewrite tests/snapshots/ from the current example
./nob clean      # remove out/
./nob hash DIR   # print the deps.lock hash of a directory
```

`./nob check` needs Ruby and the checker at `~/.agents/tools/modern-c/modern-c`.
`./nob cross` and `./nob ci` need zig 0.15.2 on `PATH`, for example through `mise`.
GitHub Actions runs `./nob test` on Linux and macOS, and `./nob cross`.

## Demo

```sh
out/debug/layers                     # in a terminal of at least 60 x 15
out/debug/layers --theme FILE        # in the theme file FILE, read again when it changes
out/debug/layers --snapshot 80x24    # print the screen without a terminal
```

Keys: arrows or `j`/`k` move the selection, `/` goes to a sample by number,
Tab and Shift-Tab move focus, `z` raises card A, `m` moves the meter, `t`
shows the next theme, `?` opens help, Enter or Esc closes it, `q` or Ctrl-C quits and Ctrl-Z suspends.
With the log focused, the arrows, page up and down, `g` and `G` scroll it.

In [layers.c](examples/layers.c), the list, preview and log use flow layout.
The two overlapping cards use `element_set_frame` to place them in the
preview's content coordinates. Each rectangle includes the card's border
and padding. Applying the same rectangle again skips layout and repaint.

`--snapshot WxH` takes events after the size: `key:<k>` with `k` one
character or `up`, `down`, `tab`, `backtab`, `enter` or `esc`;
`click:<x>,<y>` from zero; and `resize:<w>x<h>`.

A theme file is YAML with every colour of `TuiTheme`, as `"#rrggbb"`, and a
list of 8 for `accents` and 16 for `ansi`. Other keys are left to the
application.
