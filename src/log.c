#include "tui/log.h"

#include <stdint.h>

#include "internal.h"
#include "mc/term/ansi.h"
#include "mc/text/unicode.h"
#include "mc/text/utf8.h"

enum {
    MARGIN = 1, // columns left free on each side of the lines
    WHEEL_LINES = 3,
    BLINK_MS = 1000,
    GLYPH_CURSOR = 0x2588, // █
};

typedef struct LogState {
    const LogBuffer *log;
    TuiLogPosition *position;
    String search;
    bool filter;
    String placeholder;
    bool cursor;
} LogState;

static void log_paint(Canvas *canvas, const void *state);

static LogState *log_of(Element view)
{
    const Node *node = node_of(view);
    return node != nullptr && node->spec.ops.paint == log_paint ? node->spec.state : nullptr;
}

// holds reports whether line holds search, ignoring case and styles.
static bool holds(Arena *scratch, String line, String search)
{
    ArenaMark mark = arena_mark(scratch);
    bool found = str_contains(unicode_lower(scratch, ansi_strip(scratch, line)), unicode_lower(scratch, search));
    arena_release(mark);
    return found;
}

// shown reports whether the view shows line: every line, or while filtering
// only those that hold the search.
static bool shown(const LogState *view, Arena *scratch, String line)
{
    return !view->filter || view->search.len == 0 || holds(scratch, line, view->search);
}

// ---- scrolling ----

// scroll_by moves the newest line that shows by delta lines, negative toward
// older ones; reaching the newest line follows it again.
static void scroll_by(LogState *view, int64_t delta)
{
    int64_t first = (int64_t)logbuf_first(view->log);
    int64_t newest = (int64_t)logbuf_end(view->log) - 1;
    if (newest < first) {
        return;
    }
    TuiLogPosition *position = view->position;
    int64_t span = newest - first + 1;
    delta = delta < -span ? -span : delta > span ? span : delta;
    int64_t bottom = (position->held ? (int64_t)position->anchor : newest) + delta;
    if (bottom >= newest) {
        position->held = false;
        return;
    }
    *position = (TuiLogPosition){ true, (uint64_t)(bottom < first ? first : bottom) };
}

// page is the lines a page scrolls: what shows, less one to keep in view.
static int64_t page(Element view)
{
    const Node *node = node_of(view);
    int rows = node->frame.height - 2 * node_inset(node) - 1;
    return rows > 1 ? rows : 1;
}

// key_delta stores how far key scrolls and reports whether key is the view's.
static bool key_delta(Element view, const Event *event, int64_t *delta)
{
    if (event->key == KEY_UP || key_is_char(event, 'k')) {
        *delta = -1;
    } else if (event->key == KEY_DOWN || key_is_char(event, 'j')) {
        *delta = 1;
    } else if (event->key == KEY_PAGE_UP) {
        *delta = -page(view);
    } else if (event->key == KEY_PAGE_DOWN) {
        *delta = page(view);
    } else if (event->key == KEY_HOME || key_is_char(event, 'g')) {
        *delta = INT64_MIN / 2;
    } else if (event->key == KEY_END || key_is_char(event, 'G')) {
        *delta = INT64_MAX / 2;
    } else {
        return false;
    }
    return true;
}

static bool log_event(Element self, const Event *event, void *state)
{
    LogState *view = state;
    if (view->log == nullptr) {
        return false;
    }
    int64_t delta;
    if (event->key == KEY_MOUSE && (event->mouse == MOUSE_WHEEL_UP || event->mouse == MOUSE_WHEEL_DOWN)) {
        delta = event->mouse == MOUSE_WHEEL_UP ? -WHEEL_LINES : WHEEL_LINES;
    } else if (event->key == KEY_MOUSE || !key_delta(self, event, &delta)) {
        return false;
    }
    scroll_by(view, delta);
    element_invalidate(self, WORK_PAINT);
    return true;
}

// ---- painting ----

// Search is the search's characters and the columns they take.
typedef struct Search {
    StringList characters;
    int columns;
} Search;

static Search search_for(Arena *scratch, String text)
{
    Search search = { .columns = (int)unicode_width(text) };
    for (size_t at = 0; at < text.len;) {
        size_t next = unicode_grapheme_next(text, at);
        strlist_push(scratch, &search.characters, str_slice(text, at, next));
        at = next;
    }
    return search;
}

// LogPaint is a view painting itself, from the bottom of area up.
typedef struct LogPaint {
    const Canvas *canvas;
    const LogState *view;
    Rect area;     // where the lines go
    int remaining; // rows still free above what is drawn
    TextStyle style;
    Search search;
} LogPaint;

// matches_at reports whether the search shows from (x, y), stepping over the
// second cell of each wide glyph.
static bool matches_at(Screen *screen, int x, int y, const Search *search)
{
    for (size_t i = 0; i < search->characters.count; i++) {
        String character = search->characters.items[i];
        const Cell *cell = screen_cell(screen, x, y);
        char bytes[UTF8_MAX_BYTES];
        if (cell == nullptr || !unicode_equal_ignore_case(screen_cell_text(screen, cell, bytes), character)) {
            return false;
        }
        x += (int)unicode_width(character);
    }
    return true;
}

// mark_matches marks where the search shows in rows y to y + rows: in the
// highlight colour, or underlined where no colour shows.
static void mark_matches(const LogPaint *paint, int y, int rows)
{
    const Search *search = &paint->search;
    Rect area = paint->area;
    if (search->characters.count == 0 || search->columns > area.width) {
        return;
    }
    const Tui *ui = paint->canvas->element.owner;
    bool colours = ui->themed && ui->depth != COLOR_DEPTH_NONE;
    Screen *screen = paint->canvas->screen;
    for (int row = y; row < y + rows; row++) {
        for (int x = area.x; x + search->columns <= area.x + area.width; x++) {
            if (!matches_at(screen, x, row, search)) {
                continue;
            }
            for (int i = 0; i < search->columns; i++) {
                Cell *cell = screen_cell(screen, x + i, row);
                if (colours) {
                    cell->bg = ui->theme.highlight;
                    cell->fg = ui->theme.background;
                    cell->attrs = (uint8_t)(cell->attrs & ~(ATTR_DEFAULT_FG | ATTR_DEFAULT_BG));
                } else {
                    cell->attrs = (uint8_t)(cell->attrs | ATTR_UNDERLINE);
                }
            }
        }
    }
}

// draw_line_up puts line just above what is drawn so far, or as much of its
// bottom as fits, and returns the row it starts on.
static int draw_line_up(LogPaint *paint, String line)
{
    Rect area = paint->area;
    int rows = wrapped_rows(line, area.width);
    int skip = rows > paint->remaining ? rows - paint->remaining : 0;
    int shown_rows = rows - skip;
    int y = area.y + paint->remaining - shown_rows;
    screen_wrapped(paint->canvas->screen, (Rect){ area.x, y, area.width, shown_rows }, skip, line, paint->style);
    mark_matches(paint, y, shown_rows);
    paint->remaining -= shown_rows;
    return y - skip;
}

// draw_from_top fills the area with the lines shown from first on and
// returns the number of the last line it reached.
static uint64_t draw_from_top(LogPaint *paint, uint64_t first, uint64_t end)
{
    const LogBuffer *log = paint->view->log;
    Rect area = paint->area;
    int bottom = area.y + area.height;
    int y = area.y;
    uint64_t last = first;
    for (uint64_t n = first; n < end && y < bottom; n++) {
        String line = logbuf_line(log, n);
        if (!shown(paint->view, paint->canvas->scratch, line)) {
            continue;
        }
        screen_wrapped(paint->canvas->screen, (Rect){ area.x, y, area.width, bottom - y }, 0, line, paint->style);
        int rows = wrapped_rows(line, area.width);
        mark_matches(paint, y, rows);
        y += rows;
        last = n;
    }
    return last;
}

// draw_cursor blinks a cursor after partial, the line starting on row line_y.
static void draw_cursor(const LogPaint *paint, int line_y, String partial)
{
    const Tui *ui = paint->canvas->element.owner;
    canvas_animate(paint->canvas);
    if ((ui->now_ms / (BLINK_MS / 2)) % 2 != 0) {
        return;
    }
    Rect area = paint->area;
    int row;
    int column;
    wrapped_end(partial, area.width, &row, &column);
    Cell *cell = screen_cell(paint->canvas->screen, area.x + column, line_y + row);
    if (cell == nullptr || line_y + row >= area.y + area.height) {
        return;
    }
    if (ui->themed && ui->depth != COLOR_DEPTH_NONE) {
        cell->bg = ui->theme.text;
        cell->fg = ui->theme.background;
        cell->attrs = (uint8_t)(cell->attrs & ~(ATTR_DEFAULT_FG | ATTR_DEFAULT_BG));
    } else {
        cell->glyph = GLYPH_CURSOR;
    }
}

static void draw_placeholder(Canvas *canvas, Rect area, String text)
{
    const Tui *ui = canvas->element.owner;
    Brush brush = tui_brush(ui, ui->theme.muted);
    int x = area.x + (area.width - (int)unicode_width(text)) / 2;
    canvas_text(canvas, x > area.x ? x : area.x, area.y + area.height / 2, text, brush.fg,
                (uint8_t)(brush.attrs | ATTR_ITALIC));
}

// log_paint draws the newest lines that show from the bottom up. Held at
// lines so old that they do not fill the view, it draws from the oldest
// down instead and holds at the last line it reached.
static void log_paint(Canvas *canvas, const void *state)
{
    const LogState *view = state;
    TuiSize size = canvas_size(canvas);
    Rect area = { MARGIN, 0, size.width - 2 * MARGIN, size.height };
    if (view->log == nullptr || area.width < 2 || area.height < 1) {
        return;
    }
    const Tui *ui = canvas->element.owner;
    const LogBuffer *log = view->log;
    TuiLogPosition *position = view->position;
    uint64_t first = logbuf_first(log);
    uint64_t end = logbuf_end(log);
    String partial = logbuf_partial(log);
    if (position->held && (position->anchor < first || position->anchor >= end)) {
        position->held = false;
    }
    ArenaMark mark = arena_mark(canvas->scratch);
    Brush text = tui_brush(ui, ui->theme.text);
    LogPaint paint = { .canvas = canvas, .view = view, .area = area, .remaining = area.height,
                       .style = { text.fg, text.attrs, ui->themed ? ui->theme.ansi : nullptr }, .search = search_for(canvas->scratch, view->search) };
    if (!position->held && partial.len > 0 && shown(view, canvas->scratch, partial)) {
        int y = draw_line_up(&paint, partial);
        if (view->cursor) {
            draw_cursor(&paint, y, partial);
        }
    }
    uint64_t n = position->held ? position->anchor + 1 : end;
    while (paint.remaining > 0 && n > first) {
        n--;
        String line = logbuf_line(log, n);
        if (shown(view, canvas->scratch, line)) {
            draw_line_up(&paint, line);
        }
    }
    if (position->held && paint.remaining > 0) {
        canvas_fill(canvas, area);
        position->anchor = draw_from_top(&paint, first, end);
        position->held = position->anchor + 1 < end;
    }
    if (end == first && partial.len == 0 && view->placeholder.len > 0) {
        draw_placeholder(canvas, area, view->placeholder);
    }
    size_t total = (size_t)(end - first);
    size_t bottom = position->held ? (size_t)(position->anchor - first + 1) : total;
    size_t visible = min_size((size_t)area.height, total);
    draw_thumb(canvas->screen, canvas->element, bottom > visible ? bottom - visible : 0, visible, total);
    canvas_enter(canvas);
    arena_release(mark);
}

// ---- the view ----

Element tui_log_create(Tui *ui, ElementSpec spec)
{
    LogState *state = arena_push(ui->arena, sizeof *state);
    *state = (LogState){ 0 };
    spec.focusable = true;
    spec.ops = (ElementOps){ .paint = log_paint, .event = log_event };
    spec.state = state;
    return element_create(ui, spec);
}

void tui_log_show(Element view, const LogBuffer *log, TuiLogPosition *position)
{
    LogState *state = log_of(view);
    if (state != nullptr) {
        state->log = log;
        state->position = position;
        element_invalidate(view, WORK_PAINT);
    }
}

void tui_log_scroll(Element view, int64_t lines)
{
    LogState *state = log_of(view);
    if (state != nullptr && state->log != nullptr) {
        scroll_by(state, lines);
        element_invalidate(view, WORK_PAINT);
    }
}

void tui_log_search(Element view, String text, bool filter)
{
    LogState *state = log_of(view);
    if (state != nullptr) {
        state->search = text;
        state->filter = filter;
        element_invalidate(view, WORK_PAINT);
    }
}

bool tui_log_find(Element view, Arena *scratch, bool older)
{
    LogState *state = log_of(view);
    if (state == nullptr || state->log == nullptr || state->search.len == 0) {
        return false;
    }
    uint64_t first = logbuf_first(state->log);
    uint64_t end = logbuf_end(state->log);
    if (end == first) {
        return false;
    }
    TuiLogPosition *position = state->position;
    uint64_t n = position->held ? position->anchor : end - 1;
    do {
        if (older ? n == first : n + 1 >= end) {
            return false;
        }
        n = older ? n - 1 : n + 1;
    } while (!holds(scratch, logbuf_line(state->log, n), state->search));
    *position = (TuiLogPosition){ n + 1 < end, n };
    element_invalidate(view, WORK_PAINT);
    return true;
}

void tui_log_set_placeholder(Element view, String text)
{
    LogState *state = log_of(view);
    if (state != nullptr) {
        state->placeholder = text;
        element_invalidate(view, WORK_PAINT);
    }
}

void tui_log_set_cursor(Element view, bool shown)
{
    LogState *state = log_of(view);
    if (state != nullptr && state->cursor != shown) {
        state->cursor = shown;
        element_invalidate(view, WORK_PAINT);
    }
}
