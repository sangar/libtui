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

void fill_blank(Screen *screen, Rect rect)
{
    screen_paint_default(screen, rect, TUI_PAPER);
}

TuiSize canvas_size(const Canvas *canvas)
{
    return canvas->size;
}

Screen *canvas_screen(Canvas *canvas)
{
    return canvas->screen;
}

void canvas_fill(Canvas *canvas, Rect rect)
{
    fill_blank(canvas->screen, rect);
}

void canvas_glyph(Canvas *canvas, int x, int y, uint32_t glyph, uint8_t attrs)
{
    int width = utf8_codepoint_width(glyph);
    if (width == 0 || screen_cell(canvas->screen, x, y) == nullptr ||
        screen_cell(canvas->screen, x + width - 1, y) == nullptr) {
        return;
    }
    screen_glyph(canvas->screen, x, y, glyph, TUI_INK, (uint8_t)(attrs | ATTR_DEFAULT_FG));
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
