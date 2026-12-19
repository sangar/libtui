#include "tui/canvas.h"

#include "canvas.h"
#include "screen.h"
#include "tui.h"
#include "mc/text/unicode.h"
#include "mc/text/utf8.h"

const Rgb TUI_INK = { 0xd0, 0xd0, 0xd0 };
const Rgb TUI_PAPER = { 0x00, 0x00, 0x00 };

bool is_control(uint32_t codepoint)
{
    return codepoint < 0x20 || (codepoint >= 0x7f && codepoint < 0xa0);
}

Brush tui_brush(const Tui *ui, Rgb color)
{
    return ui->themed ? (Brush){ color, 0 } : (Brush){ TUI_INK, ATTR_DEFAULT_FG };
}

bool label_is_valid(String text)
{
    if (!utf8_is_valid(text)) {
        return false;
    }
    size_t position = 0;
    while (position < text.len) {
        uint32_t codepoint;
        utf8_decode(text, &position, &codepoint);
        if (is_control(codepoint)) {
            return false;
        }
    }
    return true;
}

int label_width(Arena *scratch, String text)
{
    ArenaMark mark = arena_mark(scratch);
    int width = (int)unicode_width(unicode_nfc(scratch, text));
    arena_release(mark);
    return width;
}

void fill_blank(const Tui *ui, Screen *screen, Rect rect, TuiColor background)
{
    if (!ui->themed) {
        screen_paint_default(screen, rect, TUI_PAPER);
        return;
    }
    screen_paint(screen, rect, background.set ? background.rgb : ui->theme.background);
}

void canvas_enter(const Canvas *canvas)
{
    Rect area = canvas->area;
    screen_view(canvas->screen, area.x, area.y, area.width, area.height, canvas->clip);
}

Canvas canvas_part(const Canvas *canvas, Rect rect)
{
    Canvas part = *canvas;
    part.area = (Rect){ canvas->area.x + rect.x, canvas->area.y + rect.y, rect.width, rect.height };
    part.clip = rect_intersect(canvas->clip, part.area);
    return part;
}

TuiSize canvas_size(const Canvas *canvas)
{
    return (TuiSize){ canvas->area.width, canvas->area.height };
}

Screen *canvas_screen(Canvas *canvas)
{
    return canvas->screen;
}

void canvas_animate(const Canvas *canvas)
{
    canvas_animate_at(canvas, canvas->element.owner->now_ms);
}

void canvas_animate_at(const Canvas *canvas, int64_t at_ms)
{
    Tui *ui = canvas->element.owner;
    ui->next_frame_ms = at_ms < ui->next_frame_ms ? at_ms : ui->next_frame_ms;
}

void canvas_fill(Canvas *canvas, Rect rect)
{
    fill_blank(canvas->element.owner, canvas->screen, rect, canvas->background);
}

// draw_character draws one character, unless the canvas cuts it, and returns
// the columns it spans.
static int draw_character(Canvas *canvas, int x, int y, String character, Rgb fg, uint8_t attrs)
{
    int width = (int)unicode_width(character);
    if (width > 0 && screen_cell(canvas->screen, x, y) != nullptr &&
        screen_cell(canvas->screen, x + width - 1, y) != nullptr) {
        screen_text(canvas->screen, x, y, width, character, fg, attrs);
    }
    return width;
}

void canvas_glyph(Canvas *canvas, int x, int y, uint32_t glyph, Rgb fg, uint8_t attrs)
{
    char bytes[UTF8_MAX_BYTES];
    draw_character(canvas, x, y, (String){ bytes, utf8_encode(glyph, bytes) }, fg, attrs);
}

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

static void mark_matches(Canvas *canvas, Rect rect, const Search *search)
{
    if (search->characters.count == 0 || search->columns > rect.width) {
        return;
    }
    const Tui *ui = canvas->element.owner;
    bool colours = ui->themed && ui->depth != COLOR_DEPTH_NONE;
    for (int y = rect.y; y < rect.y + rect.height; y++) {
        for (int x = rect.x; x + search->columns <= rect.x + rect.width; x++) {
            if (!matches_at(canvas->screen, x, y, search)) {
                continue;
            }
            for (int i = 0; i < search->columns; i++) {
                Cell *cell = screen_cell(canvas->screen, x + i, y);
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

int canvas_wrapped(Canvas *canvas, Rect rect, int skip_rows, String text, String search)
{
    const Tui *ui = canvas->element.owner;
    Brush brush = tui_brush(ui, ui->theme.text);
    TextStyle style = { brush.fg, brush.attrs, ui->themed ? ui->theme.ansi : nullptr };
    int rows = screen_wrapped(canvas->screen, rect, skip_rows, text, style);
    ArenaMark mark = arena_mark(canvas->scratch);
    Search found = search_for(canvas->scratch, search);
    mark_matches(canvas, (Rect){ rect.x, rect.y, rect.width, rows }, &found);
    arena_release(mark);
    return rows;
}

int canvas_text(Canvas *canvas, int x, int y, String text, Rgb fg, uint8_t attrs)
{
    ArenaMark mark = arena_mark(canvas->scratch);
    String normalised = unicode_nfc(canvas->scratch, text);
    int column = x;
    for (size_t at = 0; at < normalised.len;) {
        size_t next = unicode_grapheme_next(normalised, at);
        column += draw_character(canvas, column, y, str_slice(normalised, at, next), fg, attrs);
        at = next;
    }
    arena_release(mark);
    return column - x;
}
