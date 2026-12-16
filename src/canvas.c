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
    int width = (int)utf8_width(unicode_nfc(scratch, text));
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

void canvas_glyph(Canvas *canvas, int x, int y, uint32_t glyph, Rgb fg, uint8_t attrs)
{
    int width = utf8_codepoint_width(glyph);
    if (width == 0 || screen_cell(canvas->screen, x, y) == nullptr ||
        screen_cell(canvas->screen, x + width - 1, y) == nullptr) {
        return;
    }
    screen_glyph(canvas->screen, x, y, glyph, fg, attrs);
}

int canvas_text(Canvas *canvas, int x, int y, String text, Rgb fg, uint8_t attrs)
{
    ArenaMark mark = arena_mark(canvas->scratch);
    String normalised = unicode_nfc(canvas->scratch, text);
    int column = x;
    size_t position = 0;
    while (position < normalised.len) {
        uint32_t codepoint;
        utf8_decode(normalised, &position, &codepoint);
        canvas_glyph(canvas, column, y, codepoint, fg, attrs);
        column += utf8_codepoint_width(codepoint);
    }
    arena_release(mark);
    return column - x;
}
