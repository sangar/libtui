#include "tui/text.h"

#include <assert.h>
#include <string.h>

#include "internal.h"
#include "mc/text/unicode.h"
#include "mc/text/utf8.h"

String tui_text_string(const TuiText *text)
{
    return (String){ text->bytes, text->len };
}

// settle_cursor moves the cursor past the character it is inside of, after
// an edit that joined what is on either side of it.
static void settle_cursor(TuiText *text)
{
    if (text->cursor > 0) {
        String string = tui_text_string(text);
        text->cursor = unicode_grapheme_next(string, unicode_grapheme_previous(string, text->cursor));
    }
}

void tui_text_set(TuiText *text, String string)
{
    size_t len = string.len;
    if (len > text->capacity) {
        len = unicode_grapheme_previous(string, text->capacity + 1);
    }
    if (len > 0) {
        memmove(text->bytes, string.data, len);
    }
    if (text->len > len) {
        memset(text->bytes + len, 0, text->len - len);
    }
    text->len = len;
    text->cursor = len;
}

void tui_text_clear(TuiText *text)
{
    tui_text_set(text, (String){ 0 });
}

// open_gap makes room for count bytes at the cursor and moves it past them.
static char *open_gap(TuiText *text, size_t count)
{
    if (count > text->capacity - text->len) {
        return nullptr;
    }
    char *gap = text->bytes + text->cursor;
    memmove(gap + count, gap, text->len - text->cursor);
    text->len += count;
    text->cursor += count;
    return gap;
}

bool tui_text_insert(TuiText *text, String string)
{
    if (string.len == 0) {
        return true;
    }
    char *gap = open_gap(text, string.len);
    if (gap == nullptr) {
        return false;
    }
    memcpy(gap, string.data, string.len);
    settle_cursor(text);
    return true;
}

// clean_paste writes pasted to out as tui_text_paste inserts it, or only
// counts its bytes when out is nullptr.
static size_t clean_paste(String pasted, bool multiline, char *out)
{
    size_t len = 0;
    for (size_t at = 0; at < pasted.len;) {
        uint32_t codepoint;
        utf8_decode(pasted, &at, &codepoint);
        if (codepoint == '\r' && at < pasted.len && pasted.data[at] == '\n') {
            continue;
        }
        if (codepoint == '\r' || codepoint == '\n') {
            codepoint = multiline ? '\n' : ' ';
        } else if (codepoint == '\t') {
            codepoint = ' ';
        } else if (is_control(codepoint)) {
            continue;
        }
        char bytes[UTF8_MAX_BYTES];
        size_t count = utf8_encode(codepoint, bytes);
        if (out != nullptr) {
            memcpy(out + len, bytes, count);
        }
        len += count;
    }
    return len;
}

bool tui_text_paste(TuiText *text, String pasted, bool multiline)
{
    char *gap = open_gap(text, clean_paste(pasted, multiline, nullptr));
    if (gap == nullptr) {
        return false;
    }
    clean_paste(pasted, multiline, gap);
    settle_cursor(text);
    return true;
}

void tui_text_delete(TuiText *text, size_t start, size_t end)
{
    assert(start <= end && end <= text->len);
    memmove(text->bytes + start, text->bytes + end, text->len - end);
    memset(text->bytes + text->len - (end - start), 0, end - start);
    text->len -= end - start;
    text->cursor = start;
    settle_cursor(text);
}

static bool is_space(char c)
{
    return c == ' ' || c == '\n';
}

size_t tui_text_word_start(String text, size_t at)
{
    while (at > 0 && is_space(text.data[at - 1])) {
        at--;
    }
    while (at > 0 && !is_space(text.data[at - 1])) {
        at--;
    }
    return at;
}

size_t tui_text_word_end(String text, size_t at)
{
    while (at < text.len && is_space(text.data[at])) {
        at++;
    }
    while (at < text.len && !is_space(text.data[at])) {
        at++;
    }
    return at;
}

size_t tui_text_line_start(String text, size_t at)
{
    while (at > 0 && text.data[at - 1] != '\n') {
        at--;
    }
    return at;
}

size_t tui_text_line_end(String text, size_t at)
{
    while (at < text.len && text.data[at] != '\n') {
        at++;
    }
    return at;
}

static TuiTextEdit type_character(TuiText *text, const Event *event)
{
    if (event->ctrl || event->alt || is_control(event->codepoint)) {
        return TUI_TEXT_IGNORED;
    }
    char bytes[UTF8_MAX_BYTES];
    return tui_text_insert(text, (String){ bytes, utf8_encode(event->codepoint, bytes) }) ? TUI_TEXT_TAKEN : TUI_TEXT_FULL;
}

TuiTextEdit tui_text_key(TuiText *text, const Event *event)
{
    String string = tui_text_string(text);
    size_t at = text->cursor;
    bool by_word = event->ctrl || event->alt;
    uint32_t ctrl = event->key == KEY_CHAR && event->ctrl ? event->codepoint : 0;
    uint32_t alt = event->key == KEY_CHAR && event->alt ? event->codepoint : 0;
    if (event->key == KEY_LEFT || alt == 'b') {
        text->cursor = by_word ? tui_text_word_start(string, at) : unicode_grapheme_previous(string, at);
    } else if (event->key == KEY_RIGHT || alt == 'f') {
        text->cursor = by_word ? tui_text_word_end(string, at) : unicode_grapheme_next(string, at);
    } else if (event->key == KEY_HOME || ctrl == 'a') {
        text->cursor = tui_text_line_start(string, at);
    } else if (event->key == KEY_END || ctrl == 'e') {
        text->cursor = tui_text_line_end(string, at);
    } else if (ctrl == 'w' || (event->key == KEY_BACKSPACE && event->alt)) {
        tui_text_delete(text, tui_text_word_start(string, at), at);
    } else if (event->key == KEY_BACKSPACE) {
        tui_text_delete(text, unicode_grapheme_previous(string, at), at);
    } else if (event->key == KEY_DELETE || alt == 'd') {
        tui_text_delete(text, at, event->alt ? tui_text_word_end(string, at) : unicode_grapheme_next(string, at));
    } else if (ctrl == 'k') {
        size_t end = tui_text_line_end(string, at);
        tui_text_delete(text, at, end > at ? end : unicode_grapheme_next(string, at));
    } else {
        return event->key == KEY_CHAR ? type_character(text, event) : TUI_TEXT_IGNORED;
    }
    return TUI_TEXT_TAKEN;
}

static int columns_between(String text, size_t start, size_t end)
{
    return (int)unicode_width(str_slice(text, start, end));
}

TuiTextLayout tui_text_layout(Arena *arena, String text, size_t cursor, int columns)
{
    TuiTextLayout layout = { 0 };
    size_t capacity = 0;
    size_t start = 0;
    int used = 0;
    for (size_t at = 0; at <= text.len;) {
        bool last = at == text.len;
        bool newline = !last && text.data[at] == '\n';
        size_t next = last || newline ? at + 1 : unicode_grapheme_next(text, at);
        int width = last || newline ? 0 : columns_between(text, at, next);
        bool wraps = used > 0 && used + width > columns;
        if (last || newline || wraps) {
            layout.rows = arena_grow(arena, layout.rows, &capacity, layout.count, sizeof *layout.rows);
            layout.rows[layout.count++] = (TuiTextRow){ start, at };
            start = newline ? next : at;
            used = 0;
        }
        used += width;
        at = next;
    }
    while (layout.cursor_row + 1 < layout.count && layout.rows[layout.cursor_row + 1].start <= cursor) {
        layout.cursor_row++;
    }
    TuiTextRow row = layout.rows[layout.cursor_row];
    layout.cursor_column = columns_between(text, row.start, min_size(cursor, row.end));
    return layout;
}

size_t tui_text_offset_at(String text, TuiTextLayout layout, size_t row, int column)
{
    TuiTextRow at = layout.rows[row];
    bool wraps = row + 1 < layout.count && layout.rows[row + 1].start == at.end;
    size_t end = wraps ? unicode_grapheme_previous(text, at.end) : at.end;
    size_t offset = at.start;
    int used = 0;
    while (offset < end) {
        size_t next = unicode_grapheme_next(text, offset);
        used += columns_between(text, offset, next);
        if (used > column) {
            break;
        }
        offset = next;
    }
    return offset;
}

bool tui_text_move_row(TuiText *text, Arena *scratch, int columns, int direction)
{
    ArenaMark mark = arena_mark(scratch);
    TuiTextLayout layout = tui_text_layout(scratch, tui_text_string(text), text->cursor, columns);
    bool moves = direction < 0 ? layout.cursor_row > 0 : layout.cursor_row + 1 < layout.count;
    if (moves) {
        size_t row = direction < 0 ? layout.cursor_row - 1 : layout.cursor_row + 1;
        text->cursor = tui_text_offset_at(tui_text_string(text), layout, row, layout.cursor_column);
    }
    arena_release(mark);
    return moves;
}
