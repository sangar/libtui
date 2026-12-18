#include "tui/list.h"

#include <limits.h>
#include <stdint.h>

#include "internal.h"
#include "tui/input.h"

enum { GLYPH_SELECTED = 0x258E }; // ▎

typedef struct ListState {
    TuiListSpec spec;
    size_t selected;
    size_t first; // the first row shown, as of the last move
} ListState;

static void list_paint(Canvas *canvas, const void *state);

static ListState *list_of(Element list)
{
    const Node *node = node_of(list);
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

// first_shown is the first row to show in lines at width: the one shown
// last, moved only as far as the selection and its margin need, and no
// further down than the rows fill.
static size_t first_shown(const ListState *list, int lines, int width)
{
    if (list->spec.count == 0) {
        return 0;
    }
    size_t margin = margin_for(list, lines, width);
    size_t above = list->selected > margin ? list->selected - margin : 0;
    size_t below = min_size(list->selected + margin, list->spec.count - 1);
    size_t first = min_size(list->first, above);
    first = max_size(first, min_size(fits_from(list, below, lines, width), list->selected));
    return min_size(first, fits_from(list, list->spec.count - 1, lines, width));
}

// rows_shown is how many rows from first show whole in lines, at least one.
static size_t rows_shown(const ListState *list, size_t first, int lines, int width)
{
    size_t shown = 0;
    int used = 0;
    while (first + shown < list->spec.count) {
        int more = row_lines(list, first + shown, width);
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
    const Node *node = node_of(list);
    int lines = node->frame.height - 2 * node_inset(node) - (int)header_rows(state);
    return lines > 0 ? lines : 0;
}

static int width_in(Element list)
{
    const Node *node = node_of(list);
    int width = node->frame.width - 2 * node_inset(node);
    return width > 0 ? width : 0;
}

static size_t first_in(Element list, const ListState *state)
{
    return first_shown(state, lines_in(list, state), width_in(list));
}

static void move_to(Element list, ListState *state, size_t row)
{
    if (state->spec.count == 0) {
        return;
    }
    state->selected = min_size(row, state->spec.count - 1);
    state->first = first_in(list, state);
    element_invalidate(list, WORK_PAINT);
}

static void user_moves(Element list, ListState *state, size_t row)
{
    size_t before = state->selected;
    move_to(list, state, row);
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

static bool activate(Element list, ListState *state)
{
    if (state->spec.count == 0 || state->spec.activate == nullptr) {
        return false;
    }
    state->spec.activate(list, state->selected, state->spec.state);
    return true;
}

static bool apply(Element self, ListState *list, TuiListMove move)
{
    if (move == TUI_LIST_NOTHING || move == TUI_LIST_ACTIVATE) {
        return move == TUI_LIST_ACTIVATE && activate(self, list);
    }
    int lines = lines_in(self, list);
    int width = width_in(self);
    user_moves(self, list, target(list, move, rows_shown(list, first_shown(list, lines, width), lines, width)));
    return true;
}

static bool pointer_event(Element self, ListState *list, const Event *event)
{
    if (event->mouse == MOUSE_WHEEL_UP || event->mouse == MOUSE_WHEEL_DOWN) {
        bool up = event->mouse == MOUSE_WHEEL_UP;
        user_moves(self, list, up ? (list->selected > 0 ? list->selected - 1 : 0) : list->selected + 1);
        return true;
    }
    if (event->mouse != MOUSE_PRESS) {
        return false;
    }
    int lines = lines_in(self, list);
    int width = width_in(self);
    int y = event->y - node_inset(node_of(self)) - (int)header_rows(list);
    if (y < 0 || y >= lines) {
        return true;
    }
    size_t row = first_shown(list, lines, width);
    for (int top = 0; row < list->spec.count; row++) {
        int height = row_lines(list, row, width);
        if (y - top < height) {
            break;
        }
        top += height;
    }
    if (row >= list->spec.count) {
        return true;
    }
    if (row == list->selected) {
        activate(self, list);
    } else {
        user_moves(self, list, row);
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
    size_t first = first_shown(list, lines, size.width);
    if (list->spec.paint_header != nullptr) {
        Canvas line = canvas_part(canvas, (Rect){ 0, 0, size.width, 1 });
        canvas_enter(&line);
        list->spec.paint_header(&line, list->spec.state);
    }
    bool focused = element_equal(canvas->element, canvas->element.owner->focus);
    size_t row = first;
    for (int y = 0; y < lines && row < list->spec.count; row++) {
        int height = row_lines(list, row, size.width);
        Canvas part = canvas_part(canvas, (Rect){ 0, header + y, size.width, height });
        canvas_enter(&part);
        if (row == list->selected && !list->spec.plain) {
            paint_selection(&part, focused);
        }
        list->spec.paint_row(&part, row, row == list->selected, list->spec.state);
        y = height < lines - y ? y + height : lines;
    }
    draw_thumb(canvas->screen, canvas->element, first, row - first, list->spec.count);
    canvas_enter(canvas);
}

Element tui_list_create(Tui *ui, ElementSpec spec, TuiListSpec list)
{
    ListState *state = arena_push(ui->arena, sizeof *state);
    *state = (ListState){ .spec = list };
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
    state->spec.count = count;
    state->selected = count > 0 ? min_size(state->selected, count - 1) : 0;
    state->first = first_in(list, state);
    element_invalidate(list, WORK_LAYOUT);
}

size_t tui_list_selected(Element list)
{
    const ListState *state = list_of(list);
    return state != nullptr ? state->selected : 0;
}

size_t tui_list_first(Element list)
{
    const ListState *state = list_of(list);
    return state != nullptr ? first_in(list, state) : 0;
}

void tui_list_select(Element list, size_t row)
{
    ListState *state = list_of(list);
    if (state != nullptr) {
        move_to(list, state, row);
    }
}
