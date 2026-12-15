// Step 2: layout and projection. Included by main.c.

static void test_worked_example(Test *test)
{
    Fixture f = fixture_start(80, 24);
    Hits hits = { 0 };
    Workspace w = workspace_build(test, &f, &hits);
    frame(&f);
    check_rect(test, element_frame(w.workspace), (Rect){ 0, 0, 80, 23 }, "the workspace fills all but the status line");
    check_rect(test, element_bounds(w.preview), (Rect){ 22, 0, 58, 23 }, "Preview starts at (22, 0)");
    check_rect(test, element_frame(w.card_a), (Rect){ 2, 1, 22, 7 }, "A's frame is local to Preview's content");
    check_rect(test, element_bounds(w.card_a), (Rect){ 25, 2, 22, 7 }, "A starts at (25, 2)");
    check_rect(test, element_bounds(w.card_b), (Rect){ 37, 5, 22, 7 }, "B starts at (37, 5)");
    Rect a = element_bounds(w.card_a);
    Rect b = element_bounds(w.card_b);
    int left = a.x > b.x ? a.x : b.x;
    int top = a.y > b.y ? a.y : b.y;
    int right = a.x + a.width < b.x + b.width ? a.x + a.width : b.x + b.width;
    int bottom = a.y + a.height < b.y + b.height ? a.y + a.height : b.y + b.height;
    check_rect(test, (Rect){ left, top, right - left, bottom - top }, (Rect){ 37, 5, 10, 4 },
               "they overlap in [37, 47) x [5, 9)");
    check(test, glyph_at(&f, 23, 1) == ' ' && glyph_at(&f, 22, 1) == U'│', "Preview's content starts at (23, 1)");
    fixture_end(&f);
}

static void test_odd_fill_split(Test *test)
{
    Fixture f = fixture_start(20, 5);
    Element row = add(test, f.root, (ElementSpec){ .flow = FLOW_ROW, .width = tui_cells(10), .height = tui_cells(1) });
    Element first = add(test, row, (ElementSpec){ 0 });
    Element second = add(test, row, (ElementSpec){ 0 });
    Element third = add(test, row, (ElementSpec){ 0 });
    frame(&f);
    check_rect(test, element_frame(first), (Rect){ 0, 0, 4, 1 }, "the first fill takes the spare cell");
    check_rect(test, element_frame(second), (Rect){ 4, 0, 3, 1 }, "the second gets its share");
    check_rect(test, element_frame(third), (Rect){ 7, 0, 3, 1 }, "the third gets its share");
    fixture_end(&f);
}

static void test_fill_without_space(Test *test)
{
    Fixture f = fixture_start(20, 5);
    add(test, f.root, (ElementSpec){ .height = tui_cells(7) });
    Element fill = add(test, f.root, (ElementSpec){ 0 });
    frame(&f);
    check_rect(test, element_frame(fill), (Rect){ 0, 7, 20, 0 }, "fill gets no rows");
    fixture_end(&f);
}

static void test_absolute_takes_no_space(Test *test)
{
    Fixture f = fixture_start(40, 20);
    Element box = add(test, f.root, (ElementSpec){ .width = tui_fit(), .height = tui_fit(), .border = BORDER_NORMAL });
    add(test, box, (ElementSpec){ .width = tui_fit(), .height = tui_fit(), .text = S("abc") });
    Element overlay = add(test, box, (ElementSpec){ .position = TUI_ABSOLUTE, .align_x = ALIGN_END, .width = tui_cells(10),
                                                    .height = tui_cells(10) });
    frame(&f);
    check_rect(test, element_frame(box), (Rect){ 0, 0, 5, 3 }, "the box fits its label and border only");
    check_rect(test, element_frame(overlay), (Rect){ -7, 0, 10, 10 }, "the overlay ends at the content's end");
    fixture_end(&f);
}

static void test_set_frame(Test *test)
{
    Fixture f = fixture_start(20, 10);
    Element row = add(test, f.root, (ElementSpec){ .flow = FLOW_ROW });
    Element panel = add(test, row, (ElementSpec){ .border = BORDER_NORMAL, .padding = 1 });
    Element child = add(test, panel, (ElementSpec){ 0 });
    Element rest = add(test, row, (ElementSpec){ 0 });
    frame(&f);
    Rect initial = element_frame(panel);
    element_set_frame(panel, initial);
    check(test, frame(&f), "fixing even the current rectangle takes the panel out of flow");
    check_rect(test, element_frame(rest), (Rect){ 0, 0, 20, 10 }, "siblings share the freed space");
    check_rect(test, element_bounds(child), (Rect){ 2, 2, 6, 6 }, "the frame includes the border and padding");
    screen_resize(f.screen, 30, 15);
    frame(&f);
    check_rect(test, element_frame(panel), initial, "the frame is fixed across resizes");
    element_set_frame(panel, initial);
    check(test, !frame(&f), "setting the same frame again does no work");
    element_set_hidden(panel, true);
    element_set_frame(panel, (Rect){ -1, 1, -5, 3 });
    check(test, element_hidden(panel), "placement leaves visibility alone");
    element_set_hidden(panel, false);
    frame(&f);
    check_rect(test, element_frame(panel), (Rect){ -1, 1, 0, 3 }, "negative sizes clamp as in tui_cells");
    element_destroy(panel);
    frame(&f);
    element_set_frame(panel, initial);
    element_set_frame(f.root, initial);
    check(test, !frame(&f), "a stale handle and the root do nothing");
    fixture_end(&f);
}

static void test_set_frame_scrolled(Test *test)
{
    Fixture f = fixture_start(16, 8);
    Hits hits = { 0 };
    Element scroller = add(test, f.root, (ElementSpec){ .border = BORDER_NORMAL, .scroller = true });
    add(test, scroller, (ElementSpec){ .height = tui_cells(20) });
    Element item = add(test, scroller, (ElementSpec){
        .position = TUI_ABSOLUTE, .align_x = ALIGN_END, .align_y = ALIGN_END,
        .width = tui_cells(2), .height = tui_cells(1),
        .text = S("abcde"), .ops = { .event = record_hit }, .state = &hits,
    });
    element_set_scroll(scroller, 3);
    frame(&f);
    element_set_frame(item, (Rect){ 11, 4, 5, 2 });
    Event click = click_at(14, 3);
    tui_dispatch(f.ui, f.scratch, &click);
    check(test, hits.count == 1 && hits.x == 2 && hits.y == 1, "a click uses the new frame before paint");
    check_rect(test, element_bounds(item), (Rect){ 12, 2, 5, 2 }, "placement replaces anchors and follows scrolling");
    click = click_at(15, 2);
    tui_dispatch(f.ui, f.scratch, &click);
    check(test, hits.count == 1, "the parent clips clicks");
    frame(&f);
    check(test, glyph_at(&f, 14, 2) == 'c' && glyph_at(&f, 15, 2) != 'd', "the parent clips painting too");

    element_set_frame(item, (Rect){ 1, 4, 5, 2 });
    click = click_at(14, 3);
    tui_dispatch(f.ui, f.scratch, &click);
    check(test, hits.count == 1, "the old position no longer takes clicks");
    element_set_frame(item, (Rect){ 1, 4, 6, 2 });
    click = click_at(7, 3);
    tui_dispatch(f.ui, f.scratch, &click);
    check(test, hits.count == 2 && hits.x == 5 && hits.y == 1, "the extra column takes clicks before paint");
    fixture_end(&f);
}

static void test_nested_clips(Test *test)
{
    Fixture f = fixture_start(20, 10);
    Element outer = add(test, f.root, (ElementSpec){ .position = TUI_ABSOLUTE, .width = tui_cells(10),
                                                     .height = tui_cells(5), .border = BORDER_NORMAL, .opaque = true });
    Element middle = add(test, outer, (ElementSpec){ .position = TUI_ABSOLUTE, .x = 5, .y = 2, .width = tui_cells(10),
                                                     .height = tui_cells(10), .border = BORDER_NORMAL, .opaque = true,
                                                     .text = S("B") });
    add(test, middle, (ElementSpec){ .position = TUI_ABSOLUTE, .x = 2, .y = 2, .width = tui_cells(5),
                                     .height = tui_cells(5), .opaque = true, .text = S("CCCCC") });
    frame(&f);
    check_rect(test, element_bounds(middle), (Rect){ 6, 3, 10, 10 }, "the middle box keeps its bounds");
    check(test, glyph_at(&f, 6, 3) == U'┌' && glyph_at(&f, 8, 3) == U'─', "its top edge shows inside the outer content");
    check(test, glyph_at(&f, 9, 3) == U'│', "the outer border clips it on the right");
    check(test, glyph_at(&f, 6, 4) == U'─', "the outer border clips it below");
    bool hidden = true;
    for (int y = 0; y < 10; y++) {
        hidden = hidden && !str_contains_any(row_text(&f, y), S("BC"));
    }
    check(test, hidden, "the content of both inner boxes is clipped away");
    fixture_end(&f);
}

static Element numbered_list(Test *test, Fixture *f, int count)
{
    Element list = add(test, f->root, (ElementSpec){ .border = BORDER_NORMAL, .scroller = true });
    for (int i = 0; i < count; i++) {
        char *text = arena_push(f->arena, 16);
        snprintf(text, 16, "item %d", i);
        add(test, list, (ElementSpec){ .height = tui_fit(), .text = S(text), .pass_through = true });
    }
    return list;
}

static void test_scroll_clamped_after_resize(Test *test)
{
    Fixture f = fixture_start(30, 24);
    Element list = numbered_list(test, &f, 40);
    element_set_scroll(list, 100);
    frame(&f);
    check(test, element_scroll(list) == 18, "40 rows in 22 scroll at most 18");
    check(test, str_starts_with(row_text(&f, 1), S("│item 18 ")), "row 18 is on top");
    screen_resize(f.screen, 30, 30);
    frame(&f);
    check(test, element_scroll(list) == 12, "40 rows in 28 scroll at most 12");
    fixture_end(&f);
}
