#include "tui/session.h"

#include <limits.h>
#include <stdatomic.h>

#include "internal.h"
#include "mc/platform/platform.h"
#include "mc/platform/terminal.h"
#include "mc/term/ansi.h"
#include "tui/input.h"

enum { DEFAULT_FPS = 60 };

struct TuiSession {
    Terminal *terminal;
    SignalWatch *watch;
    InputReader reader;
    Screen *screen;
    Arena *scratch;
    ColorDepth depth;
    SignalMask signal_mask;
    String modes_on;
    String modes_off;
    atomic_bool signalled;
    bool quitting;
};

// on_signal runs on the watch's thread.
static void on_signal(void *context, Signal received)
{
    TuiSession *session = context;
    atomic_store(&session->signalled, true);
    tui_session_wake(session);
}

// resize_screen resizes the screen to the terminal's size and returns
// whether it changed. Resizing discards the picture, so it resizes only then.
static bool resize_screen(TuiSession *session)
{
    TerminalSize size = terminal_size(session->terminal);
    if (size.columns == screen_width(session->screen) && size.rows == screen_height(session->screen)) {
        return false;
    }
    screen_resize(session->screen, size.columns, size.rows);
    return true;
}

static String modes_on(Arena *arena, TuiSessionModes modes)
{
    StringBuilder on = str_builder_create(arena, 64);
    str_builder_append(&on, S(ANSI_ALT_SCREEN_ON ANSI_CURSOR_HIDE ANSI_AUTOWRAP_OFF));
    str_builder_append(&on, modes.mouse ? S(ANSI_MOUSE_ON) : S(""));
    str_builder_append(&on, modes.paste ? S(ANSI_PASTE_ON) : S(""));
    return str_builder_finish(&on);
}

// modes_off turns off what modes_on turned on, in the reverse order.
static String modes_off(Arena *arena, TuiSessionModes modes)
{
    StringBuilder off = str_builder_create(arena, 64);
    str_builder_append(&off, modes.paste ? S(ANSI_PASTE_OFF) : S(""));
    str_builder_append(&off, modes.mouse ? S(ANSI_MOUSE_OFF) : S(""));
    str_builder_append(&off, S(ANSI_RESET_STYLE ANSI_AUTOWRAP_ON ANSI_CURSOR_SHOW ANSI_ALT_SCREEN_OFF));
    return str_builder_finish(&off);
}

Error tui_session_open(Arena *arena, TuiSessionModes modes, TuiSession **opened, Err *err)
{
    // Blocked before terminal_open, so that its resize thread inherits the block
    // and a signal cannot end the process before it restores the terminal.
    SignalMask signal_mask = signals_block();
    TuiSession *session = arena_push(arena, sizeof *session);
    *session = (TuiSession){
        .depth = color_depth_detect(arena, true),
        .signal_mask = signal_mask,
        .scratch = arena_create(0),
        .modes_on = modes_on(arena, modes),
        .modes_off = modes_off(arena, modes),
    };
    Error result = terminal_open(&session->terminal, err);
    if (result == ERR_OK) {
        result = signal_watch_start(on_signal, session, &session->watch, err);
    }
    if (result == ERR_OK) {
        result = terminal_write(session->terminal, session->modes_on, err);
    }
    if (result != ERR_OK) {
        tui_session_close(session);
        return result;
    }
    *opened = session;
    return ERR_OK;
}

void tui_session_close(TuiSession *session)
{
    if (session->watch != nullptr) {
        signal_watch_stop(session->watch);
    }
    if (session->terminal != nullptr) {
        Error ignored = terminal_write(session->terminal, session->modes_off, nullptr);
        unused(ignored);
        terminal_close(session->terminal);
    }
    signals_restore(session->signal_mask);
    arena_destroy(session->scratch);
}

ColorDepth tui_session_depth(const TuiSession *session)
{
    return session->depth;
}

void tui_session_quit(TuiSession *session)
{
    session->quitting = true;
}

void tui_session_wake(TuiSession *session)
{
    terminal_wake(session->terminal);
}

// suspend turns the modes off, stops as Ctrl-Z does in a shell, and turns
// them on again once the shell continues it.
[[nodiscard]] static Error suspend(TuiSession *session, Err *err)
{
    Error result = terminal_write(session->terminal, session->modes_off, err);
    if (result != ERR_OK) {
        return result;
    }
    terminal_suspend(session->terminal);
    screen_invalidate(session->screen);
    return terminal_write(session->terminal, session->modes_on, err);
}

// read_events hands on each event that has arrived.
[[nodiscard]] static Error read_events(TuiSession *session, Tui *ui, TuiSessionLoop loop, Err *err)
{
    Event event;
    while (!session->quitting && input_read(&session->reader, session->terminal, &event)) {
        bool taken = loop.event != nullptr ? loop.event(session, &event, loop.context)
                                           : tui_dispatch(ui, session->scratch, &event);
        if (!taken && key_is_ctrl(&event, 'c')) {
            tui_session_quit(session);
        } else if (!taken && key_is_ctrl(&event, 'z')) {
            Error result = suspend(session, err);
            if (result != ERR_OK) {
                return result;
            }
        }
    }
    return ERR_OK;
}

static int64_t clock_ms(void)
{
    return clock_monotonic_ns() / NS_PER_MILLISECOND;
}

// present draws the screen and writes what changed.
[[nodiscard]] static Error present(TuiSession *session, Tui *ui, TuiSessionLoop loop, Err *err)
{
    screen_set_depth(session->screen, ui->depth);
    if (loop.draw != nullptr) {
        loop.draw(session->screen, loop.context);
    } else {
        tui_frame(ui, session->scratch, session->screen);
    }
    ArenaMark mark = arena_mark(session->scratch);
    StringBuilder out = str_builder_create(session->scratch, 16384);
    str_builder_append(&out, S(ANSI_SYNC_BEGIN));
    size_t begun = out.len;
    screen_render(session->screen, &out);
    Error result = ERR_OK;
    if (out.len > begun) {
        str_builder_append(&out, S(ANSI_SYNC_END));
        result = terminal_write(session->terminal, (String){ out.data, out.len }, err);
    }
    arena_release(mark);
    return result;
}

// take_events takes what ended a wait: a resize, the events and a signal.
[[nodiscard]] static Error take_events(TuiSession *session, Tui *ui, TuiSessionLoop loop, TerminalReady ready,
                                       Err *err)
{
    // A resize and back between frames leaves the tree's size as it was, but
    // the screen blank.
    if (ready.resized && resize_screen(session)) {
        tui_mark(ui, WORK_PAINT);
    }
    Error result = ready.input ? read_events(session, ui, loop, err) : ERR_OK;
    if (atomic_load(&session->signalled)) {
        tui_session_quit(session);
    }
    return result;
}

// sooner is wait_ms, negative for ever, or how long until deadline_ms if
// that comes first.
static int sooner(int wait_ms, int64_t deadline_ms)
{
    int64_t left = deadline_ms - clock_ms();
    int until = left <= 0 ? 0 : left < INT_MAX ? (int)left : INT_MAX;
    return wait_ms >= 0 && wait_ms < until ? wait_ms : until;
}

// frame_due_ms is when the next frame is due: frame_ms after the last when one
// is owed; when only ui's animation asks, then, but no sooner than animate_ms
// after the last; and never, as INT64_MAX, otherwise.
static int64_t frame_due_ms(const Tui *ui, bool owed, int64_t last_frame_ms, int frame_ms, int animate_ms)
{
    if (owed || !tui_animating(ui)) {
        return owed ? last_frame_ms + frame_ms : INT64_MAX;
    }
    int64_t earliest = last_frame_ms + animate_ms;
    int64_t wanted = tui_next_frame_ms(ui);
    return wanted > earliest ? wanted : earliest;
}

Error tui_session_run(TuiSession *session, Tui *ui, TuiSessionLoop loop, Err *err)
{
    int max_fps = loop.max_fps > 0 ? loop.max_fps : DEFAULT_FPS;
    int animate_fps = loop.animate_fps > 0 && loop.animate_fps < max_fps ? loop.animate_fps : max_fps;
    int frame_ms = 1000 / max_fps;
    int animate_ms = 1000 / animate_fps;
    session->screen = screen_create(ui->depth);
    resize_screen(session);
    tui_mark(ui, WORK_PAINT); // the new screen is blank
    int64_t last_frame_ms = clock_ms();
    int64_t next_tick_ms = last_frame_ms + loop.tick_ms;
    tui_set_time(ui, last_frame_ms);
    Error result = present(session, ui, loop, err);
    bool owed = false;
    while (result == ERR_OK && !session->quitting) {
        int64_t due_ms = frame_due_ms(ui, owed, last_frame_ms, frame_ms, animate_ms);
        int wait_ms = due_ms != INT64_MAX ? sooner(-1, due_ms) : -1;
        wait_ms = loop.tick_ms > 0 ? sooner(wait_ms, next_tick_ms) : wait_ms;
        TerminalReady ready = terminal_wait(session->terminal, wait_ms);
        int64_t now_ms = clock_ms();
        // What the events start, such as a toast, starts now, not at the last frame.
        tui_set_time(ui, now_ms);
        result = take_events(session, ui, loop, ready, err);
        bool tick_due = loop.tick_ms > 0 && now_ms >= next_tick_ms;
        if (tick_due) {
            next_tick_ms = now_ms + loop.tick_ms;
        }
        if (ready.input || ready.resized || ready.woken || tick_due) {
            owed = true;
            if (result == ERR_OK && !session->quitting && loop.tick != nullptr) {
                result = loop.tick(session, loop.context, err);
            }
        }
        if (result == ERR_OK && !session->quitting &&
            now_ms >= frame_due_ms(ui, owed, last_frame_ms, frame_ms, animate_ms)) {
            last_frame_ms = now_ms;
            owed = false;
            result = present(session, ui, loop, err);
        }
    }
    screen_destroy(session->screen);
    session->screen = nullptr;
    return result;
}
