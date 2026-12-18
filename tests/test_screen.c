#include "mc/term/layout.h"
#include "mc/term/progress.h"

static const Rgb WHITE = { 255, 255, 255 };
static const Rgb BLACK = { 0, 0, 0 };

static String render_screen(Test *test, Screen *screen)
{
    StringBuilder out = str_builder_create(test->arena, 256);
    screen_render(screen, &out);
    return str_builder_finish(&out);
}

static String screen_row(Test *test, Screen *screen, int y);

static void draw_text(Screen *screen, const char *text)
{
    screen_paint(screen, (Rect) { 0, 0, screen_width(screen), screen_height(screen) }, BLACK);
    screen_text(screen, 0, 0, screen_width(screen), S(text), WHITE, 0);
}

static void screen_writes_only_what_changed(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_TRUE);
    screen_resize(screen, 4, 2);
    draw_text(screen, "ab");
    String first = render_screen(test, screen);
    check(test, str_contains(first, S("ab")) && str_contains(first, S("38;2;255;255;255")),
               "the first frame paints everything in true colour");
    draw_text(screen, "ac");
    String second = render_screen(test, screen);
    check(test, str_starts_with(second, S("\x1b[1;2H")) && str_ends_with(second, S("c")) &&
                         !str_contains(second, S("a")),
               "the next frame moves to the changed cell and writes it");
    draw_text(screen, "ac");
    check(test, render_screen(test, screen).len == 0, "an unchanged frame writes nothing");
    screen_destroy(screen);

    screen = screen_create(COLOR_DEPTH_256);
    screen_resize(screen, 2, 1);
    draw_text(screen, "x");
    check(test, str_contains(render_screen(test, screen), S("38;5;231")), "the 256-colour palette");
    screen_destroy(screen);
}

static void screen_keeps_wide_glyphs_whole(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_TRUE);
    screen_resize(screen, 3, 1);
    check(test, screen_text(screen, 0, 0, 3, S("界"), WHITE, 0) == 2, "a wide glyph takes two columns");
    check(test, screen_cell(screen, 1, 0)->glyph == 0, "the second column is its tail");
    screen_glyph(screen, 1, 0, 'x', WHITE, 0);
    check(test, screen_cell(screen, 0, 0)->glyph == ' ', "overwriting the tail blanks the head");
    check(test, screen_text(screen, 2, 0, 1, S("界"), WHITE, 0) == 0, "a wide glyph does not fit in one column");
    screen_destroy(screen);
}

#define ZWJ "\xE2\x80\x8D"
#define RING "\xCC\x8A"
#define FAMILY "👨" ZWJ "👩" ZWJ "👧"

static void screen_draws_joined_characters(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_NONE);
    screen_resize(screen, 10, 1);
    String text = S("bla" RING FAMILY "👋🏽🇳🇴x");
    check(test, screen_text(screen, 0, 0, 10, text, WHITE, 0) == 10, "a character takes its columns once");
    check_str(test, screen_row(test, screen, 0), text, "and keeps every code point");
    check(test, screen_cell(screen, 2, 0)->glyph == 'a' && screen_cell(screen, 3, 0)->glyph == U'👨' &&
                    screen_cell(screen, 4, 0)->glyph == 0,
          "its first is the cell's glyph");
    String first = render_screen(test, screen);
    check(test, str_contains(first, S("a" RING)) && str_contains(first, S(FAMILY)) && str_contains(first, S("🇳🇴")),
          "the terminal gets it whole");
    check(test, render_screen(test, screen).len == 0, "an unchanged frame writes nothing");
    screen_text(screen, 2, 0, 1, S("a\xCC\x81"), WHITE, 0);
    check_str(test, render_screen(test, screen), S("\x1b[1;3H\x1b[0m\x1b[1Xa\xCC\x81"), "another accent on the same letter shows");
    screen_cell(screen, 2, 0)->glyph = 'o';
    check_str(test, render_screen(test, screen), S("\x1b[1;3H\x1b[0m\x1b[1Xo"), "a glyph put in its cell replaces it");
    screen_glyph(screen, 4, 0, '|', WHITE, 0);
    check(test, screen_cell(screen, 3, 0)->glyph == ' ', "covering half of it blanks the rest");
    screen_destroy(screen);
}

// A terminal that does not join the family draws it over the four columns
// after its own two.
static void screen_restores_what_an_unjoined_character_covers(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_NONE);
    screen_resize(screen, 8, 1);
    screen_text(screen, 0, 0, 8, S("👨abcdef"), WHITE, 0);
    render_screen(test, screen);
    screen_text(screen, 0, 0, 2, S(FAMILY), WHITE, 0);
    check_str(test, render_screen(test, screen), S("\x1b[1;1H\x1b[0m\x1b[2X" FAMILY "\x1b[1;3Habcd"),
              "the cells it may cover are written again");
    screen_text(screen, 0, 0, 8, S("👨a" RING "bcdef"), WHITE, 0);
    render_screen(test, screen);
    screen_text(screen, 0, 0, 2, S(FAMILY), WHITE, 0);
    check(test, str_contains(render_screen(test, screen), S("\x1b[1;4Hbcd")), "also past an accent among them");
    screen_text(screen, 0, 0, 8, S("ab" FAMILY "cdef"), WHITE, 0);
    render_screen(test, screen);
    screen_text(screen, 4, 0, 4, S(" " FAMILY "g"), WHITE, 0);
    check_str(test, render_screen(test, screen), S("\x1b[1;5H\x1b[0m \x1b[2X\x1b[?7l" FAMILY "\x1b[?7h\x1b[1;8Hg"),
              "and at the right edge it does not wrap");
    screen_destroy(screen);
}

static void screen_keeps_characters_clean_and_bounded(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_NONE);
    screen_resize(screen, 4, 1);
    screen_text(screen, 0, 0, 4, (String){ "\x9B\xCC\x8A" "\r\n" "x", 6 }, WHITE, 0);
    check_str(test, screen_row(test, screen, 0), S("\xEF\xBF\xBD" RING "x  "), "a malformed byte does not reach the terminal");

    StringBuilder endless = str_builder_create(test->arena, 4096);
    str_builder_append_char(&endless, 'e');
    for (int i = 0; i < 1000; i++) {
        str_builder_append(&endless, S(RING));
    }
    screen_text(screen, 0, 0, 1, str_builder_finish(&endless), WHITE, 0);
    char bytes[UTF8_MAX_BYTES];
    String cut = screen_cell_text(screen, screen_cell(screen, 0, 0), bytes);
    check(test, cut.len < 100 && utf8_is_valid(cut), "a letter with endless marks is cut between them");

    // Frames of characters never seen before, more than a screen has ids for.
    for (uint32_t i = 0; i < 10000; i++) {
        char letter[UTF8_MAX_BYTES];
        String base = { letter, utf8_encode(0x4E00 + i, letter) };
        screen_text(screen, 0, 0, 2, str_concat(test->arena, base, S(RING)), WHITE, 0);
        if (i % 1000 == 999) {
            render_screen(test, screen);
        }
    }
    check_str(test, screen_row(test, screen, 0), S("\xE7\x94\x8F" RING "  "), "those no cell shows are forgotten");
    screen_destroy(screen);
}

static void screen_paint_keeps_wide_glyphs_whole(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_TRUE);
    screen_resize(screen, 6, 1);
    screen_text(screen, 0, 0, 6, S("界界界"), WHITE, 0);
    screen_paint(screen, (Rect){ 1, 0, 2, 1 }, BLACK);
    check(test, screen_cell(screen, 0, 0)->glyph == ' ', "covering a tail blanks its head");
    check(test, screen_cell(screen, 3, 0)->glyph == ' ', "covering a head blanks its tail");
    check(test, screen_cell(screen, 4, 0)->glyph == U'界', "a glyph beside the paint stays");
    screen_destroy(screen);
}

static void graphs_plot_in_braille(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_TRUE);
    screen_resize(screen, 1, 2);
    Gradient gradient = { BLACK, BLACK, WHITE };
    History history = { 0 };
    history_push(&history, 0.25f);
    history_push(&history, 1.0f);
    draw_graph(screen, (Rect) { 0, 0, 1, 2 }, &history, 1.0f, gradient, false);
    // The newest sample fills the right column, the one before it a quarter of the left.
    check(test, screen_cell(screen, 0, 1)->glyph == 0x2800 + (0xB8 | 0x44), "the bottom cell");
    check(test, screen_cell(screen, 0, 0)->glyph == 0x2800 + 0xB8, "the top cell");
    check(test, rgb_equal(screen_cell(screen, 0, 0)->fg, gradient_at(gradient, 0.75f)), "coloured by height");
    screen_paint(screen, (Rect) { 0, 0, 1, 2 }, BLACK);
    draw_graph(screen, (Rect) { 0, 0, 1, 2 }, &history, 4.0f, gradient, true);
    check(test, screen_cell(screen, 0, 0)->glyph == 0x2800 + (0x08 | 0x10 | 0x01), "a downward graph hangs");
    screen_destroy(screen);
}

static void panels_cut_titles_between_characters(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_NONE);
    screen_resize(screen, 16, 2);
    draw_panel(screen, (Rect){ 0, 0, 16, 2 }, (Panel){ .title = S(FAMILY), .info = S(FAMILY "x" FAMILY) });
    check_str(test, screen_row(test, screen, 0), S("╭┤ " FAMILY " ├─┤ " FAMILY " ├─╮"), "a joined emoji takes its two columns, or none");
    screen_destroy(screen);
}

static void panels_meters_and_sparklines_take_glyphs(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_TRUE);
    screen_resize(screen, 4, 3);
    draw_panel(screen, (Rect){ 0, 0, 4, 3 }, (Panel){ .border = WHITE, .glow = WHITE });
    check_str(test, screen_row(test, screen, 0), S("╭──╮"), "rounded by default");
    Panel ascii = { .border = WHITE, .glow = WHITE, .glyphs = { '-', '|', '+', '+', '+', '+', '[', ']' } };
    draw_panel(screen, (Rect){ 0, 0, 4, 3 }, ascii);
    check_str(test, screen_row(test, screen, 0), S("+--+"), "the top edge");
    check_str(test, screen_row(test, screen, 1), S("|  |"), "the sides");

    draw_meter(screen, 0, 1, 4, 0.5f, gradient_of(WHITE, WHITE), BLACK, (MeterGlyphs){ 0 });
    check_str(test, screen_row(test, screen, 1), S("■■■■"), "squares by default");
    draw_meter(screen, 0, 1, 4, 0.5f, gradient_of(WHITE, WHITE), BLACK, (MeterGlyphs){ '#', '-' });
    check_str(test, screen_row(test, screen, 1), S("##--"), "filled, then empty");

    History history = { 0 };
    history_push(&history, -1.0f);
    history_push(&history, 0.5f);
    history_push(&history, 1.0f);
    draw_sparkline(screen, 0, 2, 3, &history, 1.0f, gradient_of(WHITE, WHITE), BLACK, S(""));
    check_str(test, screen_row(test, screen, 2), S("▁▄█+"), "eighth blocks by default");
    draw_sparkline(screen, 0, 2, 3, &history, 1.0f, gradient_of(WHITE, WHITE), BLACK, S("_-^"));
    check_str(test, screen_row(test, screen, 2), S("_-^+"), "levels from the theme");
    screen_destroy(screen);
}

// Strings styled for the inline output draw into cells: a box from
// box_render keeps its colours and the backgrounds around it.
static void screen_draws_styled_text(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_TRUE);
    screen_resize(screen, 6, 1);
    screen_paint(screen, (Rect){ 0, 0, 6, 1 }, BLACK);
    Rgb red = rgb_hex(0xff0000);
    StringBuilder out = str_builder_create(test->arena, 64);
    style_append(&out, COLOR_DEPTH_TRUE, (Style){ .fg = red, .has_fg = true, .bold = true }, S("æ"));
    str_builder_append(&out, S("ø\x1b[44må"));
    check(test, screen_styled(screen, 0, 0, 6, str_builder_finish(&out), WHITE, 0) == 3, "three columns");
    Cell *ae = screen_cell(screen, 0, 0);
    Cell *oe = screen_cell(screen, 1, 0);
    Cell *aa = screen_cell(screen, 2, 0);
    check(test, ae->glyph == 0xe6 && rgb_equal(ae->fg, red) && ae->attrs == ATTR_BOLD, "styled");
    check(test, rgb_equal(oe->fg, WHITE) && oe->attrs == 0 && rgb_equal(oe->bg, BLACK), "reset to plain");
    check(test, rgb_equal(aa->bg, xterm_to_rgb(4)), "a 16-colour background");

    String box = box_render(test->arena, COLOR_DEPTH_TRUE, (Box){ .border = BORDER_ROUNDED }, S("ø"));
    StringList lines = str_split(test->arena, box, '\n');
    for (size_t row = 0; row < lines.count; row++) {
        screen_styled(screen, 0, 0, 6, lines.items[row], WHITE, 0);
    }
    check(test, screen_cell(screen, 0, 0)->glyph == 0x2570 && screen_cell(screen, 2, 0)->glyph == 0x256F,
               "a box's lines draw as cells");
    screen_destroy(screen);
}

static String screen_row(Test *test, Screen *screen, int y)
{
    StringBuilder out = str_builder_create(test->arena, 64);
    for (int x = 0; x < screen_width(screen); x++) {
        char bytes[UTF8_MAX_BYTES];
        str_builder_append(&out, screen_cell_text(screen, screen_cell(screen, x, y), bytes));
    }
    return str_builder_finish(&out);
}

static void screen_wraps_log_lines(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_TRUE);
    screen_resize(screen, 4, 3);
    screen_paint(screen, (Rect){ 0, 0, 4, 3 }, BLACK);
    String line = S("\x1b[31mabcdefg\x1b[0m界");
    check(test, wrapped_rows(line, 4) == 3, "the wide glyph goes to the next row whole");
    TextStyle style = { .fg = WHITE };
    check(test, screen_wrapped(screen, (Rect){ 0, 0, 4, 3 }, 0, line, style) == 3, "three rows drawn");
    check_str(test, screen_row(test, screen, 0), S("abcd"), "the first row");
    check_str(test, screen_row(test, screen, 1), S("efg "), "the rest of the text wraps");
    check_str(test, screen_row(test, screen, 2), S("界  "), "and the wide glyph that does not fit");
    check(test, rgb_equal(screen_cell(screen, 0, 1)->fg, xterm_to_rgb(1)), "colour carries over the wrap");

    screen_paint(screen, (Rect){ 0, 0, 4, 3 }, BLACK);
    check(test, screen_wrapped(screen, (Rect){ 0, 0, 4, 1 }, 1, line, style) == 1, "rows past rect stay out");
    check_str(test, screen_row(test, screen, 0), S("efg "), "skipped rows stay out");

    check(test, wrapped_rows(S("abc\x1b[1m" FAMILY), 4) == 2 && wrapped_rows(S("ab\x1b[1m" FAMILY), 4) == 1,
          "a joined emoji wraps whole");

    int row, column;
    wrapped_end(S("abcd"), 4, &row, &column);
    check(test, row == 1 && column == 0, "a full row puts the end on the next");
    wrapped_end(S("a\tb"), 20, &row, &column);
    check(test, row == 0 && column == 9, "a tab goes to the eighth column");
    screen_destroy(screen);
}

static void screen_wraps_with_the_theme_colours(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_TRUE);
    screen_resize(screen, 3, 1);
    screen_paint(screen, (Rect){ 0, 0, 3, 1 }, BLACK);
    Rgb ansi[16] = { 0 };
    ansi[2] = rgb_hex(0x00aa55);
    TextStyle style = { .fg = WHITE, .ansi = ansi };
    screen_wrapped(screen, (Rect){ 0, 0, 3, 1 }, 0, S("\x1b[32ma\x1b[7mb\x1b[0mc"), style);
    Cell *a = screen_cell(screen, 0, 0);
    Cell *b = screen_cell(screen, 1, 0);
    Cell *c = screen_cell(screen, 2, 0);
    check(test, rgb_equal(a->fg, ansi[2]), "a basic colour comes from the palette");
    check(test, rgb_equal(b->fg, BLACK) && rgb_equal(b->bg, ansi[2]), "reverse video swaps the colours");
    check(test, rgb_equal(c->fg, WHITE) && rgb_equal(c->bg, BLACK), "a reset ends it");
    screen_destroy(screen);
}

static void screen_keeps_the_terminal_colours(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_TRUE);
    screen_resize(screen, 3, 1);
    screen_paint_default(screen, (Rect){ 0, 0, 3, 1 }, BLACK);
    screen_text(screen, 0, 0, 1, S("a"), WHITE, ATTR_DEFAULT_FG | ATTR_BOLD);
    screen_text(screen, 1, 0, 1, S("b"), WHITE, 0);
    screen_styled(screen, 2, 0, 1, S("\x1b[41mc"), WHITE, 0);
    check_str(test, render_screen(test, screen),
                   S("\x1b[1;1H\x1b[0;1ma\x1b[0;38;2;255;255;255mb\x1b[0;38;2;255;255;255;48;2;205;0;0mc"),
                   "no colour where the terminal's own shows, and text keeps the background under it");
    check(test, screen_cell(screen, 1, 0)->attrs == ATTR_DEFAULT_BG, "the flag stays on the cell");
    screen_shade(screen, (Rect){ 0, 0, 1, 1 }, 0.5);
    check(test, rgb_equal(screen_cell(screen, 0, 0)->fg, rgb_scale(WHITE, 0.5)) &&
                         screen_cell(screen, 0, 0)->attrs == ATTR_BOLD,
               "shading darkens the stand-ins, which become the cell's colours");

    screen_paint(screen, (Rect){ 0, 0, 3, 1 }, BLACK);
    screen_styled(screen, 0, 0, 3, S("a\x1b[31mb\x1b[39mc"), WHITE, ATTR_DEFAULT_FG);
    check(test, screen_cell(screen, 0, 0)->attrs == ATTR_DEFAULT_FG &&
                         screen_cell(screen, 1, 0)->attrs == 0 && screen_cell(screen, 2, 0)->attrs == ATTR_DEFAULT_FG,
               "a colour from SGR replaces the terminal's, and 39 brings it back");
    screen_destroy(screen);
}

static void screen_fades_toward_a_colour(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_TRUE);
    screen_resize(screen, 2, 1);
    screen_paint(screen, (Rect){ 0, 0, 2, 1 }, BLACK);
    screen_text(screen, 0, 0, 2, S("ab"), WHITE, 0);
    screen_fade(screen, (Rect){ 1, 0, 1, 1 }, WHITE, 0.5);
    Cell *a = screen_cell(screen, 0, 0);
    Cell *b = screen_cell(screen, 1, 0);
    check(test, rgb_equal(a->bg, BLACK) && rgb_equal(a->fg, WHITE), "outside rect stays");
    check(test, rgb_equal(b->bg, rgb_mix_oklab(BLACK, WHITE, 0.5)) && rgb_equal(b->fg, WHITE),
               "inside, the colours move toward white");
    screen_destroy(screen);
}

static void screen_writes_hyperlinks(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_NONE);
    screen_resize(screen, 3, 1);
    screen_text(screen, 0, 0, 3, S("abc"), WHITE, 0);
    uint16_t link = screen_link(screen, S("https://example.com/"));
    check(test, link != 0 && screen_link(screen, S("https://example.com/")) == link, "one id per uri");
    check(test, screen_link(screen, S("https://x/\x1b]")) == 0 &&
                         screen_link(screen, S("https://x/\xc2\x9c\xc2\x9b" "2J")) == 0 && screen_link(screen, S("")) == 0,
               "no link with control bytes, C1 ones in UTF-8 too, or without a uri");
    screen_mark_link(screen, (Rect){ 0, 0, 1, 1 }, 999);
    screen_mark_link(screen, (Rect){ 1, 0, 2, 1 }, link);
    check_str(test, render_screen(test, screen),
                   S("\x1b[1;1H\x1b[0ma\x1b]8;;https://example.com/\x1b\\bc\x1b]8;;\x1b\\"),
                   "the link opens before its cells and closes after");
    screen_text(screen, 0, 0, 3, S("abc"), WHITE, 0);
    screen_mark_link(screen, (Rect){ 1, 0, 2, 1 }, link);
    check(test, render_screen(test, screen).len == 0, "an unchanged link writes nothing");
    screen_text(screen, 2, 0, 1, S("d"), WHITE, 0);
    check_str(test, render_screen(test, screen), S("\x1b[1;3H\x1b[0md"), "drawing over a cell takes it out");

    char uri[32];
    for (int i = 0; i < 600; i++) {
        snprintf(uri, sizeof uri, "https://example.com/%d", i);
        screen_mark_link(screen, (Rect){ 0, 0, 1, 1 }, screen_link(screen, S(uri)));
    }
    render_screen(test, screen);
    check(test, screen_link(screen, S(uri)) == 1 && screen_link(screen, S("https://example.com/0")) == 3,
               "links no cell shows are forgotten");
    screen_destroy(screen);
}

static void screen_wraps_hyperlinks(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_NONE);
    screen_resize(screen, 3, 2);
    screen_wrapped(screen, (Rect){ 0, 0, 3, 2 }, 0,
                   S("a\x1b]8;id=1;https://example.com/\x1b\\bc\x1b[0md\x1b]8;;\x07" "e"),
                   (TextStyle){ .fg = WHITE });
    uint16_t link = screen_link(screen, S("https://example.com/"));
    check(test, screen_cell(screen, 0, 0)->link == 0 && screen_cell(screen, 1, 0)->link == link &&
                    screen_cell(screen, 2, 0)->link == link,
          "the characters after a link's start are part of it");
    check(test, screen_cell(screen, 0, 1)->link == link, "a reset keeps the link, and it wraps along");
    check(test, screen_cell(screen, 1, 1)->link == 0, "a link to nothing ends it");
    check_str(test, screen_row(test, screen, 1), S("de "), "the escapes take no columns");
    screen_destroy(screen);
}

static void rects_hold_their_cells(Test *test)
{
    Rect rect = { 2, 3, 4, 5 };
    Rect inner = rect_inner(rect);
    check(test, inner.x == 3 && inner.y == 4 && inner.width == 2 && inner.height == 3, "inside the border");
    check(test, rect_contains(rect, 2, 3) && rect_contains(rect, 5, 7), "the corners are in");
    check(test, !rect_contains(rect, 6, 3) && !rect_contains(rect, 2, 8), "the far edges are out");
}
