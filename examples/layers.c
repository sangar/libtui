// layers is libtui's acceptance demo: a list of readings beside two
// overlapping cards, a meter that moves between them, a log of the readings
// selected and a modal help.
//
//     layers                           run in the terminal
//     layers --theme FILE              run in the theme file at FILE, read again when it changes
//     layers --snapshot WxH [event…]   print the screen after the events
//     layers --fail-after FRAMES       fail after writing FRAMES frames
//
// It uses libtui's public API and libmc only. The host loop owns the
// terminal, so libtui could equally run inside another program's loop.

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mc/core/arena.h"
#include "mc/platform/platform.h"
#include "mc/platform/terminal.h"
#include "mc/term/ansi.h"
#include "mc/term/history.h"
#include "mc/term/input.h"
#include "mc/term/style.h"
#include "mc/text/str.h"
#include "mc/text/utf8.h"
#include "tui/canvas.h"
#include "tui/dialog.h"
#include "tui/draw.h"
#include "tui/element.h"
#include "tui/field.h"
#include "tui/hints.h"
#include "tui/input.h"
#include "tui/layout.h"
#include "tui/list.h"
#include "tui/log.h"
#include "tui/screen.h"
#include "tui/theme.h"
#include "tui/toast.h"
#include "tui/tui.h"

enum { SAMPLE_COUNT = 40, LABEL_BYTES = 40, MIN_WIDTH = 60, MIN_HEIGHT = 15, FRAME_MS = 16, THEME_CHECK_MS = 1000 };

// The terminal modes the demo turns on: the alternate screen, a hidden
// cursor and mouse reports. MODES_OFF turns them off again.
static const char MODES_ON[] = ANSI_ALT_SCREEN_ON ANSI_CURSOR_HIDE ANSI_MOUSE_ON;
static const char MODES_OFF[] = ANSI_MOUSE_OFF ANSI_CURSOR_SHOW ANSI_ALT_SCREEN_OFF;

static const char USAGE[] = "usage: layers [--theme FILE | --snapshot WxH [event...] | --fail-after FRAMES]\n"
                            "events: key:<k> with k one character or up, down, tab, backtab, enter, esc;\n"
                            "        click:<x>,<y> from zero; resize:<w>x<h>\n";

// HINT_TEXT is each hint's key and label.
static const char *const HINT_TEXT[][2] = {
    { "↑↓", "select" }, { "/", "go to" }, { "tab", "focus" }, { "z", "raise" },
    { "m", "meter" },   { "?", "help" },  { "q", "quit" },  { "t", "theme" },
};

static const char *const HELP_LINES[] = {
    "↑ ↓ or j k     move the selection",
    "Tab Shift-Tab  move focus",
    "/              go to a sample by number",
    "z              raise card A above B",
    "m              move the meter",
    "t              next theme",
    "Enter or Esc   close this help",
    "q or Ctrl-C    quit, Ctrl-Z suspend",
};

// Readings is the meter's state: the selected reading, the highest seen and
// every one selected.
typedef struct {
    int value;
    int peak;
    History history;
} Readings;

typedef struct {
    Arena *scratch;
    Tui *ui;
    TuiTheme theme;
    size_t theme_index;     // the theme t shows next is the one after it
    TuiThemeFile followed;  // a theme file read again when it changes; no path when none
    Readings readings;
    TuiHint hints_text[countof(HINT_TEXT)];
    Element samples;
    char picked[16]; // the samples' info: which is selected
    Element card_a;
    Element card_b;
    Element meter;
    Element help;
    Element toast;
    Element hints;
    Element finder; // "go to" and its field, in place of the hints
    Element field;
    LogBuffer *log;
    TuiLogPosition position;
    Element log_view;
} Demo;

typedef enum { ACTION_NONE, ACTION_QUIT, ACTION_SUSPEND } Action;

static int reading_of(int sample)
{
    return (sample * 37 + 11) % 100;
}

// ---- the meter, a custom element ----

static TuiSize meter_measure(const void *state)
{
    return (TuiSize){ 20, 5 };
}

// meter_paint draws the reading, a meter of it, a graph of the readings
// selected and the peak.
static void meter_paint(Canvas *canvas, const void *state)
{
    const Demo *demo = state;
    const Readings *readings = &demo->readings;
    const TuiTheme *theme = &demo->theme;
    Gradient levels = tui_theme_levels(theme);
    TuiSize size = canvas_size(canvas);
    Screen *screen = canvas_screen(canvas);
    char line[32];
    snprintf(line, sizeof line, "reading %3d", readings->value);
    canvas_text(canvas, 0, 0, S(line), theme->text, ATTR_BOLD);
    draw_meter(screen, 0, 1, size.width, (float)readings->value / 100.0f, levels, theme->faint,
               (MeterGlyphs){ .empty = U'·' });
    draw_graph(screen, (Rect){ 0, 2, size.width, 2 }, &readings->history, 100.0f, levels, false);
    snprintf(line, sizeof line, "peak    %3d", readings->peak);
    canvas_text(canvas, 0, 4, S(line), theme->muted, 0);
}

// ---- behaviour ----

// sample_paint paints one sample of the list: its name and reading.
static void sample_paint(Canvas *canvas, size_t row, bool selected, const void *state)
{
    char line[LABEL_BYTES];
    snprintf(line, sizeof line, "prøve %02zu  %3d", row + 1, reading_of((int)row));
    const Demo *demo = state;
    canvas_text(canvas, 2, 0, S(line), selected ? demo->theme.text : demo->theme.muted, selected ? ATTR_BOLD : 0);
}

// show_position puts the selected sample's number on the samples' border.
static void show_position(Demo *demo, size_t row)
{
    snprintf(demo->picked, sizeof demo->picked, "%zu", row + 1);
    element_set_info(demo->samples, S(demo->picked), tui_rgb(demo->theme.highlight));
}

// outline_meter colours the border of the card that holds the meter.
static void outline_meter(Demo *demo)
{
    bool in_a = element_equal(element_parent(demo->meter), demo->card_a);
    element_set_border_color(demo->card_a, in_a ? tui_rgb(demo->theme.highlight) : (TuiColor){ 0 });
    element_set_border_color(demo->card_b, in_a ? (TuiColor){ 0 } : tui_rgb(demo->theme.highlight));
}

// show_theme draws the demo in theme, with the colours it set itself.
static void show_theme(Demo *demo, const TuiTheme *theme)
{
    demo->theme = *theme;
    tui_set_theme(demo->ui, &demo->theme);
    show_position(demo, tui_list_selected(demo->samples));
    outline_meter(demo);
}

static void next_theme(Demo *demo)
{
    demo->theme_index = (demo->theme_index + 1) % tui_theme_count();
    show_theme(demo, tui_theme_at(demo->theme_index));
    tui_toast_show(demo->toast, S(tui_theme_name(demo->theme_index)));
}

// follow_theme reads the followed theme file again when it has changed.
static void follow_theme(Demo *demo)
{
    if (demo->followed.path.len == 0) {
        return;
    }
    TuiTheme theme;
    bool reloaded;
    Err err = { 0 };
    ArenaMark mark = arena_mark(demo->scratch);
    if (tui_theme_file_reload(demo->scratch, &demo->followed, &theme, &reloaded, nullptr, &err) != ERR_OK) {
        tui_toast_show(demo->toast, S(err.msg));
    } else if (reloaded) {
        show_theme(demo, &theme);
    }
    arena_release(mark);
}

static void sample_changed(Element list, size_t row, void *state)
{
    Demo *demo = state;
    show_position(demo, row);
    char line[80];
    snprintf(line, sizeof line, "\x1b[36mprøve %02zu\x1b[0m reads %d\n", row + 1, reading_of((int)row));
    logbuf_write(demo->log, S(line));
    element_invalidate(demo->log_view, WORK_PAINT);
    demo->readings.value = reading_of((int)row);
    demo->readings.peak = demo->readings.value > demo->readings.peak ? demo->readings.value : demo->readings.peak;
    history_push(&demo->readings.history, (float)demo->readings.value);
    element_invalidate(demo->meter, WORK_PAINT);
}

static bool is_char(const Event *event, uint32_t codepoint)
{
    return event->key == KEY_CHAR && !event->ctrl && !event->alt && event->codepoint == codepoint;
}

// show_finder swaps the hints for the finder, or back, moving focus along.
static void show_finder(Demo *demo, bool shown)
{
    element_set_hidden(demo->hints, shown);
    element_set_hidden(demo->finder, !shown);
    tui_field_set_text(demo->field, S(""));
    tui_log_search(demo->log_view, S(""), false);
    Error focused = element_focus(shown ? demo->field : demo->samples, nullptr);
    assert(focused == ERR_OK);
}

// finder_changed marks what is typed in the log.
static void finder_changed(Element field, String text, void *state)
{
    Demo *demo = state;
    tui_log_search(demo->log_view, text, false);
}

// finder_event goes to the sample typed on Enter, and closes the finder on
// Enter or Escape.
static bool finder_event(Element self, const Event *event, void *state)
{
    Demo *demo = state;
    if (event->key != KEY_ENTER && event->key != KEY_ESCAPE) {
        return false;
    }
    char number[8] = { 0 };
    String text = tui_field_text(demo->field);
    memcpy(number, text.data, text.len < sizeof number - 1 ? text.len : sizeof number - 1);
    long sample = strtol(number, nullptr, 10);
    if (event->key == KEY_ENTER && sample >= 1 && sample <= SAMPLE_COUNT) {
        tui_list_select(demo->samples, (size_t)sample - 1);
        sample_changed(demo->samples, (size_t)sample - 1, demo);
    }
    show_finder(demo, false);
    return true;
}

static bool workspace_event(Element self, const Event *event, void *state)
{
    Demo *demo = state;
    if (is_char(event, 'z')) {
        bool raise = element_z(demo->card_a) != 2;
        element_set_z(demo->card_a, raise ? 2 : 0);
        tui_toast_show(demo->toast, S(raise ? "card A on top" : "card B on top"));
        return true;
    }
    if (is_char(event, 'm')) {
        bool to_b = element_equal(element_parent(demo->meter), demo->card_a);
        tui_toast_show(demo->toast, S(to_b ? "meter moved to card B" : "meter moved to card A"));
        Error moved = element_add(to_b ? demo->card_b : demo->card_a, demo->meter, nullptr);
        outline_meter(demo);
        return moved == ERR_OK;
    }
    if (is_char(event, 't')) {
        next_theme(demo);
        return true;
    }
    if (is_char(event, '?')) {
        return tui_present(demo->help, nullptr) == ERR_OK;
    }
    if (is_char(event, '/')) {
        show_finder(demo, true);
        return true;
    }
    return false;
}

static bool help_event(Element dialog, const Event *event, void *state)
{
    if (event->key == KEY_ENTER) {
        tui_dismiss(dialog.owner);
        return true;
    }
    return false;
}

static bool close_event(Element self, const Event *event, void *state)
{
    if (event->key == KEY_MOUSE && event->mouse == MOUSE_PRESS) {
        tui_dismiss(self.owner);
        return true;
    }
    return false;
}

static Action handle_event(Demo *demo, const Event *event)
{
    if (event->key == KEY_CHAR && event->ctrl && event->codepoint == 'c') {
        return ACTION_QUIT;
    }
    if (event->key == KEY_CHAR && event->ctrl && event->codepoint == 'z') {
        return ACTION_SUSPEND;
    }
    if (is_char(event, 'q')) {
        return ACTION_QUIT;
    }
    tui_dispatch(demo->ui, demo->scratch, event);
    return ACTION_NONE;
}

// ---- the tree ----

static Element attach(Element parent, ElementSpec spec)
{
    Element element = element_create(parent.owner, spec);
    Error result = element_add(parent, element, nullptr);
    assert(result == ERR_OK);
    return element;
}

static Element add_card(Element preview, int x, int y, int z, const char *title)
{
    return attach(preview, (ElementSpec){ .position = TUI_ABSOLUTE, .x = x, .y = y, .z = z, .width = tui_cells(22),
                                          .height = tui_cells(7), .border = BORDER_ROUNDED, .title = S(title),
                                          .opaque = true, .focusable = true });
}

static Demo *demo_create(Arena *arena, ColorDepth depth)
{
    Demo *demo = arena_push(arena, sizeof *demo);
    demo->scratch = arena_create(0);
    demo->ui = tui_create(arena, depth);
    demo->theme = *tui_theme_at(0);
    tui_set_theme(demo->ui, &demo->theme);
    demo->readings = (Readings){ .value = reading_of(0), .peak = reading_of(0) };
    history_push(&demo->readings.history, (float)reading_of(0));
    Element root = tui_root(demo->ui);

    Element workspace = attach(root, (ElementSpec){ .flow = FLOW_ROW, .ops = { .event = workspace_event },
                                                    .state = demo });
    demo->samples = tui_list_create(demo->ui,
                                    (ElementSpec){ .width = tui_cells(22), .border = BORDER_ROUNDED,
                                                   .title = S("samples") },
                                    (TuiListSpec){ .count = SAMPLE_COUNT, .paint_row = sample_paint,
                                                   .changed = sample_changed, .state = demo });
    Error added = element_add(workspace, demo->samples, nullptr);
    assert(added == ERR_OK);
    demo->toast = tui_toast_create(demo->ui);
    added = element_add(workspace, demo->toast, nullptr);
    assert(added == ERR_OK);
    Element right = attach(workspace, (ElementSpec){ 0 });
    Element preview = attach(right, (ElementSpec){ .border = BORDER_ROUNDED, .title = S("preview"),
                                                   .info = S("z raise · m move") });
    demo->log = logbuf_create(1000, 1 << 20);
    logbuf_write(demo->log, S("\x1b[1mreadings\x1b[0m as they are selected\n"));
    demo->log_view = tui_log_create(demo->ui, (ElementSpec){ .height = tui_cells(8), .border = BORDER_ROUNDED,
                                                             .title = S("log") });
    tui_log_show(demo->log_view, demo->log, &demo->position);
    added = element_add(right, demo->log_view, nullptr);
    assert(added == ERR_OK);
    demo->card_a = add_card(preview, 2, 1, 0, "Card A");
    demo->card_b = add_card(preview, 14, 4, 1, "Card B");
    demo->meter = attach(demo->card_a, (ElementSpec){
        .width = tui_fill(), .height = tui_fit(),
        .ops = { .measure = meter_measure, .paint = meter_paint },
        .state = demo, .pass_through = true,
    });
    show_position(demo, 0);
    outline_meter(demo);

    for (size_t i = 0; i < countof(HINT_TEXT); i++) {
        demo->hints_text[i] = (TuiHint){ S(HINT_TEXT[i][0]), S(HINT_TEXT[i][1]) };
    }
    Element footer = attach(root, (ElementSpec){ .height = tui_fit() });
    demo->hints = tui_hints_create(demo->ui, (ElementSpec){ .height = tui_fit() }, demo->hints_text,
                                   countof(demo->hints_text));
    added = element_add(footer, demo->hints, nullptr);
    assert(added == ERR_OK);
    demo->finder = attach(footer, (ElementSpec){ .flow = FLOW_ROW, .height = tui_fit(), .hidden = true,
                                                 .ops = { .event = finder_event }, .state = demo });
    attach(demo->finder, (ElementSpec){ .width = tui_fit(), .height = tui_fit(), .text = S("go to sample ") });
    demo->field = tui_field_create(demo->ui, (ElementSpec){ .height = tui_fit() }, (TuiFieldSpec){ .capacity = 4, .changed = finder_changed, .state = demo });
    added = element_add(demo->finder, demo->field, nullptr);
    assert(added == ERR_OK);

    demo->help = tui_dialog_create(demo->ui, (TuiDialogSpec){ .title = S("help"), .width = tui_fit(),
                                                              .height = tui_fit(), .event = help_event });
    added = element_add(root, demo->help, nullptr);
    assert(added == ERR_OK);
    Element dialog = tui_dialog_panel(demo->help);
    for (size_t i = 0; i < countof(HELP_LINES); i++) {
        attach(dialog, (ElementSpec){ .height = tui_fit(), .text = S(HELP_LINES[i]) });
    }
    attach(dialog, (ElementSpec){ .width = tui_fit(), .height = tui_fit(), .border = BORDER_NORMAL,
                                  .focusable = true, .text = S("Close"), .ops = { .event = close_event } });
    return demo;
}

// draw brings screen up to date: the tree, or below the minimum size only
// the sizes needed and given.
static void draw(Demo *demo, Screen *screen)
{
    int width = screen_width(screen);
    int height = screen_height(screen);
    if (width >= MIN_WIDTH && height >= MIN_HEIGHT) {
        tui_frame(demo->ui, demo->scratch, screen);
        return;
    }
    char lines[3][48];
    snprintf(lines[0], sizeof lines[0], "Terminal too small");
    snprintf(lines[1], sizeof lines[1], "need %d x %d", MIN_WIDTH, MIN_HEIGHT);
    snprintf(lines[2], sizeof lines[2], "have %d x %d", width, height);
    screen_paint_default(screen, (Rect){ 0, 0, width, height }, (Rgb){ 0 });
    for (int i = 0; i < 3; i++) {
        int x = (width - (int)strlen(lines[i])) / 2;
        screen_text(screen, x > 0 ? x : 0, height / 2 - 1 + i, width, S(lines[i]), (Rgb){ 0xd0, 0xd0, 0xd0 },
                    ATTR_DEFAULT_FG);
    }
    // The tree must repaint the whole screen once it fits again.
    element_invalidate(tui_root(demo->ui), WORK_PAINT);
}

// resize_screen resizes screen only when the size changes, since resizing
// discards the picture.
static void resize_screen(Screen *screen, int width, int height)
{
    if (width != screen_width(screen) || height != screen_height(screen)) {
        screen_resize(screen, width, height);
    }
}

// ---- snapshots ----

static bool parse_size(const char *text, char separator, int *width, int *height)
{
    char *end;
    long w = strtol(text, &end, 10);
    if (*end != separator) {
        return false;
    }
    long h = strtol(end + 1, &end, 10);
    *width = (int)w;
    *height = (int)h;
    return *end == '\0' && w > 0 && h > 0 && w <= 1000 && h <= 1000;
}

// event_bytes turns a key: or click: argument into what a terminal would send.
static bool event_bytes(const char *argument, char *out, size_t size)
{
    static const struct {
        const char *name;
        const char *bytes;
    } KEYS[] = {
        { "up", "\x1b[A" }, { "down", "\x1b[B" }, { "tab", "\t" }, { "backtab", "\x1b[Z" },
        { "enter", "\r" },  { "esc", "\x1b" },
    };
    int x;
    int y;
    if (strncmp(argument, "click:", 6) == 0 && parse_size(argument + 6, ',', &x, &y)) {
        snprintf(out, size, "\x1b[<0;%d;%dM", x + 1, y + 1);
        return true;
    }
    if (strncmp(argument, "key:", 4) != 0) {
        return false;
    }
    const char *key = argument + 4;
    for (size_t i = 0; i < countof(KEYS); i++) {
        if (strcmp(key, KEYS[i].name) == 0) {
            snprintf(out, size, "%s", KEYS[i].bytes);
            return true;
        }
    }
    String text = S(key);
    if (text.len == 0 || utf8_count(text) != 1 || !utf8_is_valid(text)) {
        return false;
    }
    snprintf(out, size, "%s", key);
    return true;
}

static Action feed(Demo *demo, String bytes)
{
    while (bytes.len > 0) {
        Event event;
        size_t used;
        input_decode(bytes, true, &event, &used);
        bytes = str_slice(bytes, used, bytes.len);
        Action action = handle_event(demo, &event);
        if (action == ACTION_QUIT) {
            return action;
        }
    }
    return ACTION_NONE;
}

static void print_screen(Screen *screen, Arena *scratch)
{
    for (int y = 0; y < screen_height(screen); y++) {
        ArenaMark mark = arena_mark(scratch);
        StringBuilder line = str_builder_create(scratch, 256);
        size_t kept = 0;
        for (int x = 0; x < screen_width(screen); x++) {
            uint32_t glyph = screen_cell(screen, x, y)->glyph;
            if (glyph != 0) {
                char bytes[UTF8_MAX_BYTES];
                str_builder_append(&line, (String){ bytes, utf8_encode(glyph, bytes) });
                kept = glyph != ' ' ? line.len : kept;
            }
        }
        printf("%.*s\n", (int)kept, line.data);
        arena_release(mark);
    }
}

static int run_snapshot(int argc, char **argv)
{
    int width;
    int height;
    if (argc < 1 || !parse_size(argv[0], 'x', &width, &height)) {
        fprintf(stderr, "layers: --snapshot needs a size such as 80x24\n%s", USAGE);
        return 2;
    }
    Arena *arena = arena_create(0);
    Demo *demo = demo_create(arena, COLOR_DEPTH_NONE);
    Screen *screen = screen_create(COLOR_DEPTH_NONE);
    screen_resize(screen, width, height);
    draw(demo, screen);
    int status = 0;
    for (int i = 1; i < argc; i++) {
        char bytes[64];
        if (strncmp(argv[i], "resize:", 7) == 0 && parse_size(argv[i] + 7, 'x', &width, &height)) {
            resize_screen(screen, width, height);
        } else if (!event_bytes(argv[i], bytes, sizeof bytes)) {
            fprintf(stderr, "layers: unknown event %s\n%s", argv[i], USAGE);
            status = 2;
            break;
        } else if (feed(demo, S(bytes)) == ACTION_QUIT) {
            break;
        }
        draw(demo, screen);
    }
    if (status == 0) {
        print_screen(screen, demo->scratch);
    }
    screen_destroy(screen);
    logbuf_destroy(demo->log);
    arena_destroy(demo->scratch);
    arena_destroy(arena);
    return status;
}

// ---- the terminal ----

typedef struct {
    Terminal *terminal;
    InputReader reader;
    SignalWatch *watch;
    Screen *screen;
    int frames;
    int fail_after;
} Host;

// wake_on_signal runs on the watch's thread: a stop signal wakes the loop,
// which ends. Nothing else wakes it.
static void wake_on_signal(void *context, Signal received)
{
    terminal_wake(context);
}

[[nodiscard]] static Error terminal_start(Host *host, Err *err)
{
    Error result = terminal_open(&host->terminal, err);
    if (result != ERR_OK) {
        return result;
    }
    result = signal_watch_start(wake_on_signal, host->terminal, &host->watch, err);
    if (result == ERR_OK) {
        result = terminal_write(host->terminal, S(MODES_ON), err);
    }
    TerminalSize size = terminal_size(host->terminal);
    resize_screen(host->screen, size.columns, size.rows);
    return result;
}

// terminal_stop restores every mode the demo turned on and closes the terminal.
static void terminal_stop(Host *host)
{
    if (host->terminal == nullptr) {
        return;
    }
    Error ignored = terminal_write(host->terminal, S(MODES_OFF), nullptr);
    unused(ignored);
    if (host->watch != nullptr) {
        signal_watch_stop(host->watch);
    }
    terminal_close(host->terminal);
    host->terminal = nullptr;
    host->watch = nullptr;
}

// suspend turns the demo's modes off, stops as Ctrl-Z would with the
// terminal's own handling, and turns them on again once the shell continues it.
[[nodiscard]] static Error suspend(Host *host, Err *err)
{
    Error result = terminal_write(host->terminal, S(MODES_OFF), err);
    if (result != ERR_OK) {
        return result;
    }
    terminal_suspend(host->terminal);
    return terminal_write(host->terminal, S(MODES_ON), err);
}

[[nodiscard]] static Error present(Demo *demo, Host *host, Err *err)
{
    tui_set_time(demo->ui, clock_monotonic_ns() / 1000000);
    draw(demo, host->screen);
    ArenaMark mark = arena_mark(demo->scratch);
    StringBuilder out = str_builder_create(demo->scratch, 16384);
    screen_render(host->screen, &out);
    Error result = ERR_OK;
    if (out.len > 0) {
        result = terminal_write(host->terminal, (String){ out.data, out.len }, err);
        host->frames++;
    }
    arena_release(mark);
    if (result == ERR_OK && host->fail_after > 0 && host->frames >= host->fail_after) {
        return err_set(err, ERR_CANCELLED, "failing after %d frames, as --fail-after asks", host->frames);
    }
    return result;
}

// read_events handles the input that has arrived.
static Action read_events(Demo *demo, Host *host)
{
    Event event;
    while (input_read(&host->reader, host->terminal, &event)) {
        Action action = handle_event(demo, &event);
        if (action != ACTION_NONE) {
            return action;
        }
    }
    return ACTION_NONE;
}

[[nodiscard]] static Error run_loop(Demo *demo, Host *host, Err *err)
{
    Error result = present(demo, host, err);
    while (result == ERR_OK) {
        int wait_ms = tui_animating(demo->ui) ? FRAME_MS : demo->followed.path.len > 0 ? THEME_CHECK_MS : -1;
        TerminalReady ready = terminal_wait(host->terminal, wait_ms);
        if (ready.woken) {
            return ERR_OK;
        }
        if (ready.resized) {
            TerminalSize size = terminal_size(host->terminal);
            resize_screen(host->screen, size.columns, size.rows);
        }
        Action action = ready.input ? read_events(demo, host) : ACTION_NONE;
        if (action == ACTION_QUIT) {
            return ERR_OK;
        }
        if (action == ACTION_SUSPEND) {
            result = suspend(host, err);
            if (result != ERR_OK) {
                return result;
            }
            screen_invalidate(host->screen);
        }
        follow_theme(demo);
        result = present(demo, host, err);
    }
    return result;
}

// run_terminal runs the demo in the terminal, in the theme file at theme_path
// when it is not empty.
static int run_terminal(int fail_after, String theme_path)
{
    signals_block();
    Arena *arena = arena_create(0);
    ColorDepth depth = color_depth_detect(arena, true);
    Demo *demo = demo_create(arena, depth);
    Host host = { .screen = screen_create(depth), .fail_after = fail_after };
    Err err = { 0 };
    TuiTheme theme;
    Error result = theme_path.len > 0 ? tui_theme_load(demo->scratch, theme_path, &theme, &err) : ERR_OK;
    if (result == ERR_OK) {
        demo->followed.path = theme_path;
        follow_theme(demo);
        result = terminal_start(&host, &err);
    }
    if (result == ERR_OK) {
        result = run_loop(demo, &host, &err);
    }
    terminal_stop(&host);
    screen_destroy(host.screen);
    logbuf_destroy(demo->log);
    arena_destroy(demo->scratch);
    arena_destroy(arena);
    if (result != ERR_OK) {
        fprintf(stderr, "layers: %s\n", err.msg);
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "--snapshot") == 0) {
        return run_snapshot(argc - 2, argv + 2);
    }
    if (argc == 2 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        fputs(USAGE, stdout);
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "--theme") == 0) {
        return run_terminal(0, S(argv[2]));
    }
    int fail_after = 0;
    if (argc == 3 && strcmp(argv[1], "--fail-after") == 0) {
        char *end;
        long frames = strtol(argv[2], &end, 10);
        fail_after = *end == '\0' && frames > 0 && frames < 1000000 ? (int)frames : -1;
    }
    if (fail_after < 0 || (argc != 1 && fail_after == 0)) {
        fprintf(stderr, "%s", USAGE);
        return 2;
    }
    return run_terminal(fail_after, S(""));
}
