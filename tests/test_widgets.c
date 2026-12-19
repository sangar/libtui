// Step 4: the widgets. Included by main.c.

// Picks records what a list told its callbacks.
typedef struct {
    size_t changed;
    size_t activated;
    unsigned changes;
    unsigned activations;
} Picks;

// letter_row paints row as a letter after the selection marker.
static void letter_row(Canvas *canvas, size_t row, bool selected, const void *state)
{
    canvas_glyph(canvas, 2, 0, 'a' + (uint32_t)row, TUI_TEST_INK, 0);
}

static void heading(Canvas *canvas, const void *state)
{
    canvas_text(canvas, 2, 0, S("head"), TUI_TEST_INK, 0);
}

static void record_change(Element list, size_t row, void *state)
{
    Picks *picks = state;
    picks->changed = row;
    picks->changes++;
}

static void record_activation(Element list, size_t row, void *state)
{
    Picks *picks = state;
    picks->activated = row;
    picks->activations++;
}

// letter_list is a bordered list of count letters under a header, showing 4 rows.
static Element letter_list(Test *test, Fixture *f, size_t count, Picks *picks)
{
    Element list = tui_list_create(f->ui, (ElementSpec){ .height = tui_cells(7), .border = BORDER_NORMAL },
                                   (TuiListSpec){ .count = count, .paint_row = letter_row, .paint_header = heading,
                                                  .changed = record_change, .activate = record_activation,
                                                  .state = picks });
    check(test, element_add(f->root, list, nullptr) == ERR_OK, "add the list");
    frame(f);
    return list;
}

static void test_list_keys(Test *test)
{
    Fixture f = fixture_start(12, 8);
    Picks picks = { 0 };
    Element list = letter_list(test, &f, 26, &picks);
    check(test, glyph_at(&f, 3, 1) == 'h' && glyph_at(&f, 3, 2) == 'a', "the header stays above the first row");
    check(test, glyph_at(&f, 1, 2) == U'▎', "the selection marker is on the first row");
    for (int i = 0; i < 5; i++) {
        tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_DOWN });
    }
    frame(&f);
    check(test, tui_list_selected(list) == 5 && picks.changed == 5 && picks.changes == 5, "down moves and tells");
    check(test, glyph_at(&f, 3, 2) == 'c' && glyph_at(&f, 3, 5) == 'f', "the rows follow the selection");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_CHAR, .codepoint = 'G', .base = 'G' });
    frame(&f);
    check(test, tui_list_selected(list) == 25 && glyph_at(&f, 3, 5) == 'z', "G goes to the last row");
    check(test, glyph_at(&f, 11, 5) == U'█' && glyph_at(&f, 11, 4) == U'┃', "the thumb is at the bottom");
    check(test, tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_ENTER }) && picks.activated == 25,
          "Enter activates the selection");
    check(test, !tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_CHAR, .codepoint = 'x', .base = 'x' }),
          "a key that is not the list's goes on");
    tui_list_set_count(list, 3);
    check(test, tui_list_selected(list) == 2, "fewer rows keep the selection on one");
    fixture_end(&f);
}

static void test_list_pointer(Test *test)
{
    Fixture f = fixture_start(12, 8);
    Picks picks = { 0 };
    Element list = letter_list(test, &f, 26, &picks);
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_MOUSE, .mouse = MOUSE_PRESS, .x = 4, .y = 4 });
    check(test, tui_list_selected(list) == 2 && picks.activations == 0, "a click selects the row under it");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_MOUSE, .mouse = MOUSE_PRESS, .x = 4, .y = 4 });
    check(test, picks.activations == 1 && picks.activated == 2, "a click on the selection activates it");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_MOUSE, .mouse = MOUSE_WHEEL_DOWN, .x = 4, .y = 4 });
    check(test, tui_list_selected(list) == 3, "the wheel moves the selection");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_MOUSE, .mouse = MOUSE_PRESS, .x = 4, .y = 1 });
    check(test, tui_list_selected(list) == 3, "a click on the header selects nothing");
    fixture_end(&f);
}

static void test_list_options(Test *test)
{
    Fixture f = fixture_start(12, 5);
    Element list = tui_list_create(f.ui, (ElementSpec){ 0 },
                                   (TuiListSpec){ .count = 26, .paint_row = letter_row, .margin = 2,
                                                  .whole_pages = true, .wrap = true });
    check(test, element_add(f.root, list, nullptr) == ERR_OK, "add the list");
    frame(&f);
    for (int i = 0; i < 3; i++) {
        tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_DOWN });
    }
    check(test, tui_list_selected(list) == 3 && tui_list_first(list) == 1, "two rows stay in view below");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_PAGE_DOWN });
    check(test, tui_list_selected(list) == 8 && tui_list_first(list) == 6, "a page is every row that shows");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_UP });
    check(test, tui_list_first(list) == 5, "two rows stay in view above");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_HOME });
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_UP });
    check(test, tui_list_selected(list) == 25 && tui_list_first(list) == 21, "up from the first row wraps to the last");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_DOWN });
    check(test, tui_list_selected(list) == 0 && tui_list_first(list) == 0, "and down from the last to the first");
    screen_resize(f.screen, 12, 2);
    frame(&f);
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_DOWN });
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_DOWN });
    check(test, tui_list_selected(list) == 2 && tui_list_first(list) == 1, "two rows have no room for a margin");
    fixture_end(&f);
}

// letter_height is 1, 2 or 3 lines, by row.
static int letter_height(size_t row, int width, const void *state)
{
    return (int)(row % 3) + 1;
}

// tall_row paints row as a letter on each of its lines, and the line's number after it.
static void tall_row(Canvas *canvas, size_t row, bool selected, const void *state)
{
    for (int y = 0; y < canvas_size(canvas).height; y++) {
        canvas_glyph(canvas, 2, y, 'a' + (uint32_t)row, TUI_TEST_INK, 0);
        canvas_glyph(canvas, 3, y, '1' + (uint32_t)y, TUI_TEST_INK, 0);
    }
}

// shows_line is whether line y of a bordered list shows line number of row letter.
static bool shows_line(Fixture *f, int y, char letter, char number)
{
    return glyph_at(f, 3, y) == (uint32_t)letter && glyph_at(f, 4, y) == (uint32_t)number;
}

static void test_list_heights(Test *test)
{
    Fixture f = fixture_start(12, 6);
    Element list = tui_list_create(f.ui, (ElementSpec){ .border = BORDER_NORMAL },
                                   (TuiListSpec){ .count = 26, .paint_row = tall_row, .height = letter_height });
    check(test, element_add(f.root, list, nullptr) == ERR_OK, "add the list");
    frame(&f);
    check(test, glyph_at(&f, 3, 1) == 'a' && glyph_at(&f, 3, 2) == 'b' && glyph_at(&f, 3, 3) == 'b' &&
                    glyph_at(&f, 3, 4) == 'c',
          "each row takes its lines, and one cut at the bottom shows its first");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_DOWN });
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_DOWN });
    frame(&f);
    check(test, shows_line(&f, 1, 'b', '2') && shows_line(&f, 2, 'c', '1') && shows_line(&f, 4, 'c', '3'),
          "the list scrolls only as far as the selected row needs");
    check(test, glyph_at(&f, 1, 1) != U'▎' && glyph_at(&f, 1, 2) == U'▎' && glyph_at(&f, 1, 4) == U'▎',
          "the marker runs down every line of the selection");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_MOUSE, .mouse = MOUSE_PRESS, .x = 4, .y = 1 });
    check(test, tui_list_selected(list) == 1, "a click selects the row on its line");
    tui_list_select(list, 2);
    screen_resize(f.screen, 12, 4);
    frame(&f);
    check(test, glyph_at(&f, 3, 1) == 'c' && glyph_at(&f, 3, 2) == 'c', "a row taller than the list shows its first lines");
    fixture_end(&f);
}

// odd_rows_tall makes every second row six lines high, the rest one.
static int odd_rows_tall(size_t row, int width, const void *state)
{
    return row % 2 == 1 ? 6 : 1;
}

static void press_key(Fixture *f, Key key)
{
    tui_dispatch(f->ui, f->scratch, &(Event){ .key = key });
    frame(f);
}

static void test_list_tall_rows(Test *test)
{
    Fixture f = fixture_start(12, 6);
    Element list = tui_list_create(f.ui, (ElementSpec){ .border = BORDER_NORMAL },
                                   (TuiListSpec){ .count = 4, .paint_row = tall_row, .height = odd_rows_tall });
    check(test, element_add(f.root, list, nullptr) == ERR_OK, "add the list");
    frame(&f);
    press_key(&f, KEY_DOWN);
    check(test, shows_line(&f, 1, 'b', '1') && shows_line(&f, 4, 'b', '4'),
          "entering a row taller than the list from above shows its first lines");
    press_key(&f, KEY_DOWN);
    check(test, tui_list_selected(list) == 1 && shows_line(&f, 1, 'b', '2'), "down scrolls it a line, keeping it selected");
    press_key(&f, KEY_PAGE_DOWN);
    check(test, shows_line(&f, 1, 'b', '3') && shows_line(&f, 4, 'b', '6'), "page down scrolls a page, as far as its end");
    press_key(&f, KEY_DOWN);
    check(test, tui_list_selected(list) == 2 && shows_line(&f, 3, 'b', '6') && shows_line(&f, 4, 'c', '1'),
          "past its end, down selects the next row");
    press_key(&f, KEY_UP);
    check(test, tui_list_selected(list) == 1 && shows_line(&f, 1, 'b', '3') && shows_line(&f, 4, 'b', '6'),
          "entering it from below shows its last lines");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_MOUSE, .mouse = MOUSE_WHEEL_UP, .x = 4, .y = 2 });
    frame(&f);
    check(test, tui_list_selected(list) == 1 && shows_line(&f, 1, 'b', '2'), "the wheel scrolls it too");
    press_key(&f, KEY_END);
    check(test, tui_list_selected(list) == 3 && shows_line(&f, 1, 'd', '3') && shows_line(&f, 4, 'd', '6'),
          "the last row shows its end");
    fixture_end(&f);
}

// Click is where the last click on a row was.
typedef struct Click {
    size_t row;
    int x;
    int y;
} Click;

static void note_click(Element list, size_t row, int x, int y, void *state)
{
    *(Click *)state = (Click){ row, x, y };
}

static void test_list_scrolls(Test *test)
{
    Fixture f = fixture_start(12, 6);
    Click click = { SIZE_MAX, -1, -1 };
    Element list = tui_list_create(f.ui, (ElementSpec){ .border = BORDER_NORMAL },
                                   (TuiListSpec){ .count = 4, .paint_row = tall_row, .height = odd_rows_tall,
                                                  .click = note_click, .state = &click, .scroll = true });
    check(test, element_add(f.root, list, nullptr) == ERR_OK, "add the list");
    frame(&f);
    check(test, shows_line(&f, 1, 'd', '3') && shows_line(&f, 4, 'd', '6') && tui_list_selected(list) == 3 &&
                    glyph_at(&f, 1, 4) != U'▎',
          "a scrolling list shows its last line, and the row it is in counts as selected, unmarked");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_MOUSE, .mouse = MOUSE_PRESS, .x = 4, .y = 2 });
    check(test, click.row == 3 && click.x == 3 && click.y == 3, "a click on a row says where in the row it was");
    press_key(&f, KEY_UP);
    check(test, shows_line(&f, 1, 'd', '2') && shows_line(&f, 4, 'd', '5'), "up scrolls a line");
    tui_list_set_count(list, 5);
    frame(&f);
    check(test, shows_line(&f, 1, 'd', '2'), "a row added leaves a list scrolled up where it was");
    press_key(&f, KEY_END);
    tui_list_set_count(list, 6);
    frame(&f);
    check(test, shows_line(&f, 1, 'f', '3') && shows_line(&f, 4, 'f', '6'), "at its end, the list follows rows added");
    press_key(&f, KEY_HOME);
    check(test, shows_line(&f, 1, 'a', '1') && shows_line(&f, 4, 'b', '3') && tui_list_selected(list) == 1,
          "home shows the first line");
    tui_list_select(list, 2);
    frame(&f);
    check(test, shows_line(&f, 1, 'b', '4') && shows_line(&f, 4, 'c', '1') && tui_list_selected(list) == 2,
          "selecting a row puts its last line at the bottom");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_MOUSE, .mouse = MOUSE_WHEEL_DOWN, .x = 4, .y = 2 });
    frame(&f);
    check(test, shows_line(&f, 1, 'c', '1') && shows_line(&f, 4, 'd', '3'), "the wheel scrolls three lines");
    press_key(&f, KEY_PAGE_DOWN);
    check(test, shows_line(&f, 1, 'd', '3') && shows_line(&f, 4, 'd', '6'), "page down scrolls all but a line");
    fixture_end(&f);
}

// chat_line paints a styled message wrapped in its row, marking "pie".
static void chat_line(Canvas *canvas, size_t row, bool selected, const void *state)
{
    const char *const *lines = state;
    canvas_wrapped(canvas, (Rect){ 2, 0, canvas_size(canvas).width - 2, canvas_size(canvas).height }, 0, S(lines[row]),
                   S("pie"));
}

static int chat_line_height(size_t row, int width, const void *state)
{
    const char *const *lines = state;
    return wrapped_rows(S(lines[row]), width - 2);
}

static void test_list_from_bottom(Test *test)
{
    Fixture f = fixture_in(14, 7, COLOR_DEPTH_TRUE);
    tui_set_theme(f.ui, &TEST_THEME);
    static const char *const lines[] = { "\x1b[1mOla\x1b[0m Hi", "Kari Apple pie, please" };
    Element list = tui_list_create(f.ui, (ElementSpec){ .border = BORDER_NORMAL },
                                   (TuiListSpec){ .count = 2, .paint_row = chat_line, .height = chat_line_height,
                                                  .state = (void *)lines, .from_bottom = true });
    check(test, element_add(f.root, list, nullptr) == ERR_OK, "add the list");
    frame(&f);
    check_str(test, row_text(&f, 1), S("│            │"), "rows that do not fill the list leave its top blank");
    check_str(test, row_text(&f, 2), S("│▎ Ola Hi    │"), "and sit at its bottom");
    check_str(test, row_text(&f, 4), S("│   pie, plea│"), "a row's styled text wraps in it");
    check(test, (screen_cell(f.screen, 3, 2)->attrs & ATTR_BOLD) != 0 &&
                    rgb_equal(screen_cell(f.screen, 4, 4)->bg, TEST_THEME.highlight) &&
                    !rgb_equal(screen_cell(f.screen, 7, 4)->bg, TEST_THEME.highlight),
          "in its styles, the search marked");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_MOUSE, .mouse = MOUSE_PRESS, .x = 4, .y = 4 });
    check(test, tui_list_selected(list) == 1, "a click selects the row on its line");
    fixture_end(&f);
}

static void test_list_of_none_and_one(Test *test)
{
    Fixture f = fixture_start(12, 5);
    Picks picks = { 0 };
    Element list = tui_list_create(f.ui, (ElementSpec){ 0 },
                                   (TuiListSpec){ .paint_row = letter_row, .changed = record_change,
                                                  .activate = record_activation, .state = &picks, .margin = 2, .wrap = true });
    check(test, element_add(f.root, list, nullptr) == ERR_OK, "add the list");
    for (size_t count = 0; count < 2; count++) {
        tui_list_set_count(list, count);
        frame(&f);
        for (TuiListMove move = TUI_LIST_UP; move <= TUI_LIST_LAST; move++) {
            tui_list_move(list, move);
        }
        check(test, tui_list_selected(list) == 0 && tui_list_first(list) == 0 && picks.changes == 0, "nowhere to move");
        check(test, tui_list_move(list, TUI_LIST_ACTIVATE) == (count == 1) && picks.activations == count,
              "only a row activates");
    }
    fixture_end(&f);
}

// filter_keys leaves every letter for a filter.
static TuiListMove filter_keys(const Event *event, const void *state)
{
    return event->key == KEY_DOWN ? TUI_LIST_DOWN : event->key == KEY_TAB ? TUI_LIST_ACTIVATE : TUI_LIST_NOTHING;
}

static void test_list_plain(Test *test)
{
    Fixture f = fixture_start(12, 4);
    Picks picks = { 0 };
    Element list = tui_list_create(f.ui, (ElementSpec){ 0 },
                                   (TuiListSpec){ .count = 3, .paint_row = letter_row, .activate = record_activation,
                                                  .keys = filter_keys, .state = &picks, .plain = true });
    check(test, element_add(f.root, list, nullptr) == ERR_OK, "add the list");
    frame(&f);
    check(test, glyph_at(&f, 0, 0) == ' ' && glyph_at(&f, 2, 0) == 'a', "no marker beside the selected row");
    Event letter = char_of('j');
    check(test, !tui_dispatch(f.ui, f.scratch, &letter) && tui_list_selected(list) == 0, "a letter goes on");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_DOWN });
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_TAB });
    check(test, picks.activated == 1 && picks.activations == 1, "its own keys move and activate");
    check(test, tui_list_move(list, TUI_LIST_LAST) && tui_list_selected(list) == 2, "a move needs no key or focus");
    check(test, !tui_list_move(list, TUI_LIST_NOTHING), "and nothing is no move");
    fixture_end(&f);
}

static void test_hints_drop_from_the_end(Test *test)
{
    Fixture f = fixture_start(16, 1);
    TuiHint hints[] = { { S("a"), S("one") }, { S("b"), S("two") }, { S("c"), S("three") } };
    Element line = tui_hints_create(f.ui, (ElementSpec){ .position = TUI_ABSOLUTE }, hints, countof(hints));
    check(test, element_add(f.root, line, nullptr) == ERR_OK, "add the hints");
    frame(&f);
    check_str(test, row_text(&f, 0), S("a one  b two    "), "the third does not fit and is left out");
    tui_hints_set(line, hints + 2, 1);
    frame(&f);
    check_str(test, row_text(&f, 0), S("c three         "), "other hints replace them");
    fixture_end(&f);
}

static bool take_x(Element dialog, const Event *event, void *state)
{
    unsigned *taken = state;
    bool x = event->key == KEY_CHAR && event->codepoint == 'x';
    *taken += x ? 1 : 0;
    return x;
}

static void test_dialog(Test *test)
{
    Fixture f = fixture_in(20, 9, COLOR_DEPTH_TRUE);
    tui_set_theme(f.ui, &TEST_THEME);
    Element before = add(test, f.root, (ElementSpec){ .height = tui_cells(1), .focusable = true });
    unsigned taken = 0;
    Element dialog = tui_dialog_create(f.ui, (TuiDialogSpec){ .title = S("d"), .width = tui_cells(8),
                                                              .height = tui_cells(5), .shade = 0.5,
                                                              .event = take_x, .state = &taken });
    check(test, element_add(f.root, dialog, nullptr) == ERR_OK, "add the dialog");
    check(test, tui_present(dialog, nullptr) == ERR_OK, "present it");
    frame(&f);
    check(test, rgb_equal(screen_cell(f.screen, 0, 8)->bg, rgb_scale(TEST_THEME.background, 0.5)),
          "the backdrop shades what lies under it");
    check(test, rgb_equal(screen_cell(f.screen, 8, 4)->bg, TEST_THEME.surface), "the panel is on the surface");
    check(test, element_equal(tui_focused(f.ui), tui_dialog_panel(dialog)) && glyph_at(&f, 6, 2) == U'╭' &&
                    rgb_equal(fg_at(&f, 6, 2), TEST_THEME.focus),
          "the panel has focus and shows it");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_CHAR, .codepoint = 'x', .base = 'x' });
    check(test, taken == 1 && element_is_live(tui_presented(f.ui)), "its event hears keys first");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_ESCAPE });
    check(test, !element_is_live(tui_presented(f.ui)) && element_equal(tui_focused(f.ui), before),
          "Escape dismisses it and focus goes back");
    fixture_end(&f);
}

static void test_toast(Test *test)
{
    Fixture f = fixture_in(30, 6, COLOR_DEPTH_TRUE);
    tui_set_theme(f.ui, &TEST_THEME);
    Element toast = tui_toast_create(f.ui);
    check(test, element_add(f.root, toast, nullptr) == ERR_OK, "add the toast");
    tui_set_time(f.ui, 5000);
    tui_toast_show(toast, S("saved"));
    frame(&f);
    check(test, glyph_at(&f, 22, 4) == 's' && tui_animating(f.ui), "it shows at the bottom right, animating");
    check(test, rgb_equal(screen_cell(f.screen, 22, 4)->bg, TEST_THEME.background), "it starts as the background");
    tui_set_time(f.ui, 6000);
    check(test, frame(&f), "time moves it on");
    check(test, rgb_equal(screen_cell(f.screen, 22, 4)->bg, TEST_THEME.surface), "then stands on the surface");
    tui_set_time(f.ui, 5000 + TUI_TOAST_MS);
    frame(&f);
    check(test, glyph_at(&f, 22, 4) == ' ' && !tui_animating(f.ui), "and leaves");
    tui_set_time(f.ui, 9000);
    check(test, !frame(&f), "nothing changes with time after");
    fixture_end(&f);
}

static void record_text(Element field, String text, void *state)
{
    *(unsigned *)state += 1;
}

static void test_field(Test *test)
{
    Fixture f = fixture_start(6, 1);
    unsigned changes = 0;
    Element field = tui_field_create(f.ui, (ElementSpec){ 0 },
                                     (TuiFieldSpec){ .capacity = 8, .changed = record_text, .state = &changes });
    check(test, element_add(f.root, field, nullptr) == ERR_OK, "add the field");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_CHAR, .codepoint = U'ø', .base = U'ø' });
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_PASTE, .raw = S("\x1b[200~l\ne\x1b[201~") });
    check_str(test, tui_field_text(field), S("øle"), "typing and a paste go on the end, without controls");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_PASTE, .raw = S("\x1b[200~abcdef\x1b[201~") });
    check_str(test, tui_field_text(field), S("øleabcd"), "as much as fits");
    frame(&f);
    check_str(test, row_text(&f, 0), S("eabcd█"), "the end shows, with the cursor after it");
    for (int i = 0; i < 5; i++) {
        tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_BACKSPACE });
    }
    check_str(test, tui_field_text(field), S("øl"), "Backspace takes back whole characters");
    check(test, changes == 8, "each edit is told");
    check(test, !tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_ENTER }), "Enter goes on");
    fixture_end(&f);
}

static void test_field_keeps_characters_whole(Test *test)
{
    Fixture f = fixture_start(4, 1);
    Element field = tui_field_create(f.ui, (ElementSpec){ 0 }, (TuiFieldSpec){ .capacity = 32 });
    check(test, element_add(f.root, field, nullptr) == ERR_OK, "add the field");
    tui_field_set_text(field, S("👋🏽👋🏽c"));
    frame(&f);
    check_str(test, row_text(&f, 0), S("👋🏽c█"), "the end that fits starts at a whole emoji");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_BACKSPACE });
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_BACKSPACE });
    check_str(test, tui_field_text(field), S("👋🏽"), "Backspace takes one with its skin tone");
    fixture_end(&f);
}

// numbered_log is a buffer of count lines, "line 0" on.
static LogBuffer *numbered_log(int count)
{
    LogBuffer *log = logbuf_create(100, 1 << 16);
    for (int i = 0; i < count; i++) {
        char line[32];
        snprintf(line, sizeof line, "line %d\n", i);
        logbuf_write(log, S(line));
    }
    return log;
}

// log_view adds a bordered view of log from position, showing 3 rows. It
// takes focus, so its border is heavy where no colour shows.
static Element log_view(Test *test, Fixture *f, LogBuffer *log, TuiLogPosition *position)
{
    Element view = tui_log_create(f->ui, (ElementSpec){ .height = tui_cells(5), .border = BORDER_NORMAL });
    check(test, element_add(f->root, view, nullptr) == ERR_OK, "add the view");
    tui_log_show(view, log, position);
    frame(f);
    return view;
}

static void test_log_follows_and_holds(Test *test)
{
    Fixture f = fixture_start(20, 5);
    LogBuffer *log = numbered_log(10);
    TuiLogPosition position = { 0 };
    Element view = log_view(test, &f, log, &position);
    check_str(test, row_text(&f, 3), S("┃ line 9           █"), "it follows the newest line, the thumb at the end");
    tui_log_scroll(view, -2);
    logbuf_write(log, S("line 10\n"));
    frame(&f);
    check(test, position.held && position.anchor == 7, "scrolling back holds");
    check_str(test, row_text(&f, 3), S("┃ line 7           ┃"), "and new lines leave it be");
    tui_dispatch(f.ui, f.scratch, &(Event){ .key = KEY_CHAR, .codepoint = 'g', .base = 'g' });
    frame(&f);
    check_str(test, row_text(&f, 1), S("┃ line 0           █"), "g goes to the oldest line, at the top");
    check(test, position.held && position.anchor == 2, "held at the last line that shows");
    tui_log_scroll(view, 100);
    check(test, !position.held, "reaching the newest line follows again");
    logbuf_destroy(log);
    fixture_end(&f);
}

static void test_log_search(Test *test)
{
    Fixture f = fixture_in(20, 5, COLOR_DEPTH_TRUE);
    tui_set_theme(f.ui, &TEST_THEME);
    LogBuffer *log = logbuf_create(100, 1 << 16);
    logbuf_write(log, S("apple\nBanana\n\x1b[31mcherry\x1b[0m\nApple pie\n"));
    TuiLogPosition position = { 0 };
    Element view = log_view(test, &f, log, &position);
    tui_log_search(view, S("aPPle"), true);
    frame(&f);
    check_str(test, row_text(&f, 2), S("│ apple            ┃"), "filtering shows only the lines with the search; the thumb counts them all");
    check_str(test, row_text(&f, 3), S("│ Apple pie        ┃"), "ignoring case");
    check(test, rgb_equal(screen_cell(f.screen, 2, 3)->bg, TEST_THEME.highlight) &&
                    rgb_equal(screen_cell(f.screen, 7, 3)->bg, TEST_THEME.background),
          "the search is marked where it shows");
    tui_log_search(view, S("apple"), false);
    check(test, tui_log_find(view, f.scratch, true) && position.held && position.anchor == 0,
          "finding an older match holds on it");
    check(test, !tui_log_find(view, f.scratch, true), "there is none older");
    logbuf_write(log, S("\x1b[32mpa" RING "\x1b[0m " FAMILY " pa\n"));
    tui_log_search(view, S("A" RING), false);
    tui_log_scroll(view, 100);
    frame(&f);
    check(test, rgb_equal(screen_cell(f.screen, 3, 3)->bg, TEST_THEME.highlight) &&
                    rgb_equal(screen_cell(f.screen, 9, 3)->bg, TEST_THEME.background),
          "it marks a letter with its accent, and not one without");
    logbuf_destroy(log);
    fixture_end(&f);
}

static void test_log_ansi_in_the_theme(Test *test)
{
    Fixture f = fixture_in(20, 5, COLOR_DEPTH_TRUE);
    tui_set_theme(f.ui, &TEST_THEME);
    LogBuffer *log = logbuf_create(100, 1 << 16);
    logbuf_write(log, S("\x1b[31mred\x1b[0m\n"));
    TuiLogPosition position = { 0 };
    log_view(test, &f, log, &position);
    check_str(test, row_text(&f, 3), S("│ red              │"), "the newest line at the bottom");
    check(test, rgb_equal(screen_cell(f.screen, 2, 3)->fg, TEST_THEME.ansi[1]), "red is the theme's");
    logbuf_destroy(log);
    fixture_end(&f);
}

static void test_log_placeholder_and_cursor(Test *test)
{
    Fixture f = fixture_start(20, 5);
    LogBuffer *log = logbuf_create(100, 1 << 16);
    TuiLogPosition position = { 0 };
    Element view = log_view(test, &f, log, &position);
    tui_log_set_placeholder(view, S("empty"));
    frame(&f);
    check_str(test, row_text(&f, 2), S("┃      empty       ┃"), "an empty log shows the placeholder");
    logbuf_write(log, S("> "));
    tui_log_set_cursor(view, true);
    frame(&f);
    check_str(test, row_text(&f, 3), S("┃ > █              ┃"), "a cursor follows the line being written");
    check(test, tui_animating(f.ui), "and blinks");
    logbuf_destroy(log);
    fixture_end(&f);
}
