#include "tui/scroll.h"

#include <stdint.h>

// held_top is the row the held view starts at, counted from the first.
static int held_top(const TuiScroll *scroll, size_t first, const int *rows)
{
    if (scroll->entry < first) {
        return 0;
    }
    size_t held = scroll->entry - first;
    int top = 0;
    for (size_t i = 0; i < held; i++) {
        top += rows[i];
    }
    return top + (scroll->rows > 0 ? (int)((int64_t)scroll->row * rows[held] / scroll->rows) : 0);
}

static TuiScroll hold(size_t first, const int *rows, size_t count, int top)
{
    size_t i = 0;
    while (i + 1 < count && top >= rows[i]) {
        top -= rows[i++];
    }
    return (TuiScroll){ .held = true, .entry = first + i, .row = top, .rows = rows[i] };
}

TuiScrollView tui_scroll_resolve(TuiScroll *scroll, size_t first, const int *rows, size_t count, int height)
{
    int total = 0;
    for (size_t i = 0; i < count; i++) {
        total += rows[i];
    }
    int last = total > height ? total - height : 0;
    bool holds = scroll->held && scroll->entry < first + count;
    int top = (holds ? held_top(scroll, first, rows) : last) - scroll->by;
    top = top < 0 ? 0 : top > last ? last : top;
    *scroll = top < last ? hold(first, rows, count, top) : (TuiScroll){ 0 };
    return (TuiScrollView){ .above = top, .shown = total - last, .below = last - top };
}
