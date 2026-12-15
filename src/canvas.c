#include "tui/canvas.h"

#include "internal.h"
#include "mc/text/unicode.h"
#include "mc/text/utf8.h"

const Rgb TUI_INK = { 0xd0, 0xd0, 0xd0 };
const Rgb TUI_PAPER = { 0x00, 0x00, 0x00 };

static bool is_control(uint32_t codepoint)
{
    return codepoint < 0x20 || (codepoint >= 0x7f && codepoint < 0xa0);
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
    int width = (int)utf8_width(unicode_nfc(scratch, text));
    arena_release(mark);
    return width;
}

// fill_blank blanks a wide glyph that crosses either side of rect whole
// first, since screen_paint would leave its outer half behind.
void fill_blank(Screen *screen, Rect rect)
{
    if (rect_is_empty(rect)) {
        return;
    }
    int right = rect.x + rect.width - 1;
    for (int y = rect.y; y < rect.y + rect.height; y++) {
        const Cell *first = screen_cell(screen, rect.x, y);
        if (first != nullptr && first->glyph == 0) {
            screen_glyph(screen, rect.x, y, ' ', TUI_INK, ATTR_DEFAULT_FG);
        }
        const Cell *beyond = screen_cell(screen, right + 1, y);
        if (beyond != nullptr && beyond->glyph == 0) {
            screen_glyph(screen, right, y, ' ', TUI_INK, ATTR_DEFAULT_FG);
        }
    }
    screen_paint_default(screen, rect, TUI_PAPER);
}

TuiSize canvas_size(const Canvas *canvas)
{
    return canvas->size;
}

void canvas_fill(Canvas *canvas, Rect rect)
{
    Rect on_screen = { canvas->x + rect.x, canvas->y + rect.y, rect.width, rect.height };
    fill_blank(canvas->screen, rect_intersect(canvas->clip, on_screen));
}

void canvas_glyph(Canvas *canvas, int x, int y, uint32_t glyph, uint8_t attrs)
{
    int width = utf8_codepoint_width(glyph);
    int column = canvas->x + x;
    int row = canvas->y + y;
    if (width == 0 || !rect_contains(canvas->clip, column, row) ||
        !rect_contains(canvas->clip, column + width - 1, row)) {
        return;
    }
    screen_glyph(canvas->screen, column, row, glyph, TUI_INK, (uint8_t)(attrs | ATTR_DEFAULT_FG));
}

int canvas_text(Canvas *canvas, int x, int y, String text, uint8_t attrs)
{
    ArenaMark mark = arena_mark(canvas->scratch);
    String normalised = unicode_nfc(canvas->scratch, text);
    int column = x;
    size_t position = 0;
    while (position < normalised.len) {
        uint32_t codepoint;
        utf8_decode(normalised, &position, &codepoint);
        canvas_glyph(canvas, column, y, codepoint, attrs);
        column += utf8_codepoint_width(codepoint);
    }
    arena_release(mark);
    return column - x;
}
