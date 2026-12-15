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
