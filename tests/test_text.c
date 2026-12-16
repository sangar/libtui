// The text buffer. Included by main.c.

enum { TEXT_CAPACITY = 64 };

static TuiText text_of_string(Test *test, const char *string, size_t cursor)
{
    TuiText text = { .bytes = arena_push(test->arena, TEXT_CAPACITY), .capacity = TEXT_CAPACITY };
    memset(text.bytes, 0, TEXT_CAPACITY);
    tui_text_set(&text, S(string));
    text.cursor = cursor;
    return text;
}

static void test_text_edits(Test *test)
{
    TuiText text = text_of_string(test, "fix bug", 4);
    check(test, tui_text_insert(&text, S("the ")) && text.cursor == 8, "insert at the cursor");
    check_str(test, tui_text_string(&text), S("fix the bug"), "what follows moves along");
    text.capacity = text.len + 1;
    check(test, !tui_text_insert(&text, S("å")) && text.len == 11 && text.cursor == 8, "text that does not fit changes nothing");
    tui_text_delete(&text, 4, 8);
    check_str(test, tui_text_string(&text), S("fix bug"), "delete a range");
    bool cleared = true;
    for (size_t i = text.len; i < text.capacity; i++) {
        cleared = cleared && text.bytes[i] == 0;
    }
    check(test, cleared && text.cursor == 4, "deleted bytes are zeroed and the cursor is where they were");
    text.capacity = 8;
    tui_text_set(&text, S("blåbær👋🏽"));
    check_str(test, tui_text_string(&text), S("blåbær"), "a set text is cut between characters");
}

static void test_text_pastes(Test *test)
{
    TuiText text = text_of_string(test, "", 0);
    check(test, tui_text_paste(&text, S("a\r\nb\rc\td\x1b[31m\n"), true), "paste");
    check_str(test, tui_text_string(&text), S("a\nb\nc d[31m\n"), "line endings, tabs and controls");
    tui_text_clear(&text);
    check(test, tui_text_paste(&text, S("a\r\nb"), false), "paste on one line");
    check_str(test, tui_text_string(&text), S("a b"), "a newline is a space");
    text.capacity = 6;
    check(test, !tui_text_paste(&text, S("cdefg"), false), "a paste that does not all fit");
    check_str(test, tui_text_string(&text), S("a b"), "leaves the text as it was");
}

static void test_text_keys(Test *test)
{
    const struct {
        Event event;
        const char *text;
        size_t cursor;
    } cases[] = {
        { { .key = KEY_LEFT }, "ett to\ntre", 5 },
        { { .key = KEY_LEFT, .alt = true }, "ett to\ntre", 4 },
        { { .key = KEY_CHAR, .codepoint = 'b', .alt = true }, "ett to\ntre", 4 },
        { { .key = KEY_RIGHT }, "ett to\ntre", 7 },
        { { .key = KEY_RIGHT, .ctrl = true }, "ett to\ntre", 10 },
        { { .key = KEY_HOME }, "ett to\ntre", 0 },
        { { .key = KEY_CHAR, .codepoint = 'e', .ctrl = true }, "ett to\ntre", 6 },
        { { .key = KEY_BACKSPACE }, "ett t\ntre", 5 },
        { { .key = KEY_BACKSPACE, .alt = true }, "ett \ntre", 4 },
        { { .key = KEY_CHAR, .codepoint = 'w', .ctrl = true }, "ett \ntre", 4 },
        { { .key = KEY_DELETE }, "ett totre", 6 },
        { { .key = KEY_CHAR, .codepoint = 'd', .alt = true }, "ett to", 6 },
        { { .key = KEY_CHAR, .codepoint = 'k', .ctrl = true }, "ett totre", 6 },
        { { .key = KEY_CHAR, .codepoint = U'ø' }, "ett toø\ntre", 8 },
    };
    for (size_t i = 0; i < countof(cases); i++) {
        TuiText text = text_of_string(test, "ett to\ntre", 6);
        check(test, tui_text_key(&text, &cases[i].event) == TUI_TEXT_TAKEN, "the key edits");
        check_str(test, tui_text_string(&text), S(cases[i].text), "the text after it");
        check(test, text.cursor == cases[i].cursor, "the cursor after it");
    }
    TuiText text = text_of_string(test, "ett", 1);
    const Event others[] = { { .key = KEY_ENTER }, { .key = KEY_UP }, { .key = KEY_CHAR, .codepoint = 'x', .ctrl = true },
                             { .key = KEY_CHAR, .codepoint = 'x', .alt = true } };
    for (size_t i = 0; i < countof(others); i++) {
        check(test, tui_text_key(&text, &others[i]) == TUI_TEXT_IGNORED && text.len == 3, "any other key is the application's");
    }
    text.capacity = 3;
    Event typed = char_of('x');
    check(test, tui_text_key(&text, &typed) == TUI_TEXT_FULL && text.len == 3, "a full text says so");
}

static void test_text_keeps_characters_whole(Test *test)
{
    TuiText text = text_of_string(test, "", 0);
    tui_text_insert(&text, S("a\xCC\x8A👨\xE2\x80\x8D👧x"));
    Event left = key_of(KEY_LEFT);
    tui_text_key(&text, &left);
    tui_text_key(&text, &left);
    check(test, text.cursor == 3, "left steps over a joined emoji");
    Event backspace = key_of(KEY_BACKSPACE);
    tui_text_key(&text, &backspace);
    check_str(test, tui_text_string(&text), S("👨\xE2\x80\x8D👧x"), "backspace takes a decomposed å whole");
    tui_text_set(&text, S("🇳x🇴"));
    tui_text_delete(&text, 4, 5);
    check(test, text.cursor == 8, "halves that meet become one flag, with the cursor after it");
}

static void test_text_wraps(Test *test)
{
    String text = S("abcdef\n日本x");
    TuiTextLayout end = tui_text_layout(test->arena, text, text.len, 5);
    check(test, end.count == 3 && end.rows[0].start == 0 && end.rows[0].end == 5 && end.rows[1].start == 5 &&
                    end.rows[1].end == 6 && end.rows[2].start == 7 && end.rows[2].end == text.len,
          "rows end where the next character does not fit, and at newlines");
    check(test, end.cursor_row == 2 && end.cursor_column == 5, "the cursor is in the column after a full row");
    TuiTextLayout boundary = tui_text_layout(test->arena, text, 5, 5);
    check(test, boundary.cursor_row == 1 && boundary.cursor_column == 0, "where a row wraps it starts the next");
    TuiTextLayout wide = tui_text_layout(test->arena, S("日本語"), 0, 5);
    check(test, wide.count == 2 && wide.rows[0].end == 6, "a wide character is not split across the edge");
    TuiTextLayout joined = tui_text_layout(test->arena, S("ab👋🏽"), 0, 3);
    check(test, joined.count == 2 && joined.rows[0].end == 2, "nor is an emoji from its skin tone");
    TuiTextLayout fits = tui_text_layout(test->arena, S("ab👋🏽"), strlen("ab👋🏽"), 4);
    check(test, fits.count == 1 && fits.cursor_column == 4, "which takes the two columns it is drawn in");
    check(test, tui_text_offset_at(text, end, 0, 9) == 4 && tui_text_offset_at(text, end, 1, 9) == 6 &&
                    tui_text_offset_at(text, end, 2, 1) == 7 && tui_text_offset_at(text, end, 2, 2) == 10,
          "a column falls on a character, at most the last of a row that wraps");
    TuiTextLayout empty = tui_text_layout(test->arena, S(""), 0, 5);
    check(test, empty.count == 1 && empty.cursor_row == 0 && empty.cursor_column == 0, "no text is one row");
    TuiText moving = text_of_string(test, "abcdef\n日本x", 2);
    check(test, !tui_text_move_row(&moving, test->arena, 5, -1) && moving.cursor == 2, "there is no row above the first");
    check(test, tui_text_move_row(&moving, test->arena, 5, 1) && moving.cursor == 6 &&
                    tui_text_move_row(&moving, test->arena, 5, 1) && moving.cursor == 7 &&
                    !tui_text_move_row(&moving, test->arena, 5, 1),
          "down goes row by row, as near the column as each allows");
}
