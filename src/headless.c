#include "tui/headless.h"

#include "internal.h"
#include "mc/text/utf8.h"

static const char STYLE_KEYS[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
                                 "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~";
enum { STYLE_KEY_COUNT = sizeof STYLE_KEYS - 1 };

// cell_style is the SGR parameters cell renders as at depth.
static String cell_style(Arena *arena, ColorDepth depth, const Cell *cell)
{
    StringBuilder out = str_builder_create(arena, 48);
    for (unsigned attribute = 0; attribute < 4; attribute++) {
        if ((cell->attrs & (1u << attribute)) != 0) {
            str_builder_append_format(&out, out.len > 0 ? ";%u" : "%u", attribute + 1);
        }
    }
    if (depth != COLOR_DEPTH_NONE) {
        str_builder_append(&out, out.len > 0 ? S(";") : S(""));
        if ((cell->attrs & ATTR_DEFAULT_FG) != 0) {
            str_builder_append(&out, S("39"));
        } else {
            sgr_append_color(&out, depth, cell->fg, false);
        }
        str_builder_append_char(&out, ';');
        if ((cell->attrs & ATTR_DEFAULT_BG) != 0) {
            str_builder_append(&out, S("49"));
        } else {
            sgr_append_color(&out, depth, cell->bg, true);
        }
    }
    return out.len > 0 ? str_builder_finish(&out) : S("0");
}

static size_t style_index(StringList *styles, Arena *arena, String style)
{
    for (size_t i = 0; i < styles->count; i++) {
        if (str_equal(styles->items[i], style)) {
            return i;
        }
    }
    strlist_push(arena, styles, style);
    return styles->count - 1;
}

// append_key writes the key of style index, in two characters when the
// styles outnumber the keys.
static void append_key(StringBuilder *out, size_t index, bool two)
{
    if (two) {
        str_builder_append_char(out, STYLE_KEYS[index / STYLE_KEY_COUNT]);
    }
    str_builder_append_char(out, STYLE_KEYS[index % STYLE_KEY_COUNT]);
}

String screen_snapshot(Arena *arena, Screen *screen)
{
    int width = screen_width(screen);
    int height = screen_height(screen);
    size_t cells = arena_size_mul((size_t)width, (size_t)height);
    StringList styles = { 0 };
    size_t *keys = arena_push(arena, arena_size_mul(cells, sizeof *keys));
    StringBuilder out = str_builder_create(arena, arena_size_mul(cells, 4));
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            const Cell *cell = screen_cell(screen, x, y);
            keys[y * width + x] = style_index(&styles, arena, cell_style(arena, screen_depth(screen), cell));
            char bytes[UTF8_MAX_BYTES];
            str_builder_append(&out, (String){ bytes, cell->glyph != 0 ? utf8_encode(cell->glyph, bytes) : 0 });
        }
        str_builder_append(&out, S("|\n"));
    }
    bool two = styles.count > STYLE_KEY_COUNT;
    str_builder_append_char(&out, '\n');
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            append_key(&out, keys[y * width + x], two);
        }
        str_builder_append_char(&out, '\n');
    }
    str_builder_append_char(&out, '\n');
    for (size_t i = 0; i < styles.count; i++) {
        append_key(&out, i, two);
        str_builder_append_char(&out, ' ');
        str_builder_append(&out, styles.items[i]);
        str_builder_append_char(&out, '\n');
    }
    return str_builder_finish(&out);
}

void tui_play(Tui *ui, Screen *screen, int64_t until_ms, void (*draw)(Screen *screen, void *context), void *context)
{
    while (tui_next_frame_ms(ui) <= until_ms && ui->now_ms < until_ms) {
        int64_t next = tui_next_frame_ms(ui);
        tui_set_time(ui, next > ui->now_ms ? next : ui->now_ms + 1);
        draw(screen, context);
    }
}
