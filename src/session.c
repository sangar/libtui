#include "tui/paint.h"
#include "tui/session.h"

#include <limits.h>
#include <stdatomic.h>

#include "input.h"
#include "screen.h"
#include "tui.h"
#include "mc/platform/platform.h"
#include "mc/platform/terminal.h"
#include "mc/term/ansi.h"
#include "mc/term/reply.h"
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
    TuiSessionModes modes; // the terminal has these,
    TuiSessionModes wanted; // and gets these with the next frame
    ReplyReader replies;
    int64_t wake_at_ms; // INT64_MAX for never
    atomic_bool signalled;
    atomic_bool lent;
    bool syncs; // the terminal said it holds a frame until it is whole
    bool cleared;
    bool suspending;
    bool quitting;
};

// on_signal runs on the watch's thread.
static void on_signal(void *context, Signal received)
{
    TuiSession *session = context;
    if (received == SIGNAL_STOP && atomic_load(&session->lent)) {
        return;
    }
    atomic_store(&session->signalled, true);
    tui_session_wake(session);
}

static int capped(int size, int most)
{
    return most > 0 && size > most ? most : size;
}

// resize_screen resizes the screen to the terminal's size, at most most, and
// returns whether it changed. Resizing discards the picture, so it resizes
// only then.
static bool resize_screen(TuiSession *session, TuiSize most)
{
    TerminalSize size = terminal_size(session->terminal);
    int width = capped(size.columns, most.width);
    int height = capped(size.rows, most.height);
    if (width == screen_width(session->screen) && height == screen_height(session->screen)) {
        return false;
    }
    screen_resize(session->screen, width, height);
    // What is beyond the screen is not drawn over.
    session->cleared = width < size.columns || height < size.rows;
    return true;
}

// append_modes turns off what is on in from and not in to, then on what is
// new, in the reverse order.
static void append_modes(StringBuilder *out, TuiSessionModes from, TuiSessionModes to)
{
    str_builder_append(out, from.key_releases && !to.key_releases ? S(INPUT_KITTY_KEYS_OFF) : S(""));
    str_builder_append(out, from.paste && !to.paste ? S(ANSI_PASTE_OFF) : S(""));
    str_builder_append(out, from.mouse && !to.mouse ? S(ANSI_MOUSE_OFF) : S(""));
    str_builder_append(out, to.mouse && !from.mouse ? S(ANSI_MOUSE_ON) : S(""));
    str_builder_append(out, to.paste && !from.paste ? S(ANSI_PASTE_ON) : S(""));
    str_builder_append(out, to.key_releases && !from.key_releases ? S(INPUT_KITTY_KEYS_ON) : S(""));
}

// enter takes the screen over and turns the wanted modes on.
[[nodiscard]] static Error enter(TuiSession *session, Err *err)
{
    ArenaMark mark = arena_mark(session->scratch);
    StringBuilder on = str_builder_create(session->scratch, 64);
    str_builder_append(&on, S(ANSI_ALT_SCREEN_ON ANSI_CURSOR_HIDE ANSI_AUTOWRAP_OFF));
    append_modes(&on, (TuiSessionModes){ 0 }, session->wanted);
    session->modes = session->wanted;
    Error result = terminal_write(session->terminal, str_builder_finish(&on), err);
    arena_release(mark);
    return result;
}

// leave turns off every mode that is on, whatever else fails.
[[nodiscard]] static Error leave(TuiSession *session, Err *err)
{
    ArenaMark mark = arena_mark(session->scratch);
    StringBuilder off = str_builder_create(session->scratch, 64);
    append_modes(&off, session->modes, (TuiSessionModes){ 0 });
    str_builder_append(&off, S(ANSI_RESET_STYLE ANSI_AUTOWRAP_ON ANSI_CURSOR_SHOW ANSI_ALT_SCREEN_OFF));
    session->modes = (TuiSessionModes){ 0 };
    Error result = terminal_write(session->terminal, str_builder_finish(&off), err);
    arena_release(mark);
    return result;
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
        .wanted = modes,
        .wake_at_ms = INT64_MAX,
    };
    Error result = terminal_open(&session->terminal, err);
    if (result == ERR_OK) {
        result = signal_watch_start(on_signal, session, &session->watch, err);
    }
    if (result == ERR_OK) {
        result = enter(session, err);
    }
    if (result == ERR_OK) {
        result = terminal_write(session->terminal, S(REPLY_ASK_SYNC), err);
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
        Error ignored = leave(session, nullptr);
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

void tui_session_wake_at(TuiSession *session, int64_t at_ms)
{
    session->wake_at_ms = at_ms < session->wake_at_ms ? at_ms : session->wake_at_ms;
}

void tui_session_set_modes(TuiSession *session, TuiSessionModes modes)
{
    session->wanted = modes;
}

Error tui_session_write(TuiSession *session, String escapes, Err *err)
{
    return terminal_write(session->terminal, escapes, err);
}

TuiSize tui_session_cell(const TuiSession *session)
{
    TerminalSize size = terminal_size(session->terminal);
    if (size.width_pixels < size.columns || size.height_pixels < size.rows) {
        return (TuiSize){ 0 };
    }
    return (TuiSize){ size.width_pixels / size.columns, size.height_pixels / size.rows };
}

void tui_session_discard_input(TuiSession *session)
{
    input_discard(&session->reader);
    unsigned char byte;
    while (terminal_read_byte(session->terminal, 0, &byte)) {
    }
}

void tui_session_suspend(TuiSession *session)
{
    session->suspending = true;
}

Error tui_session_lend(TuiSession *session, void (*run)(void *context), void *context, Err *err)
{
    Error result = leave(session, err);
    if (result != ERR_OK) {
        return result;
    }
    terminal_lend(session->terminal);
    atomic_store(&session->lent, true);
    run(context);
    terminal_reclaim(session->terminal);
    atomic_store(&session->lent, false);
    if (session->screen != nullptr) {
        screen_invalidate(session->screen);
    }
    return enter(session, err);
}

// suspend stops as Ctrl-Z does in a shell, with the terminal as it was, and
// takes it again once the shell continues it.
[[nodiscard]] static Error suspend(TuiSession *session, Err *err)
{
    session->suspending = false;
    Error result = leave(session, err);
    if (result != ERR_OK) {
        return result;
    }
    terminal_suspend(session->terminal);
    screen_invalidate(session->screen);
    return enter(session, err);
}

// take_reply takes the terminal's answer to something the session asked.
static bool take_reply(TuiSession *session, TuiSessionLoop loop, Event event)
{
    Reply reply;
    if (event.key != KEY_UNKNOWN || !reply_read(&session->replies, event, &reply)) {
        return false;
    }
    if (reply.kind == REPLY_SYNC) {
        session->syncs = reply.sync;
    } else if (reply.kind == REPLY_BACKGROUND && loop.background != nullptr) {
        loop.background(session, reply.background, loop.context);
    } else if (reply.kind == REPLY_GRAPHICS && loop.images != nullptr) {
        loop.images(session, reply.graphics, loop.context);
    }
    return true;
}

// read_events hands on each event that has arrived. Input without a byte is a
// terminal that has gone away, which ends the run.
[[nodiscard]] static Error read_events(TuiSession *session, Tui *ui, TuiSessionLoop loop, Err *err)
{
    const InputReader *reader = &session->reader;
    size_t held = reader->len - reader->at;
    bool gone = true;
    Event event;
    while (!session->quitting && input_read(&session->reader, session->terminal, &event)) {
        gone = false;
        if (take_reply(session, loop, event)) {
            continue;
        }
        bool taken = loop.event != nullptr ? loop.event(session, &event, loop.context)
                                           : tui_dispatch(ui, session->scratch, &event);
        if (!taken && key_is_ctrl(&event, 'c')) {
            tui_session_quit(session);
        }
        if (session->suspending || (!taken && key_is_ctrl(&event, 'z'))) {
            Error result = suspend(session, err);
            if (result != ERR_OK) {
                return result;
            }
        }
    }
    if (gone && reader->len - reader->at == held) {
        tui_session_quit(session);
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
    str_builder_append(&out, session->syncs ? S(ANSI_SYNC_BEGIN) : S(""));
    size_t begun = out.len;
    append_modes(&out, session->modes, session->wanted);
    session->modes = session->wanted;
    str_builder_append(&out, session->cleared ? S(ANSI_RESET_STYLE "\x1b[2J") : S(""));
    session->cleared = false;
    screen_render(session->screen, &out);
    Error result = ERR_OK;
    if (out.len > begun) {
        str_builder_append(&out, session->syncs ? S(ANSI_SYNC_END) : S(""));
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
    if (ready.resized && resize_screen(session, loop.max_size)) {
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

// take_images_off frees the pictures the terminal holds.
static void take_images_off(TuiSession *session)
{
    ArenaMark mark = arena_mark(session->scratch);
    StringBuilder out = str_builder_create(session->scratch, 256);
    images_forget(session->screen);
    images_render(session->screen, session->scratch, &out, false);
    if (out.len > 0) {
        Error ignored = terminal_write(session->terminal, str_builder_finish(&out), nullptr);
        unused(ignored);
    }
    arena_release(mark);
}

Error tui_session_run(TuiSession *session, Tui *ui, TuiSessionLoop loop, Err *err)
{
    int max_fps = loop.max_fps > 0 ? loop.max_fps : DEFAULT_FPS;
    int animate_fps = loop.animate_fps > 0 && loop.animate_fps < max_fps ? loop.animate_fps : max_fps;
    int frame_ms = 1000 / max_fps;
    int animate_ms = 1000 / animate_fps;
    session->screen = screen_create(ui->depth);
    resize_screen(session, loop.max_size);
    tui_mark(ui, WORK_PAINT); // the new screen is blank
    int64_t last_frame_ms = clock_ms();
    int64_t next_tick_ms = last_frame_ms + loop.tick_ms;
    tui_set_time(ui, last_frame_ms);
    Error result = loop.background != nullptr ? terminal_write(session->terminal, S(REPLY_ASK_BACKGROUND), err) : ERR_OK;
    if (result == ERR_OK && loop.images != nullptr) {
        result = terminal_write(session->terminal, S(REPLY_ASK_GRAPHICS), err);
    }
    if (result == ERR_OK) {
        result = present(session, ui, loop, err);
    }
    bool owed = false;
    while (result == ERR_OK && !session->quitting) {
        int64_t due_ms = frame_due_ms(ui, owed, last_frame_ms, frame_ms, animate_ms);
        int wait_ms = due_ms != INT64_MAX ? sooner(-1, due_ms) : -1;
        wait_ms = loop.tick_ms > 0 ? sooner(wait_ms, next_tick_ms) : wait_ms;
        wait_ms = session->wake_at_ms != INT64_MAX ? sooner(wait_ms, session->wake_at_ms) : wait_ms;
        TerminalReady ready = terminal_wait(session->terminal, wait_ms);
        int64_t now_ms = clock_ms();
        // What the events start, such as a toast, starts now, not at the last frame.
        tui_set_time(ui, now_ms);
        bool tick_due = loop.tick_ms > 0 && now_ms >= next_tick_ms;
        if (tick_due) {
            next_tick_ms = now_ms + loop.tick_ms;
        }
        bool turn = ready.input || ready.resized || ready.woken || tick_due || now_ms >= session->wake_at_ms;
        if (turn) {
            session->wake_at_ms = INT64_MAX;
        }
        result = take_events(session, ui, loop, ready, err);
        if (turn) {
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
    take_images_off(session);
    screen_destroy(session->screen);
    session->screen = nullptr;
    return result;
}
