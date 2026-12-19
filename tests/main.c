// libtui's tests, one translation unit: the harness and helpers are here and
// each test_*.c holds one step's cases. Every case builds its own UI.

#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "mc/core/arena.h"
#include "mc/platform/platform.h"
#include "mc/platform/pty.h"
#include "mc/term/ansi.h"
#include "mc/term/reply.h"
#include "mc/term/layout.h"
#include "mc/term/progress.h"
#include "tui/screen.h"
#include "mc/text/path.h"
#include "mc/text/str.h"
#include "mc/text/utf8.h"
#include "tui/canvas.h"
#include "tui/dialog.h"
#include "tui/draw.h"
#include "tui/element.h"
#include "tui/field.h"
#include "tui/focus.h"
#include "tui/headless.h"
#include "tui/hints.h"
#include "tui/image.h"
#include "tui/input.h"
#include "tui/keys.h"
#include "tui/layout.h"
#include "tui/list.h"
#include "tui/log.h"
#include "tui/paint.h"
#include "tui/theme.h"
#include "tui/scroll.h"
#include "tui/session.h"
#include "tui/text.h"
#include "tui/toast.h"
#include "tui/tui.h"

typedef struct {
    const char *name;
    Arena *arena;
    const char *program; // this binary, which a test may run as a child
    unsigned checks;
    unsigned failures;
} Test;

static void check(Test *test, bool ok, const char *what)
{
    test->checks++;
    if (!ok) {
        test->failures++;
        printf("  FAIL %s: %s\n", test->name, what);
    }
}

static void check_str(Test *test, String actual, String expected, const char *what)
{
    if (!str_equal(actual, expected)) {
        printf("  got \"%.*s\", want \"%.*s\"\n", (int)actual.len, actual.data, (int)expected.len, expected.data);
    }
    check(test, str_equal(actual, expected), what);
}

static void check_rect(Test *test, Rect actual, Rect expected, const char *what)
{
    bool ok = actual.x == expected.x && actual.y == expected.y && actual.width == expected.width &&
              actual.height == expected.height;
    if (!ok) {
        printf("  got (%d, %d, %d, %d), want (%d, %d, %d, %d)\n", actual.x, actual.y, actual.width, actual.height,
               expected.x, expected.y, expected.width, expected.height);
    }
    check(test, ok, what);
}

// Fixture is a UI on a screen without colours, with its own arenas.
typedef struct {
    Arena *arena;
    Arena *scratch;
    Tui *ui;
    Element root;
    Screen *screen;
} Fixture;

static Fixture fixture_in(int width, int height, ColorDepth depth)
{
    Fixture f = { .arena = arena_create(0), .scratch = arena_create(0) };
    f.ui = tui_create(f.arena, depth);
    f.root = tui_root(f.ui);
    f.screen = screen_create(depth);
    screen_resize(f.screen, width, height);
    return f;
}

static Fixture fixture_start(int width, int height)
{
    return fixture_in(width, height, COLOR_DEPTH_NONE);
}

static void fixture_end(Fixture *f)
{
    screen_destroy(f->screen);
    arena_destroy(f->scratch);
    arena_destroy(f->arena);
}

static bool frame(Fixture *f)
{
    return tui_frame(f->ui, f->scratch, f->screen);
}

static Element add(Test *test, Element parent, ElementSpec spec)
{
    Element element = element_create(parent.owner, spec);
    check(test, element_add(parent, element, nullptr) == ERR_OK, "add an element");
    return element;
}

// row_text is row y of the screen in UTF-8, the right halves of wide glyphs left out.
static String row_text(Fixture *f, int y)
{
    StringBuilder builder = str_builder_create(f->scratch, 256);
    for (int x = 0; x < screen_width(f->screen); x++) {
        char bytes[UTF8_MAX_BYTES];
        str_builder_append(&builder, screen_cell_text(f->screen, screen_cell(f->screen, x, y), bytes));
    }
    return str_builder_finish(&builder);
}

static uint32_t glyph_at(Fixture *f, int x, int y)
{
    return screen_cell(f->screen, x, y)->glyph;
}

// halves_are_whole reports whether every right half on the screen follows a wide glyph.
static bool halves_are_whole(Fixture *f)
{
    for (int y = 0; y < screen_height(f->screen); y++) {
        for (int x = 0; x < screen_width(f->screen); x++) {
            if (glyph_at(f, x, y) == 0 && (x == 0 || utf8_codepoint_width(glyph_at(f, x - 1, y)) != 2)) {
                return false;
            }
        }
    }
    return true;
}

static const Rgb TUI_TEST_INK = { 0xff, 0xff, 0xff };

static Event click_at(int x, int y)
{
    return (Event){ .key = KEY_MOUSE, .mouse = MOUSE_PRESS, .x = x, .y = y };
}

static Event key_of(Key key)
{
    return (Event){ .key = key };
}

static Event char_of(uint32_t codepoint)
{
    return (Event){ .key = KEY_CHAR, .codepoint = codepoint, .base = codepoint };
}

// Hits records the pointer events an element's callback receives.
typedef struct {
    Element target;
    int x;
    int y;
    unsigned count;
} Hits;

static bool record_hit(Element self, const Event *event, void *state)
{
    if (event->key != KEY_MOUSE) {
        return false;
    }
    Hits *hits = state;
    *hits = (Hits){ self, event->x, event->y, hits->count + 1 };
    return true;
}

// Workspace is the demo's tree without its samples, meter and help.
typedef struct {
    Element workspace;
    Element samples;
    Element preview;
    Element card_a;
    Element card_b;
    Element status;
} Workspace;

static Workspace workspace_build(Test *test, Fixture *f, Hits *hits)
{
    Workspace w = { 0 };
    w.workspace = add(test, f->root, (ElementSpec){ .flow = FLOW_ROW });
    w.samples = add(test, w.workspace,
                    (ElementSpec){ .width = tui_cells(22), .border = BORDER_NORMAL, .scroller = true, .focusable = true });
    w.preview = add(test, w.workspace, (ElementSpec){ .border = BORDER_NORMAL });
    ElementOps ops = { .event = record_hit };
    w.card_a = add(test, w.preview,
                   (ElementSpec){ .position = TUI_ABSOLUTE, .x = 2, .y = 1, .width = tui_cells(22),
                                  .height = tui_cells(7), .border = BORDER_NORMAL, .opaque = true, .focusable = true,
                                  .ops = ops, .state = hits });
    w.card_b = add(test, w.preview,
                   (ElementSpec){ .position = TUI_ABSOLUTE, .x = 14, .y = 4, .width = tui_cells(22),
                                  .height = tui_cells(7), .z = 1, .border = BORDER_NORMAL, .opaque = true,
                                  .focusable = true, .ops = ops, .state = hits });
    w.status = add(test, f->root, (ElementSpec){ .height = tui_fit(), .text = S("status") });
    return w;
}

#include "test_tree.c"
#include "test_layout.c"
#include "test_paint.c"
#include "test_input.c"
#include "test_screen.c"
#include "test_widgets.c"
#include "test_theme.c"
#include "test_session.c"
#include "test_headless.c"
#include "test_image.c"
#include "test_keys.c"
#include "test_scroll.c"
#include "test_text.c"

typedef struct {
    const char *name;
    void (*run)(Test *test);
} TestCase;

static const TestCase CASES[] = {
    { "reparent a live subtree", test_reparent_subtree },
    { "adding to the current parent does nothing", test_add_to_current_parent },
    { "a cycle changes neither parent", test_cycle_rejected },
    { "the root and other UIs' elements are rejected", test_root_and_other_ui_rejected },
    { "destroying a subtree frees every slot", test_destroy_frees_slots },
    { "a reused slot rejects the old handle", test_reused_slot },
    { "the worked example at 80 x 24", test_worked_example },
    { "odd fill splits favour earlier siblings", test_odd_fill_split },
    { "fill gets 0 without space", test_fill_without_space },
    { "absolute children take no space", test_absolute_takes_no_space },
    { "set a fixed frame", test_set_frame },
    { "move and resize inside a scroller", test_set_frame_scrolled },
    { "nested clips", test_nested_clips },
    { "scroll is clamped after a resize", test_scroll_clamped_after_resize },
    { "the later sibling is on top at equal z", test_equal_z_later_on_top },
    { "z stays inside its stacking context", test_z_inside_context },
    { "removing an overlay reveals the card", test_overlay_removal },
    { "a scrolled list invents no border", test_scrolled_list_border },
    { "a scroller shows a thumb while its content overflows", test_scroller_thumb },
    { "text and wide glyphs at overlay edges", test_text_at_overlay_edges },
    { "an identical render writes nothing", test_identical_render },
    { "the backdrop dims without colours", test_backdrop_dims },
    { "a paint callback draws on the screen in its own coordinates", test_screen_in_a_paint_callback },
    { "a paint that animates asks for frames while it shows", test_animation_asks_for_frames },
    { "elements draw in the theme", test_theme_colours },
    { "an element's border words and colours change", test_border_words },
    { "focus without a colour is a heavy border", test_heavy_focus },
    { "the backdrop shades in colour", test_backdrop_shades },
    { "clicks follow z", test_clicks_follow_z },
    { "z leaves focus and Tab order", test_z_leaves_focus },
    { "a modal holds input and restores focus", test_modal },
    { "focus is repaired", test_focus_repair },
    { "keys bubble along a fixed path", test_key_bubbling },
    { "the wheel scrolls the nearest scroller", test_wheel_scrolls },
    { "a batch of changes paints once", test_batch_paints_once },
    { "reparenting keeps memory bounded", test_reparenting_memory },
    { "the screen writes only what changed", screen_writes_only_what_changed },
    { "the screen keeps wide glyphs whole", screen_keeps_wide_glyphs_whole },
    { "the screen draws joined characters", screen_draws_joined_characters },
    { "the screen restores what an unjoined character covers", screen_restores_what_an_unjoined_character_covers },
    { "the screen keeps characters clean and bounded", screen_keeps_characters_clean_and_bounded },
    { "painting keeps wide glyphs at its edges whole", screen_paint_keeps_wide_glyphs_whole },
    { "graphs plot in braille", graphs_plot_in_braille },
    { "panels cut titles between characters", panels_cut_titles_between_characters },
    { "panels, meters and sparklines take glyphs", panels_meters_and_sparklines_take_glyphs },
    { "the screen draws styled text", screen_draws_styled_text },
    { "the screen wraps log lines", screen_wraps_log_lines },
    { "the screen wraps with the theme colours", screen_wraps_with_the_theme_colours },
    { "the screen keeps the terminal colours", screen_keeps_the_terminal_colours },
    { "the screen fades toward a colour", screen_fades_toward_a_colour },
    { "the screen writes hyperlinks", screen_writes_hyperlinks },
    { "the screen wraps hyperlinks", screen_wraps_hyperlinks },
    { "rects hold their cells", rects_hold_their_cells },
    { "a list moves its selection with keys and keeps it in view", test_list_keys },
    { "a list takes clicks and the wheel", test_list_pointer },
    { "a list keeps a margin, wraps and turns whole pages when asked", test_list_options },
    { "a list shows rows of different heights", test_list_heights },
    { "a list scrolls through a row taller than itself", test_list_tall_rows },
    { "a list's rows can sit at its bottom, in wrapped styled text", test_list_from_bottom },
    { "a list can scroll a line at a time instead of selecting", test_list_scrolls },
    { "a list of no rows or one stays put", test_list_of_none_and_one },
    { "a plain list draws only its rows and takes the keys it is given", test_list_plain },
    { "hints that do not fit are left out from the end", test_hints_drop_from_the_end },
    { "a dialog shades the screen, takes focus and leaves on Escape", test_dialog },
    { "a toast fades in, shows and leaves with time", test_toast },
    { "a field takes typing, pastes and Backspace", test_field },
    { "a field keeps joined characters whole", test_field_keeps_characters_whole },
    { "a log view follows, holds and follows again", test_log_follows_and_holds },
    { "a log view filters, marks and finds the search", test_log_search },
    { "a log view shows a placeholder and a cursor", test_log_placeholder_and_cursor },
    { "a log view shows terminal colours in the theme's", test_log_ansi_in_the_theme },
    { "a snapshot shows glyphs and styles as text", test_snapshot },
    { "elements ask for a frame at a time, and playing draws them", test_frames_at_a_time },
    { "the colour depth changes", test_depth_changes },
    { "bindable keys read back as they are spelled", test_key_chords_read_back },
    { "a key triggers its action, and one bound twice is found", test_key_actions },
    { "keys have names for scripts", test_key_event_names },
    { "text is edited at its cursor and leaves no copy", test_text_edits },
    { "a paste goes in clean, and whole or not at all", test_text_pastes },
    { "text takes readline's keys", test_text_keys },
    { "the cursor never stops inside a character", test_text_keeps_characters_whole },
    { "text wraps, and the cursor moves between its rows", test_text_wraps },
    { "a scrolled view follows its end or holds its place", test_scroll_follows_and_holds },
    { "a held view keeps its place as entries rewrap and go", test_scroll_keeps_its_place },
    { "a view holds far down a tall entry", test_scroll_holds_in_a_tall_entry },
    { "a picture keeps its shape in cells", test_image_cells },
    { "kitty gets a picture once and shows what is not covered", test_image_kitty },
    { "pixels are sent again for each frame", test_image_frames },
    { "a picture can be under the text", test_image_under_text },
    { "iTerm2 shows whole pictures and text erases them", test_image_iterm2 },
    { "every theme reads back from a theme file", test_themes_read_back },
    { "a theme file needs every colour", test_theme_file_needs_every_colour },
    { "a followed theme file is read again when it changes", test_theme_file_reloads_when_changed },
    { "a session restores the terminal however it ends", test_session_restores_the_terminal },
    { "a session gives back the caller's signal mask", test_session_gives_back_the_signal_mask },
    { "a session leaves Ctrl-C and Ctrl-Z to the app first", test_session_leaves_ctrl_c_and_z_to_the_app },
    { "a session ticks and wakes within its frame cap", test_session_ticks_and_wakes_within_its_frame_cap },
    { "a session repaints after a resize and back", test_session_repaints_after_a_resize_and_back },
    { "a session animates at its own rate and answers input at its cap", test_session_animates_at_its_own_rate },
    { "a session draws at the tree's colour depth", test_session_draws_at_the_trees_depth },
    { "a session runs again on the same tree", test_session_runs_again_on_the_same_tree },
    { "a session hears the terminal's answers and wakes when asked", test_session_asks_the_terminal },
    { "a session lends the terminal and discards input", test_session_lends_the_terminal },
};

int main(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "session") == 0) {
        return session_child(argc == 3 ? argv[2] : "");
    }
    unsigned checks = 0;
    unsigned failed = 0;
    for (size_t i = 0; i < countof(CASES); i++) {
        Test test = { .name = CASES[i].name, .arena = arena_create(0), .program = argv[0] };
        CASES[i].run(&test);
        arena_destroy(test.arena);
        checks += test.checks;
        failed += test.failures > 0 ? 1 : 0;
    }
    printf("%zu cases, %u checks, %u failed\n", countof(CASES), checks, failed);
    return failed == 0 ? 0 : 1;
}
