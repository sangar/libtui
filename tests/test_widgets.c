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
