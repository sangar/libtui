#include "tui/screen.h"

#include <string.h>

#include "screen.h"

#include "mc/container/strmap.h"
#include "mc/term/ansi.h"
#include "mc/term/image.h"
#include "mc/text/unicode.h"

enum {
    ESC = 0x1b,
    SGR_PARAMS = 32,
    TAB_STOP = 8,
    LINK_CAPACITY = 1024,
    LINK_MAX_BYTES = 2048,
    CLUSTER_CAPACITY = 4096,
    CLUSTER_MAX_BYTES = 64, // more than any emoji in Unicode's list takes
};

// Interned holds the texts that cells refer to by id, 1 to count.
typedef struct Interned {
    Arena *arena;
    String *texts;
    StrMap *places; // each text's place in texts
    uint16_t count;
    uint16_t capacity;
} Interned;

struct Screen {
    Arena *arena;   // the Screen itself
    Arena *buffers; // the cells, for the current size
    ColorDepth depth;
    int width;
    int height;
    Cell *cells;
    Cell *shown; // what the terminal shows, as of the last render
    bool repaint;
    Interned links;
    Interned clusters;
    // The view of an element's paint callback, in grid coordinates: screen_*
    // calls count from origin, reach only clip and measure the view's size.
    int origin_x;
    int origin_y;
    Rect clip;
    int view_width;
    int view_height;
    ImageSlots images;
};

static const Cell BLANK = { .glyph = ' ' };

static int max_int(int a, int b)
{
    return a > b ? a : b;
}

static int min_int(int a, int b)
{
    return a < b ? a : b;
}

static Interned interned_create(uint16_t capacity)
{
    Arena *arena = arena_create(0);
    return (Interned){ .arena = arena, .texts = arena_push(arena, capacity * sizeof(String)),
                       .places = strmap_create(arena, 0), .capacity = capacity };
}

// intern is the id of text, or 0 for an empty one or when there is no room.
static uint16_t intern(Interned *interned, String text)
{
    if (text.len == 0) {
        return 0;
    }
    String *place = strmap_get(interned->places, text);
    if (place == nullptr) {
        if (interned->count == interned->capacity) {
            return 0;
        }
        place = &interned->texts[interned->count++];
        *place = str_copy(interned->arena, text);
        strmap_put(interned->places, text, place);
    }
    return (uint16_t)(place - interned->texts + 1);
}

static String interned_text(const Interned *interned, uint16_t id)
{
    return id > 0 && id <= interned->count ? interned->texts[id - 1] : (String){ 0 };
}

Screen *screen_create(ColorDepth depth)
{
    Arena *arena = arena_create(0);
    Screen *screen = arena_push(arena, sizeof *screen);
    screen->arena = arena;
    screen->buffers = arena_create(0);
    screen->depth = depth;
    screen->repaint = true;
    screen->links = interned_create(LINK_CAPACITY);
    screen->clusters = interned_create(CLUSTER_CAPACITY);
    return screen;
}

void screen_destroy(Screen *screen)
{
    arena_destroy(screen->clusters.arena);
    arena_destroy(screen->links.arena);
    arena_destroy(screen->buffers);
    arena_destroy(screen->arena);
}

ColorDepth screen_depth(const Screen *screen)
{
    return screen->depth;
}

void screen_set_depth(Screen *screen, ColorDepth depth)
{
    if (screen->depth != depth) {
        screen->depth = depth;
        screen_invalidate(screen);
    }
}

void screen_resize(Screen *screen, int width, int height)
{
    arena_reset(screen->buffers);
    screen->width = width > 0 ? width : 0;
    screen->height = height > 0 ? height : 0;
    size_t count = arena_size_mul((size_t)screen->width, (size_t)screen->height);
    screen->cells = arena_push(screen->buffers, arena_size_mul(count, sizeof(Cell)));
    screen->shown = arena_push(screen->buffers, arena_size_mul(count, sizeof(Cell)));
    for (size_t i = 0; i < count; i++) {
        screen->cells[i] = BLANK;
    }
    screen->repaint = true;
    screen_view_reset(screen);
}

void screen_view(Screen *screen, int x, int y, int width, int height, Rect clip)
{
    screen->origin_x = x;
    screen->origin_y = y;
    screen->view_width = width;
    screen->view_height = height;
    screen->clip = rect_intersect(clip, (Rect){ 0, 0, screen->width, screen->height });
}

void screen_view_reset(Screen *screen)
{
    screen_view(screen, 0, 0, screen->width, screen->height, (Rect){ 0, 0, screen->width, screen->height });
}

int screen_width(const Screen *screen)
{
    return screen->view_width;
}

int screen_height(const Screen *screen)
{
    return screen->view_height;
}

// grid_cell is the cell at column and row of the whole grid, outside any view.
static Cell *grid_cell(Screen *screen, int column, int row)
{
    if (column < 0 || row < 0 || column >= screen->width || row >= screen->height) {
        return nullptr;
    }
    return &screen->cells[(size_t)row * (size_t)screen->width + (size_t)column];
}

Cell *screen_cell(Screen *screen, int x, int y)
{
    int column = x + screen->origin_x;
    int row = y + screen->origin_y;
    return rect_contains(screen->clip, column, row) ? grid_cell(screen, column, row) : nullptr;
}

// cluster_text is the character of several code points in cell, if that is
// what it still shows.
static String cluster_text(const Screen *screen, const Cell *cell)
{
    String text = interned_text(&screen->clusters, cell->cluster);
    size_t position = 0;
    uint32_t first = 0;
    return text.len > 0 && utf8_decode(text, &position, &first) && first == cell->glyph ? text : (String){ 0 };
}

String screen_cell_text(const Screen *screen, const Cell *cell, char buffer[UTF8_MAX_BYTES])
{
    String cluster = cluster_text(screen, cell);
    return cluster.len > 0 ? cluster : (String){ buffer, cell->glyph != 0 ? utf8_encode(cell->glyph, buffer) : 0 };
}

Rect rect_inner(Rect rect)
{
    return (Rect){ rect.x + 1, rect.y + 1, rect.width - 2, rect.height - 2 };
}

bool rect_contains(Rect rect, int x, int y)
{
    return x >= rect.x && y >= rect.y && x < rect.x + rect.width && y < rect.y + rect.height;
}

Rect rect_intersect(Rect a, Rect b)
{
    int x = max_int(a.x, b.x);
    int y = max_int(a.y, b.y);
    int right = min_int(a.x + a.width, b.x + b.width);
    int bottom = min_int(a.y + a.height, b.y + b.height);
    return (Rect){ x, y, max_int(right - x, 0), max_int(bottom - y, 0) };
}

Rect rect_inset(Rect rect, int cells)
{
    return (Rect){ rect.x + cells, rect.y + cells, max_int(rect.width - 2 * cells, 0),
                   max_int(rect.height - 2 * cells, 0) };
}

bool rect_is_empty(Rect rect)
{
    return rect.width <= 0 || rect.height <= 0;
}

// keep_whole blanks the outer half of a wide glyph that crosses the left or
// right edge of shown, a rect of the grid that is about to be covered, even
// beyond the view, so no half glyph is left behind.
static void keep_whole(Screen *screen, Rect shown)
{
    for (int row = shown.y; row < shown.y + shown.height; row++) {
        Cell *first = grid_cell(screen, shown.x, row);
        Cell *head = grid_cell(screen, shown.x - 1, row);
        if (first != nullptr && first->glyph == 0 && head != nullptr) {
            head->glyph = ' ';
        }
        Cell *beyond = grid_cell(screen, shown.x + shown.width, row);
        if (beyond != nullptr && beyond->glyph == 0) {
            beyond->glyph = ' ';
        }
    }
}

// under_text says whether the picture marked mark is under the text, so
// that what is drawn on its cells shows over it instead of cutting it.
static bool under_text(const Screen *screen, uint8_t mark)
{
    const TuiImage *image = mark != 0 ? &screen->images.items[mark - 1].image : nullptr;
    return image != nullptr && image->z < 0 && image->kind != TUI_IMAGE_ITERM2;
}

void screen_paint(Screen *screen, Rect rect, Rgb bg)
{
    Rect on_grid = { rect.x + screen->origin_x, rect.y + screen->origin_y, rect.width, rect.height };
    keep_whole(screen, rect_intersect(on_grid, screen->clip));
    for (int y = rect.y; y < rect.y + rect.height; y++) {
        for (int x = rect.x; x < rect.x + rect.width; x++) {
            Cell *cell = screen_cell(screen, x, y);
            if (cell != nullptr) {
                uint8_t image = under_text(screen, cell->image) ? cell->image : 0;
                *cell = (Cell) { .glyph = ' ', .fg = bg, .bg = bg, .image = image };
            }
        }
    }
}

void screen_paint_default(Screen *screen, Rect rect, Rgb bg)
{
    screen_paint(screen, rect, bg);
    for (int y = rect.y; y < rect.y + rect.height; y++) {
        for (int x = rect.x; x < rect.x + rect.width; x++) {
            Cell *cell = screen_cell(screen, x, y);
            if (cell != nullptr) {
                cell->attrs = ATTR_DEFAULT_BG;
                cell->image = 0;
            }
        }
    }
}

// set_cell writes one column and keeps wide glyphs whole: a half that loses
// its other half becomes a blank.
static void set_cell(Screen *screen, int x, int y, uint32_t glyph, Rgb fg, uint8_t attrs)
{
    Cell *cell = screen_cell(screen, x, y);
    int column = x + screen->origin_x;
    int row = y + screen->origin_y;
    if (cell->glyph == 0) {
        Cell *head = grid_cell(screen, column - 1, row);
        if (head != nullptr) {
            head->glyph = ' ';
        }
    }
    Cell *next = grid_cell(screen, column + 1, row);
    if (next != nullptr && next->glyph == 0) {
        next->glyph = ' ';
    }
    cell->glyph = glyph;
    cell->cluster = 0;
    cell->fg = fg;
    cell->attrs = (uint8_t)((attrs & ~ATTR_DEFAULT_BG) | (cell->attrs & ATTR_DEFAULT_BG));
    cell->link = 0;
    cell->image = under_text(screen, cell->image) ? cell->image : 0;
}

// cluster_id is the id of a character of several code points, encoded anew
// so that no malformed byte reaches the terminal, and cut if it is endless.
static uint16_t cluster_id(Screen *screen, String character)
{
    char bytes[CLUSTER_MAX_BYTES];
    size_t len = 0;
    for (size_t position = 0; position < character.len && len + UTF8_MAX_BYTES <= sizeof bytes;) {
        uint32_t codepoint;
        utf8_decode(character, &position, &codepoint);
        len += utf8_encode(codepoint, bytes + len);
    }
    return intern(&screen->clusters, (String){ bytes, len });
}

// put draws one character, as unicode_grapheme_next has it, width columns wide.
static int put(Screen *screen, int x, int y, String character, int width, Rgb fg, uint8_t attrs)
{
    if (width == 0 || screen_cell(screen, x, y) == nullptr) {
        return 0;
    }
    if (width == 2 && screen_cell(screen, x + 1, y) == nullptr) {
        set_cell(screen, x, y, ' ', fg, attrs);
        return 1;
    }
    size_t first = 0;
    uint32_t glyph;
    utf8_decode(character, &first, &glyph);
    set_cell(screen, x, y, glyph, fg, attrs);
    if (first < character.len) {
        screen_cell(screen, x, y)->cluster = cluster_id(screen, character);
    }
    if (width == 2) {
        set_cell(screen, x + 1, y, 0, fg, attrs);
    }
    return width;
}

void screen_glyph(Screen *screen, int x, int y, uint32_t glyph, Rgb fg, uint8_t attrs)
{
    char bytes[UTF8_MAX_BYTES];
    put(screen, x, y, (String){ bytes, utf8_encode(glyph, bytes) }, utf8_codepoint_width(glyph), fg, attrs);
}

// next_character is the character at *position, which it moves past it.
static String next_character(String text, size_t *position)
{
    size_t start = *position;
    *position = unicode_grapheme_next(text, start);
    return str_slice(text, start, *position);
}

int screen_text(Screen *screen, int x, int y, int max_columns, String text, Rgb fg, uint8_t attrs)
{
    int used = 0;
    size_t position = 0;
    while (position < text.len) {
        String character = next_character(text, &position);
        int width = (int)unicode_width(character);
        if (used + width > max_columns) {
            break;
        }
        put(screen, x + used, y, character, width, fg, attrs);
        used += width;
    }
    return used;
}

// Ink is what styled text writes with; a background only where it set one.
typedef struct Ink {
    Rgb fg;
    Rgb bg;
    bool has_bg;
    bool reverse;
    uint8_t attrs;
    String link; // the uri the characters link to, or none
} Ink;

static uint8_t sgr_value(unsigned value)
{
    return (uint8_t)(value > 255 ? 255 : value);
}

// extended_color reads the colour that follows the 38 or 48 at params[*i],
// 5;n or 2;r;g;b, and leaves *i on its last parameter.
static bool extended_color(const unsigned *params, size_t count, size_t *i, Rgb *color)
{
    if (*i + 2 < count && params[*i + 1] == 5) {
        *color = xterm_to_rgb(sgr_value(params[*i + 2]));
        *i += 2;
        return true;
    }
    if (*i + 4 < count && params[*i + 1] == 2) {
        *color = (Rgb){ sgr_value(params[*i + 2]), sgr_value(params[*i + 3]), sgr_value(params[*i + 4]) };
        *i += 4;
        return true;
    }
    *i = count;
    return false;
}

static Rgb basic_color(const Rgb *ansi, unsigned index)
{
    return ansi != nullptr ? ansi[index] : xterm_to_rgb((uint8_t)index);
}

static void apply_sgr(Ink *ink, String text, Ink plain, const Rgb *ansi)
{
    unsigned params[SGR_PARAMS];
    size_t count = 0;
    bool more = true;
    while (more && count < SGR_PARAMS) {
        String field;
        more = str_cut(text, ';', &field, &text);
        uint64_t value = 0;
        params[count++] = str_parse_u64(field, &value) && value < 1000 ? (unsigned)value : 0;
    }
    for (size_t i = 0; i < count; i++) {
        unsigned p = params[i];
        if (p == 0) {
            // A reset ends the style; only OSC 8 ends a link, as in a terminal.
            String link = ink->link;
            *ink = plain;
            ink->link = link;
        } else if (p >= 1 && p <= 4) {
            ink->attrs = (uint8_t)(ink->attrs | 1u << (p - 1));
        } else if (p == 22) {
            ink->attrs = (uint8_t)(ink->attrs & ~(ATTR_BOLD | ATTR_DIM));
        } else if (p == 23) {
            ink->attrs = (uint8_t)(ink->attrs & ~ATTR_ITALIC);
        } else if (p == 24) {
            ink->attrs = (uint8_t)(ink->attrs & ~ATTR_UNDERLINE);
        } else if (p == 7 || p == 27) {
            ink->reverse = p == 7;
        } else if (p >= 30 && p <= 37) {
            ink->fg = basic_color(ansi, p - 30);
            ink->attrs = (uint8_t)(ink->attrs & ~ATTR_DEFAULT_FG);
        } else if (p >= 90 && p <= 97) {
            ink->fg = basic_color(ansi, p - 90 + 8);
            ink->attrs = (uint8_t)(ink->attrs & ~ATTR_DEFAULT_FG);
        } else if (p == 39) {
            ink->fg = plain.fg;
            ink->attrs = (uint8_t)((ink->attrs & ~ATTR_DEFAULT_FG) | (plain.attrs & ATTR_DEFAULT_FG));
        } else if (p >= 40 && p <= 47) {
            ink->bg = basic_color(ansi, p - 40);
            ink->has_bg = true;
        } else if (p >= 100 && p <= 107) {
            ink->bg = basic_color(ansi, p - 100 + 8);
            ink->has_bg = true;
        } else if (p == 49) {
            ink->has_bg = false;
        } else if (p == 38) {
            if (extended_color(params, count, &i, &ink->fg)) {
                ink->attrs = (uint8_t)(ink->attrs & ~ATTR_DEFAULT_FG);
            }
        } else if (p == 48) {
            ink->has_bg = extended_color(params, count, &i, &ink->bg) || ink->has_bg;
        }
    }
}

// apply_hyperlink links the characters after an OSC 8 escape, ESC ] 8 ;
// params ; uri ended by BEL or ESC \, to its uri, and ends the link for an
// empty one. An unterminated escape changes nothing.
static void apply_hyperlink(Ink *ink, String escape)
{
    String body = str_ends_with(escape, S("\x07"))    ? str_slice(escape, 2, escape.len - 1)
                : str_ends_with(escape, S("\x1b\\")) ? str_slice(escape, 2, escape.len - 2)
                                                     : (String){ 0 };
    String params;
    String uri;
    if (str_starts_with(body, S("8;")) && str_cut(str_slice(body, 2, body.len), ';', &params, &uri)) {
        ink->link = uri;
    }
}

// next_styled is next_character after applying the SGR and OSC 8 sequences
// before it to ink and skipping other escape sequences. It is empty at the
// end of text.
static String next_styled(String text, size_t *position, Ink *ink, Ink plain, const Rgb *ansi)
{
    while (*position < text.len && text.data[*position] == ESC) {
        size_t end = ansi_escape_end(text, *position);
        String escape = str_slice(text, *position, end);
        if (escape.len >= 3 && escape.data[1] == '[' && escape.data[escape.len - 1] == 'm') {
            apply_sgr(ink, str_slice(escape, 2, escape.len - 1), plain, ansi);
        } else if (escape.len >= 3 && escape.data[1] == ']') {
            apply_hyperlink(ink, escape);
        }
        *position = end;
    }
    return next_character(text, position);
}

// put_ink is put with ink's background, or with reverse video the colours
// swapped over the background already there. Reverse video swaps what the
// cells hold, so a terminal's own colour becomes the guess at it.
static int put_ink(Screen *screen, int x, int y, String character, int width, Ink ink)
{
    Cell *cell = screen_cell(screen, x, y);
    if (cell == nullptr) {
        return 0;
    }
    Rgb bg = ink.has_bg ? ink.bg : cell->bg;
    bool default_bg = !ink.has_bg && (cell->attrs & ATTR_DEFAULT_BG) != 0;
    if (ink.reverse) {
        Rgb fg = ink.fg;
        ink.fg = bg;
        bg = fg;
        default_bg = false;
        ink.attrs = (uint8_t)(ink.attrs & ~ATTR_DEFAULT_FG);
    }
    uint16_t link = screen_link(screen, ink.link);
    int written = put(screen, x, y, character, width, ink.fg, ink.attrs);
    for (int i = 0; i < written; i++) {
        Cell *placed = screen_cell(screen, x + i, y);
        placed->link = link;
        placed->bg = bg;
        placed->attrs = (uint8_t)(default_bg ? placed->attrs | ATTR_DEFAULT_BG : placed->attrs & ~ATTR_DEFAULT_BG);
    }
    return written;
}

int screen_styled(Screen *screen, int x, int y, int max_columns, String text, Rgb fg, uint8_t attrs)
{
    Ink plain = { .fg = fg, .attrs = attrs };
    Ink ink = plain;
    int used = 0;
    size_t position = 0;
    String character;
    while ((character = next_styled(text, &position, &ink, plain, nullptr)).len > 0) {
        int width = (int)unicode_width(character);
        if (used + width > max_columns) {
            break;
        }
        put_ink(screen, x + used, y, character, width, ink);
        used += width;
    }
    return used;
}

// Wrap places the characters of styled text in rows of rect.width columns and,
// with a screen, draws the rows from skip_rows on that fit in rect.
typedef struct Wrap {
    Screen *screen;
    Rect rect;
    int skip_rows;
    int row;
    int column;
    int line_column; // for tab stops, which count from the start of the text
} Wrap;

static void wrap_place(Wrap *wrap, String character, int width, Ink ink)
{
    if (wrap->column + width > wrap->rect.width && wrap->column > 0) {
        wrap->row++;
        wrap->column = 0;
    }
    int shown_row = wrap->row - wrap->skip_rows;
    if (wrap->screen != nullptr && shown_row >= 0 && shown_row < wrap->rect.height) {
        put_ink(wrap->screen, wrap->rect.x + wrap->column, wrap->rect.y + shown_row, character, width, ink);
    }
    wrap->column += width;
    wrap->line_column += width;
}

static void wrap_text(Wrap *wrap, String text, TextStyle style)
{
    if (wrap->rect.width < 1) {
        wrap->rect.width = 1;
    }
    Ink plain = { .fg = style.fg, .attrs = style.attrs };
    Ink ink = plain;
    size_t position = 0;
    String character;
    while ((character = next_styled(text, &position, &ink, plain, style.ansi)).len > 0) {
        if (character.data[0] == '\t') {
            for (int spaces = TAB_STOP - wrap->line_column % TAB_STOP; spaces > 0; spaces--) {
                wrap_place(wrap, S(" "), 1, ink);
            }
            continue;
        }
        int width = (int)unicode_width(character);
        if (width > 0) {
            wrap_place(wrap, character, width, ink);
        }
    }
}

int screen_wrapped(Screen *screen, Rect rect, int skip_rows, String text, TextStyle style)
{
    Wrap wrap = { .screen = screen, .rect = rect, .skip_rows = skip_rows };
    wrap_text(&wrap, text, style);
    int rows = wrap.row + 1 - skip_rows;
    return rows < 0 ? 0 : rows > rect.height ? rect.height : rows;
}

int wrapped_rows(String text, int width)
{
    Wrap wrap = { .rect.width = width };
    wrap_text(&wrap, text, (TextStyle){ 0 });
    return wrap.row + 1;
}

void wrapped_end(String text, int width, int *row, int *column)
{
    Wrap wrap = { .rect.width = width };
    wrap_text(&wrap, text, (TextStyle){ 0 });
    bool full = wrap.column >= wrap.rect.width;
    *row = wrap.row + (full ? 1 : 0);
    *column = full ? 0 : wrap.column;
}

uint16_t screen_link(Screen *screen, String uri)
{
    if (uri.len == 0 || uri.len > LINK_MAX_BYTES) {
        return 0;
    }
    for (size_t i = 0; i < uri.len; i++) {
        // OSC 8 takes printable ASCII; anything else could end the
        // sequence, as a C1 ST in UTF-8 does, and must be percent-encoded.
        unsigned char byte = (unsigned char)uri.data[i];
        if (byte < 0x20 || byte > 0x7e) {
            return 0;
        }
    }
    return intern(&screen->links, uri);
}

void screen_mark_link(Screen *screen, Rect rect, uint16_t link)
{
    if (link > screen->links.count) {
        link = 0;
    }
    for (int y = rect.y; y < rect.y + rect.height; y++) {
        for (int x = rect.x; x < rect.x + rect.width; x++) {
            Cell *cell = screen_cell(screen, x, y);
            if (cell != nullptr) {
                cell->link = link;
            }
        }
    }
}

// forget_unseen keeps only the links and characters that cells show, so that
// a screen that shows many over time does not run out of ids.
static void forget_unseen(Screen *screen)
{
    Interned links = interned_create(LINK_CAPACITY);
    Interned clusters = interned_create(CLUSTER_CAPACITY);
    size_t cells = (size_t)screen->width * (size_t)screen->height;
    for (size_t i = 0; i < cells; i++) {
        Cell *cell = &screen->cells[i];
        cell->link = intern(&links, interned_text(&screen->links, cell->link));
        cell->cluster = intern(&clusters, interned_text(&screen->clusters, cell->cluster));
    }
    arena_destroy(screen->links.arena);
    arena_destroy(screen->clusters.arena);
    screen->links = links;
    screen->clusters = clusters;
}

ImageSlots *screen_images(Screen *screen)
{
    return &screen->images;
}

void screen_unmark_image(Screen *screen, Rect on_grid, uint8_t mark)
{
    for (int row = on_grid.y; row < on_grid.y + on_grid.height; row++) {
        for (int column = on_grid.x; column < on_grid.x + on_grid.width; column++) {
            Cell *cell = grid_cell(screen, column, row);
            if (cell != nullptr && cell->image == mark) {
                cell->image = 0;
            }
        }
    }
}

Rect screen_mark_image(Screen *screen, Rect rect, Rect before, uint8_t mark)
{
    screen_unmark_image(screen, before, mark);
    for (int y = rect.y; y < rect.y + rect.height; y++) {
        for (int x = rect.x; x < rect.x + rect.width; x++) {
            Cell *cell = screen_cell(screen, x, y);
            if (cell != nullptr) {
                set_cell(screen, x, y, ' ', cell->fg, cell->attrs);
                cell->image = mark;
            }
        }
    }
    return (Rect){ rect.x + screen->origin_x, rect.y + screen->origin_y, rect.width, rect.height };
}

void screen_shade(Screen *screen, Rect rect, double factor)
{
    for (int y = rect.y; y < rect.y + rect.height; y++) {
        for (int x = rect.x; x < rect.x + rect.width; x++) {
            Cell *cell = screen_cell(screen, x, y);
            if (cell != nullptr) {
                cell->fg = rgb_scale(cell->fg, factor);
                cell->bg = rgb_scale(cell->bg, factor);
                cell->attrs = (uint8_t)(cell->attrs & ~(ATTR_DEFAULT_FG | ATTR_DEFAULT_BG));
            }
        }
    }
}

void screen_fade(Screen *screen, Rect rect, Rgb toward, double t)
{
    for (int y = rect.y; y < rect.y + rect.height; y++) {
        for (int x = rect.x; x < rect.x + rect.width; x++) {
            Cell *cell = screen_cell(screen, x, y);
            if (cell != nullptr) {
                cell->fg = rgb_mix_oklab(cell->fg, toward, t);
                cell->bg = rgb_mix_oklab(cell->bg, toward, t);
                cell->attrs = (uint8_t)(cell->attrs & ~(ATTR_DEFAULT_FG | ATTR_DEFAULT_BG));
            }
        }
    }
}

void screen_invalidate(Screen *screen)
{
    screen->repaint = true;
}

static bool cell_equal(const Cell *a, const Cell *b)
{
    return a->glyph == b->glyph && a->cluster == b->cluster && a->attrs == b->attrs && a->link == b->link &&
           a->image == b->image && rgb_equal(a->fg, b->fg) && rgb_equal(a->bg, b->bg);
}

// Pen is the style the terminal writes with.
typedef struct {
    Rgb fg;
    Rgb bg;
    uint8_t attrs;
    bool known;
    uint16_t link;
} Pen;

static void use_link(StringBuilder *out, const Screen *screen, Pen *pen, uint16_t link)
{
    if (pen->link == link) {
        return;
    }
    str_builder_append(out, S("\x1b]8;;"));
    if (link != 0) {
        str_builder_append(out, interned_text(&screen->links, link));
    }
    str_builder_append(out, S("\x1b\\"));
    pen->link = link;
}

static void use_pen(StringBuilder *out, ColorDepth depth, Pen *pen, const Cell *cell)
{
    bool colored = depth != COLOR_DEPTH_NONE;
    bool own_fg = colored && (cell->attrs & ATTR_DEFAULT_FG) == 0;
    bool own_bg = colored && (cell->attrs & ATTR_DEFAULT_BG) == 0;
    if (!pen->known || pen->attrs != cell->attrs) {
        str_builder_append(out, S("\x1b[0"));
        static const char *const CODES[] = { ";1", ";2", ";3", ";4" };
        for (size_t i = 0; i < countof(CODES); i++) {
            if ((cell->attrs & (1u << i)) != 0) {
                str_builder_append(out, S(CODES[i]));
            }
        }
        if (own_fg) {
            str_builder_append_char(out, ';');
            sgr_append_color(out, depth, cell->fg, false);
        }
        if (own_bg) {
            str_builder_append_char(out, ';');
            sgr_append_color(out, depth, cell->bg, true);
        }
        str_builder_append_char(out, 'm');
        *pen = (Pen){ .fg = cell->fg, .bg = cell->bg, .attrs = cell->attrs, .known = true };
        return;
    }
    if (own_fg && !rgb_equal(pen->fg, cell->fg)) {
        str_builder_append(out, S("\x1b["));
        sgr_append_color(out, depth, cell->fg, false);
        str_builder_append_char(out, 'm');
        pen->fg = cell->fg;
    }
    if (own_bg && !rgb_equal(pen->bg, cell->bg)) {
        str_builder_append(out, S("\x1b["));
        sgr_append_color(out, depth, cell->bg, true);
        str_builder_append_char(out, 'm');
        pen->bg = cell->bg;
    }
}

// write_unsettled writes a character terminals disagree on the width of, such
// as a joined emoji, over the width columns it has here, with room columns
// left in the row. It returns how many it takes where each code point is
// drawn on its own: fewer leave a blank, and more cover what is to the right
// but do not wrap.
static int write_unsettled(StringBuilder *out, String character, int width, int room)
{
    int columns = (int)utf8_width(character);
    str_builder_append_format(out, "\x1b[%dX", width);
    str_builder_append(out, columns > room ? S("\x1b[?7l") : S(""));
    str_builder_append(out, character);
    str_builder_append(out, columns > room ? S("\x1b[?7h") : S(""));
    return columns;
}

// part_of is the first rows in a row of the slot's rect whose cells all still
// show it, counted from the rect's first row in y.
static Rect part_of(Screen *screen, const ImageSlot *slot, uint8_t mark)
{
    Rect part = { 0 };
    for (int row = 0; row < slot->rect.height; row++) {
        bool whole = true;
        for (int column = 0; column < slot->rect.width && whole; column++) {
            const Cell *cell = screen_cell(screen, slot->rect.x + column, slot->rect.y + row);
            whole = cell != nullptr && cell->image == mark;
        }
        if (whole) {
            part = part.height > 0 ? part : (Rect){ .y = row, .width = slot->rect.width };
            part.height++;
        } else if (part.height > 0) {
            break;
        }
    }
    return part;
}

// images_resolve finds what the cells show of each picture, before they are rendered.
static void images_resolve(Screen *screen)
{
    ImageSlots *slots = screen_images(screen);
    for (size_t i = 0; i < countof(slots->items); i++) {
        ImageSlot *slot = &slots->items[i];
        if (slot->image.id == 0) {
            continue;
        }
        uint8_t mark = (uint8_t)(i + 1);
        slot->part = part_of(screen, slot, mark);
        bool cut = slot->part.height < slot->rect.height;
        if (slot->forgotten || (cut && slot->image.kind == TUI_IMAGE_ITERM2)) {
            slot->part = (Rect){ 0 };
            screen_unmark_image(screen, slot->rect, mark);
        }
    }
}

// show appends what shows the slot's part of its picture where it is.
static void show(ImageSlot *slot, Arena *scratch, StringBuilder *out)
{
    const TuiImage *image = &slot->image;
    const Rect part = slot->part;
    str_builder_append_format(out, "\x1b[%d;%dH", slot->rect.y + part.y + 1, slot->rect.x + 1);
    if (image->kind == TUI_IMAGE_ITERM2) {
        str_builder_append(out, image_show_iterm2(scratch, image->data, slot->rect.width, slot->rect.height));
        slot->version = image->version;
        return;
    }
    ImagePlacement placement = { .id = image->id, .placement = 1, .columns = slot->rect.width, .rows = slot->rect.height,
                                 .z = image->z < 0 ? IMAGE_UNDER_BACKGROUNDS : 0 };
    bool whole = part.height == slot->rect.height;
    if (!slot->sent || slot->version != image->version) {
        String sent = { 0 };
        if (image->kind == TUI_IMAGE_PNG) {
            sent = image_send_png(scratch, image->id, image->data);
        } else if (image_show_rgb(scratch, image->data, image->size.width, image->size.height, placement, &sent, nullptr) !=
                   ERR_OK) {
            return;
        }
        str_builder_append(out, sent);
        slot->sent = true;
        slot->version = image->version;
        if (whole && image->kind == TUI_IMAGE_RGB) {
            return;
        }
    }
    int top = (int)((int64_t)image->size.height * part.y / slot->rect.height);
    int bottom = (int)((int64_t)image->size.height * (part.y + part.height) / slot->rect.height);
    placement.rows = part.height;
    str_builder_append(out, image_place(scratch, placement, top, bottom > top ? bottom - top : 1));
}

static bool rect_equal(Rect a, Rect b)
{
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

void images_render(Screen *screen, Arena *scratch, StringBuilder *out, bool repaint)
{
    ImageSlots *slots = screen_images(screen);
    for (size_t i = 0; i < countof(slots->items); i++) {
        ImageSlot *slot = &slots->items[i];
        if (slot->image.id == 0) {
            continue;
        }
        ArenaMark mark = arena_mark(scratch);
        bool kitty = slot->image.kind != TUI_IMAGE_ITERM2;
        if (slot->forgotten) {
            str_builder_append(out, kitty && slot->sent ? image_delete(scratch, slot->image.id) : S(""));
            *slot = (ImageSlot){ 0 };
            arena_release(mark);
            continue;
        }
        // The terminal may have dropped its pictures with the rest of the screen.
        slot->sent = slot->sent && !repaint;
        bool changed = repaint || !rect_equal(slot->part, slot->shown_part) || !rect_equal(slot->rect, slot->shown_rect) ||
                       slot->version != slot->image.version;
        if (slot->part.height > 0 && changed) {
            show(slot, scratch, out);
        } else if (slot->part.height == 0 && slot->shown_part.height > 0 && kitty) {
            str_builder_append(out, image_hide(scratch, slot->image.id));
        }
        slot->shown_part = slot->part;
        slot->shown_rect = slot->rect;
        arena_release(mark);
    }
}

void images_forget(Screen *screen)
{
    ImageSlots *slots = screen_images(screen);
    for (size_t i = 0; i < countof(slots->items); i++) {
        slots->items[i].forgotten = slots->items[i].image.id != 0;
    }
}

void screen_render(Screen *screen, StringBuilder *out)
{
    images_resolve(screen);
    Pen pen = { 0 };
    int cursor_x = -1;
    int cursor_y = -1;
    for (int y = 0; y < screen->height; y++) {
        int covered = 0; // where an unsettled character may have drawn over the cells before
        for (int x = 0; x < screen->width; x++) {
            size_t index = (size_t)y * (size_t)screen->width + (size_t)x;
            const Cell *cell = &screen->cells[index];
            bool kept = !screen->repaint && (x >= covered || cell->image != 0) && cell_equal(cell, &screen->shown[index]);
            if (cell->glyph == 0 || kept) {
                continue;
            }
            if (cursor_x != x || cursor_y != y) {
                str_builder_append_format(out, "\x1b[%d;%dH", y + 1, x + 1);
            }
            use_link(out, screen, &pen, cell->link);
            use_pen(out, screen->depth, &pen, cell);
            char bytes[UTF8_MAX_BYTES];
            String character = screen_cell_text(screen, cell, bytes);
            int width = x + 1 < screen->width && cell[1].glyph == 0 ? 2 : 1;
            if (cell->cluster != 0 || utf8_codepoint_width(cell->glyph) != width) {
                covered = max_int(covered, x + write_unsettled(out, character, width, screen->width - x));
                cursor_x = -1;
                continue;
            }
            str_builder_append(out, character);
            cursor_x = x + width;
            cursor_y = y;
            if (cursor_x >= screen->width) {
                cursor_x = -1;
            }
        }
    }
    use_link(out, screen, &pen, 0);
    images_render(screen, screen->arena, out, screen->repaint);
    if (screen->links.count > LINK_CAPACITY / 2 || screen->clusters.count > CLUSTER_CAPACITY / 2) {
        forget_unseen(screen);
    }
    size_t count = (size_t)screen->width * (size_t)screen->height;
    if (count > 0) {
        memcpy(screen->shown, screen->cells, count * sizeof(Cell));
    }
    screen->repaint = false;
}
