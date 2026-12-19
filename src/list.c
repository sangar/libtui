#include "tui/list.h"

#include <limits.h>
#include <stdint.h>

#include "canvas.h"
#include "input.h"
#include "layout.h"
#include "paint.h"
#include "tui.h"
#include "tui/element.h"
#include "tui/input.h"

enum {
    GLYPH_SELECTED = 0x258E, // ▎
    WHEEL_LINES = 3,
};

// ListView is where the rows show from: the first row, and how many of its
// lines are above the list.
typedef struct ListView {
    size_t first;
    int skip;
} ListView;

typedef struct ListState {
    TuiListSpec spec;
    size_t selected;
    ListView view; // as of the last move
    size_t bottom; // with scroll, the row the last line that shows is in,
    int below;     // and how many of its lines are under the list
} ListState;

static void list_paint(Canvas *canvas, const void *state);

static ListState *list_of(Element list)
{
    const TuiNode *node = node_of(list);
    return node != nullptr && node->spec.ops.paint == list_paint ? node->spec.state : nullptr;
}

static size_t header_rows(const ListState *list)
{
    return list->spec.paint_header != nullptr ? 1 : 0;
}

// row_lines is how many lines row takes at width, one each without spec.height.
static int row_lines(const ListState *list, size_t row, int width)
{
    int lines = list->spec.height != nullptr ? list->spec.height(row, width, list->spec.state) : 1;
    return lines > 0 ? lines : 1;
}

// fits_from is the first row from which the rows up to last take at most
// lines, or last + 1 when last alone takes more.
static size_t fits_from(const ListState *list, size_t last, int lines, int width)
{
    size_t first = last + 1;
    int used = 0;
    while (first > 0) {
        int more = row_lines(list, first - 1, width);
        if (more > lines - used) {
            break;
        }
        used += more;
        first--;
    }
    return first;
}

// margin_for is how many rows, up to spec.margin, fit on each side of the
// selection with it.
static size_t margin_for(const ListState *list, int lines, int width)
{
    for (size_t margin = list->spec.margin; margin > 0; margin--) {
        size_t above = list->selected > margin ? list->selected - margin : 0;
        size_t below = min_size(list->selected + margin, list->spec.count - 1);
        if (fits_from(list, below, lines, width) <= above) {
            return margin;
        }
    }
    return 0;
}

// ending_at is the view whose last line is below lines above row last's own
// last, or that shows every row from the first when they take fewer lines.
static ListView ending_at(const ListState *list, size_t last, int below, int lines, int width)
{
    size_t first = last + 1;
    int room = lines + below;
    while (first > 0 && room > 0) {
        first--;
        int height = row_lines(list, first, width);
        if (height >= room) {
            return (ListView){ first, height - room };
        }
        room -= height;
    }
    return (ListView){ min_size(first, last), 0 };
}

static bool view_before(ListView a, ListView b)
{
    return a.first < b.first || (a.first == b.first && a.skip < b.skip);
}

// scrolled_view is where a scrolling list's rows show from in lines at width:
// as far up as puts its last line at the bottom.
static ListView scrolled_view(const ListState *list, int lines, int width)
{
    int height = row_lines(list, list->bottom, width);
    return ending_at(list, list->bottom, list->below < height ? list->below : height - 1, lines, width);
}

// view_in is where the rows show from in lines at width. A selected row
// taller than the list fills it, from where it was scrolled to. Otherwise the
// last view moves only as far as the selection and its margin need to show
// whole, and no further down than the rows fill.
static ListView view_in(const ListState *list, int lines, int width)
{
    if (list->spec.count == 0) {
        return (ListView){ 0 };
    }
    if (list->spec.scroll) {
        return scrolled_view(list, lines, width);
    }
    int beyond = row_lines(list, list->selected, width) - lines;
    if (beyond > 0) {
        int skip = list->view.first == list->selected ? list->view.skip : 0;
        return (ListView){ list->selected, skip < 0 ? 0 : skip > beyond ? beyond : skip };
    }
    size_t margin = margin_for(list, lines, width);
    size_t above = list->selected > margin ? list->selected - margin : 0;
    size_t below = min_size(list->selected + margin, list->spec.count - 1);
    ListView view = list->view;
    if (view.first >= list->spec.count || view.first > above || (view.first == above && view.skip > 0)) {
        view = (ListView){ min_size(view.first, above), 0 };
    }
    ListView needed = ending_at(list, below, 0, lines, width);
    if (view_before(view, needed)) {
        view = needed;
    }
    ListView end = ending_at(list, list->spec.count - 1, 0, lines, width);
    return view_before(end, view) ? end : view;
}

// top_of is the line view's first row starts on: above the list by the lines
// it skips, or with from_bottom as far down as rows that all fit leave room.
static int top_of(const ListState *list, ListView view, int lines, int width)
{
    if (!list->spec.from_bottom || view.first > 0 || view.skip > 0) {
        return -view.skip;
    }
    int used = 0;
    for (size_t row = 0; row < list->spec.count && used < lines; row++) {
        used += row_lines(list, row, width);
    }
    return used < lines ? lines - used : 0;
}

// bottom_row is the row the last line that shows from view in lines is in.
static size_t bottom_row(const ListState *list, ListView view, int lines, int width)
{
    size_t row = view.first;
    int used = row_lines(list, row, width) - view.skip;
    while (used < lines && row + 1 < list->spec.count) {
        row++;
        used += row_lines(list, row, width);
    }
    return row;
}

// rows_shown is how many rows of view show whole in lines, at least one.
static size_t rows_shown(const ListState *list, ListView view, int lines, int width)
{
    size_t row = view.first;
    int used = 0;
    if (view.skip > 0) {
        used = row_lines(list, row, width) - view.skip;
        row++;
    }
    size_t shown = 0;
    while (row + shown < list->spec.count) {
        int more = row_lines(list, row + shown, width);
        if (more > lines - used) {
            break;
        }
        used += more;
        shown++;
    }
    return shown > 0 ? shown : 1;
}

// lines_in is how many lines the rows have in the list as last laid out, and
// width_in how wide they are.
static int lines_in(Element list, const ListState *state)
{
    const TuiNode *node = node_of(list);
    int lines = node->frame.height - 2 * node_inset(node) - (int)header_rows(state);
    return lines > 0 ? lines : 0;
}

static int width_in(Element list)
{
    const TuiNode *node = node_of(list);
    int width = node->frame.width - 2 * node_inset(node);
    return width > 0 ? width : 0;
}

static void store_view(Element list, ListState *state)
{
    state->view = view_in(state, lines_in(list, state), width_in(list));
    element_invalidate(list, WORK_PAINT);
}

// move_to selects row, or the last past the end. A row taller than the list
// that it moves to shows from its last line when from_below, else its first.
static void move_to(Element list, ListState *state, size_t row, bool from_below)
{
    if (state->spec.count == 0) {
        return;
    }
    row = min_size(row, state->spec.count - 1);
    if (row != state->selected) {
        state->selected = row;
        if (row_lines(state, row, width_in(list)) > lines_in(list, state)) {
            state->view = (ListView){ row, from_below ? INT_MAX : 0 };
        }
    }
    store_view(list, state);
}

static void user_moves(Element list, ListState *state, size_t row, bool from_below)
{
    size_t before = state->selected;
    move_to(list, state, row, from_below);
    if (state->selected != before && state->spec.changed != nullptr) {
        state->spec.changed(list, state->selected, state->spec.state);
    }
}

// key_move is what key does, as it would to list_handle.
static TuiListMove key_move(const Event *event)
{
    if (event->key == KEY_UP || key_is_char(event, 'k') || key_is_ctrl(event, 'p')) {
        return TUI_LIST_UP;
    }
    if (event->key == KEY_DOWN || key_is_char(event, 'j') || key_is_ctrl(event, 'n')) {
        return TUI_LIST_DOWN;
    }
    if (event->key == KEY_HOME || key_is_char(event, 'g')) {
        return TUI_LIST_FIRST;
    }
    if (event->key == KEY_END || key_is_char(event, 'G')) {
        return TUI_LIST_LAST;
    }
    return event->key == KEY_PAGE_UP     ? TUI_LIST_PAGE_UP
           : event->key == KEY_PAGE_DOWN ? TUI_LIST_PAGE_DOWN
           : event->key == KEY_ENTER     ? TUI_LIST_ACTIVATE
                                         : TUI_LIST_NOTHING;
}

// target is the row move takes the selection to when shown rows show whole;
// past the end is the last.
static size_t target(const ListState *list, TuiListMove move, size_t shown)
{
    size_t selected = list->selected;
    size_t page = list->spec.whole_pages ? shown : shown > 1 ? shown - 1 : 1;
    bool wraps = list->spec.wrap && list->spec.count > 0;
    switch (move) {
    case TUI_LIST_UP:
        return selected > 0 ? selected - 1 : wraps ? list->spec.count - 1 : 0;
    case TUI_LIST_DOWN:
        return wraps && selected + 1 == list->spec.count ? 0 : selected + 1;
    case TUI_LIST_PAGE_UP:
        return selected > page ? selected - page : 0;
    case TUI_LIST_PAGE_DOWN:
        return selected + page;
    case TUI_LIST_FIRST:
        return 0;
    case TUI_LIST_LAST:
        return SIZE_MAX;
    case TUI_LIST_NOTHING:
    case TUI_LIST_ACTIVATE:
        break;
    }
    return selected;
}

static int page_lines(const ListState *list, int lines)
{
    return list->spec.whole_pages ? lines : lines > 1 ? lines - 1 : 1;
}

// ---- scrolling ----

static bool at_end(const ListState *list)
{
    return list->below == 0 && list->bottom + 1 >= list->spec.count;
}

static void line_down(ListState *list, int width)
{
    if (list->below > 0) {
        list->below--;
    } else if (list->bottom + 1 < list->spec.count) {
        list->bottom++;
        list->below = row_lines(list, list->bottom, width) - 1;
    }
}

static void line_up(ListState *list, int width)
{
    if (list->below + 1 < row_lines(list, list->bottom, width)) {
        list->below++;
    } else if (list->bottom > 0) {
        list->bottom--;
        list->below = 0;
    }
}

// lines_to_bottom is how many lines there are from the first row's first line
// to a scrolling list's last that shows, counted only to more than lines.
static int lines_to_bottom(const ListState *list, int lines, int width)
{
    int count = row_lines(list, list->bottom, width) - list->below;
    for (size_t row = list->bottom; row > 0 && count <= lines; row--) {
        count += row_lines(list, row - 1, width);
    }
    return count;
}

// scroll_lines moves a scrolling list's last line that shows by delta lines,
// negative up, no further than its first line at the top or its last at the
// bottom.
static void scroll_lines(ListState *list, int delta, int lines, int width)
{
    int above = lines_to_bottom(list, lines, width) - lines;
    for (; above < 0 && !at_end(list); above++) {
        line_down(list, width);
    }
    for (; delta > 0 && !at_end(list); delta--) {
        line_down(list, width);
    }
    for (; delta < 0 && above > 0; delta++, above--) {
        line_up(list, width);
    }
}

// scroll_by does move to a scrolling list.
static bool scroll_by(Element self, ListState *list, TuiListMove move)
{
    if (move == TUI_LIST_NOTHING || move == TUI_LIST_ACTIVATE) {
        return false;
    }
    if (list->spec.count == 0) {
        return true;
    }
    int lines = lines_in(self, list);
    int width = width_in(self);
    if (move == TUI_LIST_FIRST) {
        list->bottom = 0;
        list->below = row_lines(list, 0, width) - 1;
    } else if (move == TUI_LIST_LAST) {
        list->bottom = list->spec.count - 1;
        list->below = 0;
    }
    int page = page_lines(list, lines);
    int delta = move == TUI_LIST_UP          ? -1
                : move == TUI_LIST_DOWN      ? 1
                : move == TUI_LIST_PAGE_UP   ? -page
                : move == TUI_LIST_PAGE_DOWN ? page
                                             : 0;
    scroll_lines(list, delta, lines, width);
    element_invalidate(self, WORK_PAINT);
    return true;
}

static bool activate(Element list, ListState *state)
{
    if (state->spec.count == 0 || state->spec.activate == nullptr) {
        return false;
    }
    state->spec.activate(list, state->selected, state->spec.state);
    return true;
}

// scroll_within scrolls a selected row taller than the list a line or a page
// for move, and reports whether it did; at its edge, move goes on to the next
// row.
static bool scroll_within(ListState *list, TuiListMove move, int lines, int width)
{
    if (list->spec.count == 0 || lines <= 0) {
        return false;
    }
    int beyond = row_lines(list, list->selected, width) - lines;
    if (beyond <= 0) {
        return false;
    }
    int page = page_lines(list, lines);
    int by = move == TUI_LIST_UP          ? -1
             : move == TUI_LIST_DOWN      ? 1
             : move == TUI_LIST_PAGE_UP   ? -page
             : move == TUI_LIST_PAGE_DOWN ? page
                                          : 0;
    int from = view_in(list, lines, width).skip;
    int to = from + by;
    to = to < 0 ? 0 : to > beyond ? beyond : to;
    if (to == from) {
        return false;
    }
    list->view = (ListView){ list->selected, to };
    return true;
}

static bool apply(Element self, ListState *list, TuiListMove move)
{
    if (list->spec.scroll) {
        return scroll_by(self, list, move);
    }
    if (move == TUI_LIST_NOTHING || move == TUI_LIST_ACTIVATE) {
        return move == TUI_LIST_ACTIVATE && activate(self, list);
    }
    int lines = lines_in(self, list);
    int width = width_in(self);
    if (scroll_within(list, move, lines, width)) {
        element_invalidate(self, WORK_PAINT);
        return true;
    }
    size_t shown = rows_shown(list, view_in(list, lines, width), lines, width);
    user_moves(self, list, target(list, move, shown), move == TUI_LIST_UP || move == TUI_LIST_PAGE_UP);
    if (move == TUI_LIST_FIRST || move == TUI_LIST_LAST) {
        // Home and End go to the first or last line, even of the row selected already.
        list->view = (ListView){ list->selected, move == TUI_LIST_LAST ? INT_MAX : 0 };
        store_view(self, list);
    }
    return true;
}

// row_at finds the row on line y of the rows and which of its lines that is,
// and reports whether there is one.
static bool row_at(const ListState *list, int y, int lines, int width, size_t *row, int *line)
{
    if (y < 0 || y >= lines || list->spec.count == 0) {
        return false;
    }
    ListView view = view_in(list, lines, width);
    int top = top_of(list, view, lines, width);
    for (size_t at = view.first; at < list->spec.count && top <= y; at++) {
        int height = row_lines(list, at, width);
        if (y - top < height) {
            *row = at;
            *line = y - top;
            return true;
        }
        top += height;
    }
    return false;
}

static bool pointer_event(Element self, ListState *list, const Event *event)
{
    int lines = lines_in(self, list);
    int width = width_in(self);
    bool wheel = event->mouse == MOUSE_WHEEL_UP || event->mouse == MOUSE_WHEEL_DOWN;
    bool up = event->mouse == MOUSE_WHEEL_UP;
    if (wheel && list->spec.scroll) {
        if (list->spec.count > 0) {
            scroll_lines(list, up ? -WHEEL_LINES : WHEEL_LINES, lines, width);
            element_invalidate(self, WORK_PAINT);
        }
        return true;
    }
    if (wheel) {
        if (scroll_within(list, up ? TUI_LIST_UP : TUI_LIST_DOWN, lines, width)) {
            element_invalidate(self, WORK_PAINT);
            return true;
        }
        user_moves(self, list, up ? (list->selected > 0 ? list->selected - 1 : 0) : list->selected + 1, up);
        return true;
    }
    if (event->mouse != MOUSE_PRESS) {
        return false;
    }
    int inset = node_inset(node_of(self));
    size_t row;
    int line;
    if (!row_at(list, event->y - inset - (int)header_rows(list), lines, width, &row, &line)) {
        return true;
    }
    if (!list->spec.scroll && row == list->selected) {
        activate(self, list);
    } else if (!list->spec.scroll) {
        user_moves(self, list, row, row < list->selected);
    }
    if (list->spec.click != nullptr) {
        list->spec.click(self, row, event->x - inset, line, list->spec.state);
    }
    return true;
}

static bool list_event(Element self, const Event *event, void *state)
{
    ListState *list = state;
    if (event->key == KEY_MOUSE) {
        return pointer_event(self, list, event);
    }
    return apply(self, list, list->spec.keys != nullptr ? list->spec.keys(event, list->spec.state) : key_move(event));
}

static TuiSize list_measure(const void *state)
{
    const ListState *list = state;
    size_t rows = header_rows(list) + list->spec.count;
    return (TuiSize){ 0, rows < INT_MAX ? (int)rows : INT_MAX };
}

// paint_selection lays the selection bar under each line of the row on
// canvas, fading into the background, and the marker in its first column, in
// the focus colour while the list has focus.
static void paint_selection(const Canvas *row, bool focused)
{
    const Tui *ui = row->element.owner;
    Rgb background = row->background.set ? row->background.rgb : ui->theme.background;
    Brush marker = tui_brush(ui, focused ? ui->theme.focus : ui->theme.muted);
    for (int y = 0; y < row->area.height; y++) {
        for (int x = 0; ui->themed && x < row->area.width; x++) {
            Cell *cell = screen_cell(row->screen, x, y);
            if (cell != nullptr) {
                double along = (double)x / (double)row->area.width;
                cell->bg = rgb_mix(ui->theme.selection, background, along * along * 0.85);
            }
        }
        screen_glyph(row->screen, 0, y, GLYPH_SELECTED, marker.fg, marker.attrs);
    }
}

static void list_paint(Canvas *canvas, const void *state)
{
    const ListState *list = state;
    TuiSize size = canvas_size(canvas);
    int header = (int)header_rows(list);
    int lines = size.height > header ? size.height - header : 0;
    ListView view = view_in(list, lines, size.width);
    if (list->spec.paint_header != nullptr) {
        Canvas line = canvas_part(canvas, (Rect){ 0, 0, size.width, 1 });
        canvas_enter(&line);
        list->spec.paint_header(&line, list->spec.state);
    }
    bool focused = element_equal(canvas->element, canvas->element.owner->focus);
    Canvas rows = canvas_part(canvas, (Rect){ 0, header, size.width, lines });
    size_t row = view.first;
    for (int y = top_of(list, view, lines, size.width); y < lines && row < list->spec.count; row++) {
        int height = row_lines(list, row, size.width);
        Canvas part = canvas_part(&rows, (Rect){ 0, y, size.width, height });
        canvas_enter(&part);
        bool selected = row == list->selected && !list->spec.scroll;
        if (selected && !list->spec.plain) {
            paint_selection(&part, focused);
        }
        list->spec.paint_row(&part, row, selected, list->spec.state);
        y = height < lines - y ? y + height : lines;
    }
    draw_thumb(canvas->screen, canvas->element, view.first, row - view.first, list->spec.count);
    canvas_enter(canvas);
}

Element tui_list_create(Tui *ui, ElementSpec spec, TuiListSpec list)
{
    ListState *state = arena_push(ui->arena, sizeof *state);
    *state = (ListState){ .spec = list, .bottom = list.count > 0 ? list.count - 1 : 0 };
    spec.focusable = true;
    spec.ops = (ElementOps){ .measure = list_measure, .paint = list_paint, .event = list_event };
    spec.state = state;
    return element_create(ui, spec);
}

bool tui_list_move(Element list, TuiListMove move)
{
    ListState *state = list_of(list);
    return state != nullptr && apply(list, state, move);
}

void tui_list_set_count(Element list, size_t count)
{
    ListState *state = list_of(list);
    if (state == nullptr || state->spec.count == count) {
        return;
    }
    bool followed = at_end(state);
    state->spec.count = count;
    state->bottom = count == 0 ? 0 : followed ? count - 1 : min_size(state->bottom, count - 1);
    state->below = followed ? 0 : state->below;
    state->selected = count > 0 ? min_size(state->selected, count - 1) : 0;
    store_view(list, state);
    element_invalidate(list, WORK_LAYOUT);
}

size_t tui_list_selected(Element list)
{
    const ListState *state = list_of(list);
    if (state != nullptr && state->spec.scroll && state->spec.count > 0) {
        int lines = lines_in(list, state);
        int width = width_in(list);
        return bottom_row(state, scrolled_view(state, lines, width), lines, width);
    }
    return state != nullptr ? state->selected : 0;
}

size_t tui_list_first(Element list)
{
    const ListState *state = list_of(list);
    return state != nullptr ? view_in(state, lines_in(list, state), width_in(list)).first : 0;
}

void tui_list_select(Element list, size_t row)
{
    ListState *state = list_of(list);
    if (state != nullptr && state->spec.scroll) {
        state->bottom = state->spec.count > 0 ? min_size(row, state->spec.count - 1) : 0;
        state->below = 0;
        element_invalidate(list, WORK_PAINT);
    } else if (state != nullptr) {
        move_to(list, state, row, row < state->selected);
    }
}
