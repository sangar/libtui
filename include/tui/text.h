#pragma once

#include "mc/core/arena.h"
#include "mc/term/input.h"

// Text being edited, for an application that draws its own input: a buffer
// with a cursor, the motions and keys that edit it, and how it wraps. A
// character here is what the reader sees as one, as unicode_grapheme_next
// has it, and takes the columns that screen_text gives it.

// TuiText is UTF-8 text in capacity bytes of the caller's, and the cursor, a
// byte offset between two characters. Set bytes, zeroed, and capacity;
// change the rest through the functions below. The bytes past len stay zero,
// so deleted text, such as a password, leaves no copy behind.
typedef struct TuiText {
    char *bytes;
    size_t capacity;
    size_t len;
    size_t cursor;
} TuiText;

// tui_text_string is the text, valid until it changes.
String tui_text_string(const TuiText *text);
// tui_text_set replaces the text with as many whole characters of string as
// fit, the cursor at the end. string may be a part of the text itself.
void tui_text_set(TuiText *text, String string);
void tui_text_clear(TuiText *text);
// tui_text_insert puts string at the cursor and moves the cursor past it, or
// returns false and changes nothing when it does not all fit.
bool tui_text_insert(TuiText *text, String string);
// tui_text_paste is tui_text_insert for text from the clipboard: each line
// ending becomes a newline, or a space unless multiline, a tab becomes a
// space, and other controls are left out.
bool tui_text_paste(TuiText *text, String pasted, bool multiline);
// tui_text_delete removes the bytes from start to end, two offsets between
// characters, and leaves the cursor there.
void tui_text_delete(TuiText *text, size_t start, size_t end);

// Offsets in text from at: the start of the word before it and the end of
// the word after it, a word being a run of anything but spaces and newlines,
// and the start and end of its line.
size_t tui_text_word_start(String text, size_t at);
size_t tui_text_word_end(String text, size_t at);
size_t tui_text_line_start(String text, size_t at);
size_t tui_text_line_end(String text, size_t at);

// TuiTextEdit is what tui_text_key did: nothing, as the key edits no text;
// took it; or took it and inserted nothing, as the text is full.
typedef enum TuiTextEdit { TUI_TEXT_IGNORED, TUI_TEXT_TAKEN, TUI_TEXT_FULL } TuiTextEdit;

// tui_text_key edits text as readline does. Typing inserts. Left and right
// move by character, and with ctrl or alt, as alt-b and alt-f, by word; home
// and end, or ctrl-a and ctrl-e, go to the ends of the line. Backspace and
// delete remove a character, ctrl-w or alt-backspace and alt-d a word, and
// ctrl-k the rest of the line, or at its end the newline.
TuiTextEdit tui_text_key(TuiText *text, const Event *event);

// TuiTextRow is a row of wrapped text: the bytes from start to end, without
// the newline that may follow.
typedef struct TuiTextRow {
    size_t start;
    size_t end;
} TuiTextRow;

// TuiTextLayout is text wrapped into count rows, at least one, and where the
// cursor shows: after a full last row that is the column past it, so draw
// with one column more than the text is wrapped to.
typedef struct TuiTextLayout {
    TuiTextRow *rows;
    size_t count;
    size_t cursor_row;
    int cursor_column;
} TuiTextLayout;

// tui_text_layout wraps text, in arena, at each newline and before a
// character that would pass columns.
TuiTextLayout tui_text_layout(Arena *arena, String text, size_t cursor, int columns);
// tui_text_offset_at is the offset of the character in row that column falls
// on, or the row's end, or in a row that wraps its last character.
size_t tui_text_offset_at(String text, TuiTextLayout layout, size_t row, int column);
// tui_text_move_row moves the cursor a row up for a negative direction, or
// down, in the text wrapped to columns, or returns false on the first or last.
bool tui_text_move_row(TuiText *text, Arena *scratch, int columns, int direction);
