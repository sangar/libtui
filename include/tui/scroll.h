#pragma once

#include <stddef.h>

// Scrolling through entries of different heights, such as a chat's messages,
// that come in at the end, change height as they grow or wrap to another
// width, and go from the start when there are too many.

// TuiScroll is where a view of them stands: following the last rows, as the
// zero TuiScroll does, or held at an entry, so that what shows stays as the
// rest changes. Add to by the rows to scroll at the next tui_scroll_resolve,
// positive toward the first row.
typedef struct TuiScroll {
    bool held;
    size_t entry; // The entry at the view's top row,
    int row;      // which of its rows that is,
    int rows;     // and the rows it had then.
    int by;
} TuiScroll;

// TuiScrollView is how many rows are above the view, in it and below it.
typedef struct TuiScrollView {
    int above;
    int shown;
    int below;
} TuiScrollView;

// tui_scroll_resolve is the view, height rows high, of count entries with
// the heights in rows. The first has the id first and each after it the next,
// and an entry keeps its id for as long as it is there. A held entry that
// changed height keeps the view at the same part of it. Once it has gone from
// the start the view is at the first row, and when the entries end before it,
// as after a clear, the view follows. Scrolling stops at the first row, and at
// the last follows again.
TuiScrollView tui_scroll_resolve(TuiScroll *scroll, size_t first, const int *rows, size_t count, int height);
