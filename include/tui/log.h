#pragma once

#include "mc/term/logbuf.h"
#include "tui/layout.h"
#include "tui/tui.h"

// TuiLogPosition is where a log view stands in one LogBuffer: following its
// newest output, as the zero TuiLogPosition does, or held with anchor the
// newest line that shows. Keep one per buffer to come back to it.
typedef struct TuiLogPosition {
    bool held;
    uint64_t anchor;
} TuiLogPosition;

// tui_log_create makes a focusable view of a LogBuffer laid out as spec says.
// It wraps the lines a column in from each side, in their own colours over
// the theme's text, with ansi the 16 basic colours, borrowed, or nullptr for
// xterm's. It shows the newest lines from the bottom up while following, and
// on a border a thumb for where they are. Focused, it scrolls a line for the
// arrows, j and k, a page for page up and down, and to the oldest and newest
// output for home and end, g and G; the wheel scrolls three lines.
Element tui_log_create(Tui *ui, ElementSpec spec, const Rgb *ansi);
// tui_log_show shows log from position, both borrowed. The view moves
// position as it scrolls, and keeps it on a line the buffer holds.
void tui_log_show(Element view, const LogBuffer *log, TuiLogPosition *position);
// tui_log_scroll moves the newest line that shows by lines, negative toward
// older output; reaching the newest line follows it again.
void tui_log_scroll(Element view, int64_t lines);
// tui_log_search marks text, borrowed, where it shows, ignoring case, and
// with filter shows only the lines that hold it. Empty text marks nothing.
void tui_log_search(Element view, String text, bool filter);
// tui_log_find moves the view to the next line that holds the search, older
// or newer, and reports whether there was one.
bool tui_log_find(Element view, Arena *scratch, bool older);
// tui_log_set_placeholder shows text, borrowed, in the middle of an empty log.
void tui_log_set_placeholder(Element view, String text);
// tui_log_set_cursor shows a blinking cursor at the end of the line still
// being written while following, as for a prompt the user types into.
void tui_log_set_cursor(Element view, bool shown);
