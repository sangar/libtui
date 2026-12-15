// Step 3: composition, checked cell by cell. Included by main.c.

static void test_equal_z_later_on_top(Test *test)
{
    Fixture f = fixture_start(20, 8);
    ElementSpec box = { .position = TUI_ABSOLUTE, .width = tui_cells(6), .height = tui_cells(4),
                        .border = BORDER_NORMAL, .opaque = true };
    Element first = add(test, f.root, box);
    box.x = 3;
    box.y = 1;
    add(test, f.root, box);
    frame(&f);
    check(test, glyph_at(&f, 3, 1) == U'┌', "the later sibling's corner is on top");
    element_set_z(first, 1);
    frame(&f);
    check(test, glyph_at(&f, 3, 1) == ' ' && glyph_at(&f, 5, 1) == U'│', "raising the first puts it on top");
    fixture_end(&f);
}

// scribble draws as a paint callback with libtui's screen calls in its own coordinates.
static void scribble(Canvas *canvas, const void *state)
{
    Screen *screen = canvas_screen(canvas);
    screen_text(screen, 0, 0, 10, S("abcdefgh"), TUI_TEST_INK, 0);
    screen_glyph(screen, screen_width(screen) - 1, 0, 'Z', TUI_TEST_INK, 0);
    screen_glyph(screen, -1, 0, 'L', TUI_TEST_INK, 0);
}

static void test_screen_in_a_paint_callback(Test *test)
{
    Fixture f = fixture_start(20, 8);
    add(test, f.root, (ElementSpec){ .position = TUI_ABSOLUTE, .x = 3, .y = 2, .width = tui_cells(6),
                                     .height = tui_cells(3), .border = BORDER_NORMAL, .opaque = true,
                                     .ops = { .paint = scribble } });
    frame(&f);
    check(test, glyph_at(&f, 4, 3) == 'a' && glyph_at(&f, 6, 3) == 'c', "text starts at the content's top-left");
    check(test, glyph_at(&f, 7, 3) == 'Z', "screen_width is the content's");
    check(test, glyph_at(&f, 3, 3) == U'│' && glyph_at(&f, 8, 3) == U'│', "nothing lands outside the content");
    check(test, screen_width(f.screen) == 20 && screen_cell(f.screen, 0, 0) != nullptr, "the whole screen after");
    fixture_end(&f);
}

// spin asks for frames, as an animation does.
static void spin(Canvas *canvas, const void *state)
{
    canvas_animate(canvas);
}

static void test_animation_asks_for_frames(Test *test)
{
    Fixture f = fixture_start(20, 8);
    Element window = add(test, f.root, (ElementSpec){ .position = TUI_ABSOLUTE, .width = tui_cells(4),
                                                      .height = tui_cells(2) });
    Element spinner = add(test, window, (ElementSpec){ .position = TUI_ABSOLUTE, .width = tui_cells(2),
                                                       .height = tui_cells(1), .ops = { .paint = spin } });
    frame(&f);
    check(test, tui_animating(f.ui), "a paint that animates asks for frames");
    element_set_offset(spinner, 10, 0);
    frame(&f);
    check(test, !tui_animating(f.ui), "clipped out of view, it stops");
    element_set_offset(spinner, 0, 0);
    frame(&f);
    check(test, tui_animating(f.ui), "back in view, it asks again");
    element_set_hidden(spinner, true);
    frame(&f);
    check(test, !tui_animating(f.ui), "hidden, it stops");
    fixture_end(&f);
}

// meter_row is a label in card A on screen row 6, which card B covers from column 37.
static Element meter_row(Test *test, Workspace w, int z)
{
    return add(test, w.card_a, (ElementSpec){ .position = TUI_ABSOLUTE, .y = 3, .height = tui_cells(1), .z = z,
                                              .text = S("AAAAAAAAAAAAAAAAAAAA") });
}

static void test_z_inside_context(Test *test)
{
    Fixture f = fixture_start(80, 24);
    Hits hits = { 0 };
    Workspace w = workspace_build(test, &f, &hits);
    meter_row(test, w, 999);
    frame(&f);
    check(test, glyph_at(&f, 30, 6) == 'A', "the row shows inside A");
    check(test, glyph_at(&f, 37, 6) == U'│' && glyph_at(&f, 40, 6) == ' ', "B covers it despite z 999");
    fixture_end(&f);
}

static void test_overlay_removal(Test *test)
{
    Fixture f = fixture_start(80, 24);
    Hits hits = { 0 };
    Workspace w = workspace_build(test, &f, &hits);
    meter_row(test, w, 0);
    frame(&f);
    check(test, glyph_at(&f, 40, 6) == ' ', "B covers the row");
    element_detach(w.card_b);
    check(test, frame(&f), "detaching B paints");
    check(test, glyph_at(&f, 40, 6) == 'A' && glyph_at(&f, 46, 6) == U'│', "A shows where B was");
    fixture_end(&f);
}

static void test_scrolled_list_border(Test *test)
{
    Fixture f = fixture_start(20, 11);
    Element list = add(test, f.root, (ElementSpec){ .border = BORDER_NORMAL, .scroller = true });
    for (int i = 0; i < 10; i++) {
        add(test, list, (ElementSpec){ .height = tui_cells(3), .border = BORDER_NORMAL, .text = S("item") });
    }
    element_set_scroll(list, 1);
    frame(&f);
    check(test, glyph_at(&f, 0, 0) == U'┌' && glyph_at(&f, 1, 0) == U'─', "the list keeps its top border");
    check(test, glyph_at(&f, 1, 1) == U'│' && glyph_at(&f, 2, 1) == 'i', "the first item shows its middle row");
    check(test, glyph_at(&f, 0, 10) == U'└' && glyph_at(&f, 1, 10) == U'─', "the list keeps its bottom border");
    fixture_end(&f);
}

static void test_text_at_overlay_edges(Test *test)
{
    Fixture f = fixture_start(30, 6);
    // "å" is decomposed here: a and a combining ring above.
    add(test, f.root, (ElementSpec){ .position = TUI_ABSOLUTE, .width = tui_cells(30), .height = tui_cells(3),
                                     .opaque = true, .text = S("æøå a\xCC\x8A 界界界界界") });
    Element overlay = add(test, f.root, (ElementSpec){ .position = TUI_ABSOLUTE, .x = 7, .width = tui_cells(6),
                                                       .height = tui_cells(1), .opaque = true });
    add(test, f.root, (ElementSpec){ .position = TUI_ABSOLUTE, .y = 4, .width = tui_cells(5), .height = tui_cells(1),
                                     .text = S("界界界") });
    frame(&f);
    check(test, glyph_at(&f, 0, 0) == U'æ' && glyph_at(&f, 1, 0) == U'ø' && glyph_at(&f, 2, 0) == U'å',
          "æøå take a column each");
    check(test, glyph_at(&f, 4, 0) == U'å' && glyph_at(&f, 5, 0) == ' ', "the decomposed å shows as one glyph");
    check(test, glyph_at(&f, 6, 0) == ' ', "the glyph cut by the overlay's left edge is blanked whole");
    check(test, glyph_at(&f, 13, 0) == ' ', "the glyph cut by the overlay's right edge is blanked whole");
    check(test, glyph_at(&f, 14, 0) == U'界', "the next glyph shows");
    check(test, glyph_at(&f, 4, 4) == ' ', "a wide glyph that does not fit the clip is skipped");
    check(test, halves_are_whole(&f), "no half glyph is left");

    element_set_offset(overlay, 20, 0);
    frame(&f);
    check(test, glyph_at(&f, 6, 0) == U'界' && glyph_at(&f, 12, 0) == U'界', "both glyphs are whole again");
    check(test, halves_are_whole(&f), "no half glyph is left after the move");
    fixture_end(&f);
}

static void test_identical_render(Test *test)
{
    Fixture f = fixture_start(80, 24);
    Hits hits = { 0 };
    workspace_build(test, &f, &hits);
    check(test, frame(&f), "the first frame paints");
    StringBuilder out = str_builder_create(f.scratch, 4096);
    screen_render(f.screen, &out);
    check(test, out.len > 0, "the first render writes");
    element_set_z(element_first_child(f.root), 0);
    check(test, !frame(&f), "setting an equal value paints nothing");
    StringBuilder again = str_builder_create(f.scratch, 64);
    screen_render(f.screen, &again);
    check(test, again.len == 0, "an identical render writes nothing");
    fixture_end(&f);
}

static void test_backdrop_dims(Test *test)
{
    Fixture f = fixture_start(20, 6);
    add(test, f.root, (ElementSpec){ .height = tui_fit(), .text = S("under") });
    Element backdrop = add(test, f.root, (ElementSpec){ .position = TUI_ABSOLUTE, .fade = 0.5 });
    add(test, backdrop, (ElementSpec){ .position = TUI_ABSOLUTE, .align_x = ALIGN_CENTER, .align_y = ALIGN_CENTER,
                                       .width = tui_cells(6), .height = tui_cells(2), .opaque = true });
    frame(&f);
    check(test, (screen_cell(f.screen, 0, 0)->attrs & ATTR_DIM) != 0, "what lies under is dimmed");
    check(test, (screen_cell(f.screen, 10, 3)->attrs & ATTR_DIM) == 0, "the dialog is not");
    fixture_end(&f);
}

static const TuiTheme TEST_THEME = {
    .background = { 0x10, 0x10, 0x10 }, .surface = { 0x20, 0x20, 0x20 }, .border = { 0x30, 0x30, 0x30 },
    .focus = { 0x00, 0x80, 0xff },      .text = { 0xe0, 0xe0, 0xe0 },    .muted = { 0x80, 0x80, 0x80 },
    .ansi[1] = { 0xc0, 0x30, 0x30 },
};

static Rgb fg_at(Fixture *f, int x, int y)
{
    return screen_cell(f->screen, x, y)->fg;
}

static void test_theme_colours(Test *test)
{
    Fixture f = fixture_in(30, 8, COLOR_DEPTH_TRUE);
    tui_set_theme(f.ui, &TEST_THEME);
    add(test, f.root, (ElementSpec){ .position = TUI_ABSOLUTE, .width = tui_cells(20), .height = tui_cells(3),
                                     .border = BORDER_NORMAL, .title = S("T"), .info = S("i"), .text = S("x") });
    Rgb own = { 0x40, 0x00, 0x00 };
    add(test, f.root, (ElementSpec){ .position = TUI_ABSOLUTE, .y = 4, .width = tui_cells(4), .height = tui_cells(3),
                                     .border = BORDER_NORMAL, .opaque = true, .background = tui_rgb(own),
                                     .border_color = tui_rgb(own) });
    add(test, f.root, (ElementSpec){ .position = TUI_ABSOLUTE, .x = 6, .y = 4, .width = tui_cells(4),
                                     .height = tui_cells(3), .border = BORDER_NORMAL, .focusable = true });
    frame(&f);
    check(test, rgb_equal(screen_cell(f.screen, 25, 0)->bg, TEST_THEME.background), "the screen is the background");
    check(test, glyph_at(&f, 3, 0) == 'T' && rgb_equal(fg_at(&f, 3, 0), TEST_THEME.text), "the title is in text");
    check(test, glyph_at(&f, 15, 0) == 'i' && rgb_equal(fg_at(&f, 15, 0), TEST_THEME.muted), "the info is muted");
    check(test, rgb_equal(fg_at(&f, 1, 1), TEST_THEME.text), "the label is in text");
    check(test, rgb_equal(fg_at(&f, 19, 2), TEST_THEME.border), "the border ends in the border colour");
    check(test, rgb_equal(screen_cell(f.screen, 1, 5)->bg, own) && rgb_equal(fg_at(&f, 3, 6), own),
          "an element's own colours show");
    check(test, glyph_at(&f, 6, 4) == U'┌' && rgb_equal(fg_at(&f, 6, 4), TEST_THEME.focus),
          "focus lights the border in the focus colour");
    fixture_end(&f);
}

static void test_border_words(Test *test)
{
    Fixture f = fixture_in(22, 3, COLOR_DEPTH_TRUE);
    tui_set_theme(f.ui, &TEST_THEME);
    Element box = add(test, f.root, (ElementSpec){ .border = BORDER_NORMAL, .title = S("T"), .info = S("i") });
    frame(&f);
    Rgb own = { 0x40, 0x00, 0x00 };
    element_set_title(box, S("Title"), tui_rgb(own));
    element_set_info(box, S("info"), (TuiColor){ 0 });
    element_set_border_color(box, tui_rgb(own));
    check(test, tui_frame(f.ui, f.scratch, f.screen), "new words paint again");
    check(test, glyph_at(&f, 3, 0) == 'T' && glyph_at(&f, 7, 0) == 'e' && rgb_equal(fg_at(&f, 3, 0), own),
          "the title shows in its colour");
    check_str(test, row_text(&f, 0), S("┌┤ Title ├──┤ info ├─┐"), "the words show");
    check(test, rgb_equal(fg_at(&f, 15, 0), TEST_THEME.muted), "the info is in the theme's colour");
    check(test, rgb_equal(fg_at(&f, 0, 2), own), "the border shows in its colour");
    element_set_title(box, S("Title"), tui_rgb(own));
    element_set_border_color(box, tui_rgb(own));
    check(test, !tui_frame(f.ui, f.scratch, f.screen), "the same words and colours are no change");
    fixture_end(&f);
}

static void test_heavy_focus(Test *test)
{
    ElementSpec spec = { .position = TUI_ABSOLUTE, .width = tui_cells(4), .height = tui_cells(3),
                         .border = BORDER_NORMAL, .focusable = true };
    Fixture unthemed = fixture_in(10, 4, COLOR_DEPTH_TRUE);
    check(test, element_focus(add(test, unthemed.root, spec), nullptr) == ERR_OK, "focus without a theme");
    frame(&unthemed);
    check(test, glyph_at(&unthemed, 0, 0) == U'┏', "without a theme");
    check(test, (screen_cell(unthemed.screen, 0, 0)->attrs & ATTR_DEFAULT_FG) != 0, "in the terminal's colour");
    fixture_end(&unthemed);

    Fixture plain = fixture_start(10, 4);
    tui_set_theme(plain.ui, &TEST_THEME);
    check(test, element_focus(add(test, plain.root, spec), nullptr) == ERR_OK, "focus without colours");
    frame(&plain);
    check(test, glyph_at(&plain, 0, 0) == U'┏', "with a theme but no colours");
    fixture_end(&plain);
}

static void test_backdrop_shades(Test *test)
{
    Fixture f = fixture_in(10, 4, COLOR_DEPTH_TRUE);
    tui_set_theme(f.ui, &TEST_THEME);
    add(test, f.root, (ElementSpec){ .position = TUI_ABSOLUTE, .shade = 0.5 });
    frame(&f);
    check(test, rgb_equal(screen_cell(f.screen, 0, 0)->bg, rgb_scale(TEST_THEME.background, 0.5)),
          "what lies under is darkened");
    fixture_end(&f);
}

static void test_scroller_thumb(Test *test)
{
    Fixture f = fixture_start(10, 6);
    Element list = add(test, f.root, (ElementSpec){ .border = BORDER_NORMAL, .scroller = true });
    for (int i = 0; i < 8; i++) {
        add(test, list, (ElementSpec){ .height = tui_cells(1), .text = S("row") });
    }
    frame(&f);
    check(test, glyph_at(&f, 9, 1) == U'┃' && glyph_at(&f, 9, 2) == U'┃' && glyph_at(&f, 9, 3) == U'│',
          "half the rows show, so the thumb fills the top half of the track");
    element_set_scroll(list, 4);
    frame(&f);
    check(test, glyph_at(&f, 9, 2) == U'│' && glyph_at(&f, 9, 3) == U'┃' && glyph_at(&f, 9, 4) == U'┃',
          "scrolled to the end, it fills the bottom half");
    fixture_end(&f);
}
