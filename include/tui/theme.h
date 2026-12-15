#pragma once

#include "mc/core/arena.h"
#include "mc/core/error.h"
#include "mc/term/color.h"

enum { TUI_ACCENTS = 8, TUI_ANSI = 16 };

// TuiTheme is the colours libtui draws elements in: the screen and opaque
// elements on background, or on surface inside the presented modal, labels
// and titles in text, info in muted, and borders in border, lit toward focus
// and brighter on the focused element. faint, highlight and selection are for
// the application and the widgets: empty meters, keys in hints and the
// selected row. success, warning and error say how something went, as a
// status, a toast or a log level does. accents are given in turn to things
// told apart by name, and ansi is what a program's 16 terminal colours become
// in the log view.
typedef struct TuiTheme {
    Rgb background;
    Rgb surface;
    Rgb border;
    Rgb focus;
    Rgb text;
    Rgb muted;
    Rgb faint;
    Rgb highlight;
    Rgb selection;
    Rgb success;
    Rgb warning;
    Rgb error;
    Rgb accents[TUI_ACCENTS];
    Rgb ansi[TUI_ANSI];
} TuiTheme;

// The themes libtui ships, each by its name: tokyo-night, dracula, nord,
// gruvbox and catppuccin, in that order.
size_t tui_theme_count(void);
// tui_theme_at is the theme at index, counted round past the last.
const TuiTheme *tui_theme_at(size_t index);
const char *tui_theme_name(size_t index);
bool tui_theme_find(String name, size_t *index);

// tui_theme_levels runs from success through warning to error, for readings
// from low to high such as a load.
Gradient tui_theme_levels(const TuiTheme *theme);

// tui_theme_parse reads the YAML of a theme file: each colour of TuiTheme by
// its name, as "#rrggbb", with a list of eight for accents and sixteen for
// ansi. Every one is needed. Keys it does not know are left for the
// application, which can read its own colours from the same text.
[[nodiscard]] Error tui_theme_parse(Arena *arena, String text, TuiTheme *theme, Err *err);
// tui_theme_load reads the theme file at path.
[[nodiscard]] Error tui_theme_load(Arena *arena, String path, TuiTheme *theme, Err *err);

// TuiThemeFile follows a theme file that something else rewrites, as a
// desktop does when its theme changes. mtime_ns is when it was last read; the
// zero value has read nothing yet.
typedef struct TuiThemeFile {
    String path;
    int64_t mtime_ns;
} TuiThemeFile;

// tui_theme_file_reload reads the file again when it has changed since the
// last call, into theme, and reports whether it did; text, when not nullptr,
// gets what it read, in arena. A missing file is not read until it appears
// again. A file it cannot read or parse is an error once, at that change, and
// leaves theme as it was.
[[nodiscard]] Error tui_theme_file_reload(Arena *arena, TuiThemeFile *file, TuiTheme *theme, bool *reloaded,
                                          String *text, Err *err);
