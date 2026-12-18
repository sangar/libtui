#pragma once

#include "mc/term/input.h"
#include "tui/canvas.h"
#include "tui/layout.h"
#include "tui/tui.h"

// TuiListMove is what a key does to a list: move the selection, or activate
// the selected row. TUI_LIST_NOTHING is a key that is not the list's.
typedef enum TuiListMove {
    TUI_LIST_NOTHING,
    TUI_LIST_UP,
    TUI_LIST_DOWN,
    TUI_LIST_PAGE_UP,
    TUI_LIST_PAGE_DOWN,
    TUI_LIST_FIRST,
    TUI_LIST_LAST,
    TUI_LIST_ACTIVATE,
} TuiListMove;

// TuiListSpec describes a list's rows. paint_row paints row on a canvas as
// many lines high as height says, or one without height, whose first column
// holds the selection marker; the selected row shows over the selection bar.
// With plain the list draws neither, and paint_row shows the selection
// itself. height, when set, is how many lines row takes at width, the
// rows' width, 0 until the list is laid out; the list's measured size counts
// a line a row. A selected row taller than the list fills it: up and down
// scroll it a line, page up and down a page, and past its edge go on to the
// next row. It shows from its first line when entered from above, and from
// its last when entered from below or by End. paint_header, when set, paints a row
// that stays at the top. changed hears when the user moves the selection, and
// activate when they press Enter or click the selected row. state is
// borrowed and passed to each. click, when set, hears each click on a row,
// at x and y from the row's top-left, after the list has done what a click
// does.
//
// margin is how many rows stay in view above and below the selection while
// there are more; a list too short for it keeps fewer. With whole_pages, page
// up and down move by every row that shows whole, not one fewer. With wrap, up from
// the first row goes to the last, and down from the last to the first. keys,
// when set, says what each key does in place of the list's own keys, for keys
// the user picks or a list whose letters go to a filter. With from_bottom,
// rows that do not fill the list sit at its bottom, as in a chat.
//
// With scroll, the list scrolls as a log does instead of selecting: the keys
// scroll its lines one at a time, a page for page up and down, and to the
// first and last line for home and end, and the wheel three lines. No row is
// marked, Enter does nothing, and a click only goes to click. The row its last line that shows
// is in counts as the selected one, and selecting a row puts its last line at
// the bottom. While the last row's last line shows, rows added follow it.
typedef struct TuiListSpec {
    size_t count;
    void (*paint_row)(Canvas *canvas, size_t row, bool selected, const void *state);
    int (*height)(size_t row, int width, const void *state);
    void (*paint_header)(Canvas *canvas, const void *state);
    void (*changed)(Element list, size_t row, void *state);
    void (*activate)(Element list, size_t row, void *state);
    void (*click)(Element list, size_t row, int x, int y, void *state);
    TuiListMove (*keys)(const Event *event, const void *state);
    void *state;
    size_t margin;
    bool plain;
    bool whole_pages;
    bool wrap;
    bool from_bottom;
    bool scroll;
} TuiListSpec;

// tui_list_create makes a focusable list laid out and framed as spec says,
// whose ops and state are the list's own. It shows the rows that fit, keeps
// the selection among them and, on a border, a thumb for where they are. It
// takes libmc list_handle's keys: the arrows, j and k, ctrl-n and ctrl-p,
// home and end, g and G, and page up and down move the selection; Enter
// activates. A click selects a row and the wheel moves the selection.
Element tui_list_create(Tui *ui, ElementSpec spec, TuiListSpec list);
// tui_list_move does to list what a key for move would and returns whether
// it took it, for a list that shows while something else has the focus, such
// as completions under a text field.
bool tui_list_move(Element list, TuiListMove move);
// tui_list_set_count changes the number of rows, keeping the selection on one.
void tui_list_set_count(Element list, size_t count);
size_t tui_list_selected(Element list);
// tui_list_first is the first row that shows.
size_t tui_list_first(Element list);
// tui_list_select selects row, or the last row past the end, and shows it.
void tui_list_select(Element list, size_t row);
