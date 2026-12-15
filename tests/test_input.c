// Step 4: interaction and invalidation. Included by main.c.

static void test_clicks_follow_z(Test *test)
{
    Fixture f = fixture_start(80, 24);
    Hits hits = { 0 };
    Workspace w = workspace_build(test, &f, &hits);
    frame(&f);
    Event click = click_at(40, 6);
    check(test, tui_dispatch(f.ui, f.scratch, &click), "the click is taken");
    check(test, element_equal(hits.target, w.card_b) && hits.x == 3 && hits.y == 1, "B gets it at (3, 1)");
    check(test, element_equal(tui_focused(f.ui), w.card_b), "B has focus");
    element_set_z(w.card_a, 2);
    check(test, tui_dispatch(f.ui, f.scratch, &click), "the click is taken before a frame");
    check(test, element_equal(hits.target, w.card_a) && hits.x == 15 && hits.y == 4, "A gets it at (15, 4)");
    check(test, element_equal(tui_focused(f.ui), w.card_a), "A has focus");
    fixture_end(&f);
}

static void test_z_leaves_focus(Test *test)
{
    Fixture f = fixture_start(80, 24);
    Hits hits = { 0 };
    Workspace w = workspace_build(test, &f, &hits);
    frame(&f);
    check(test, element_equal(tui_focused(f.ui), w.samples), "Samples has focus at the start");
    check(test, element_focus(w.card_b, nullptr) == ERR_OK, "focus B");
    element_set_z(w.card_a, 2);
    frame(&f);
    check(test, element_equal(tui_focused(f.ui), w.card_b), "raising A leaves focus on B");
    Event tab = key_of(KEY_TAB);
    Element order[3];
    for (int i = 0; i < 3; i++) {
        tui_dispatch(f.ui, f.scratch, &tab);
        order[i] = tui_focused(f.ui);
    }
    check(test, element_equal(order[0], w.samples) && element_equal(order[1], w.card_a) &&
                    element_equal(order[2], w.card_b),
          "Tab follows tree order: Samples, A, B");
    Event back = key_of(KEY_BACKTAB);
    tui_dispatch(f.ui, f.scratch, &back);
    check(test, element_equal(tui_focused(f.ui), w.card_a), "Shift-Tab goes back to A");
    fixture_end(&f);
}

static void test_modal(Test *test)
{
    Fixture f = fixture_start(80, 24);
    Hits hits = { 0 };
    Workspace w = workspace_build(test, &f, &hits);
    Element help = add(test, f.root, (ElementSpec){ .position = TUI_ABSOLUTE, .hidden = true, .fade = 0.5 });
    Element dialog = add(test, help, (ElementSpec){ .position = TUI_ABSOLUTE, .align_x = ALIGN_CENTER,
                                                    .align_y = ALIGN_CENTER, .width = tui_cells(30),
                                                    .height = tui_cells(8), .border = BORDER_NORMAL, .opaque = true });
    Element close = add(test, dialog, (ElementSpec){ .width = tui_fit(), .height = tui_fit(), .border = BORDER_NORMAL,
                                                     .focusable = true, .text = S("Close") });
    check(test, element_focus(w.card_b, nullptr) == ERR_OK, "focus B");
    frame(&f);

    check(test, tui_present(help, nullptr) == ERR_OK, "present help");
    check(test, tui_present(help, nullptr) == ERR_INVALID_ARGUMENT, "one modal at a time");
    check(test, element_equal(tui_presented(f.ui), help), "help shows");
    check(test, element_equal(tui_focused(f.ui), close), "Close has focus");
    Event tab = key_of(KEY_TAB);
    tui_dispatch(f.ui, f.scratch, &tab);
    check(test, element_equal(tui_focused(f.ui), close), "Tab stays in the dialog");
    Event click = click_at(40, 6);
    check(test, tui_dispatch(f.ui, f.scratch, &click), "the backdrop takes the click");
    check(test, hits.count == 0, "no card gets it");
    check(test, element_equal(tui_focused(f.ui), close), "focus stays in the dialog");
    check(test, element_focus(w.card_a, nullptr) == ERR_INVALID_ARGUMENT, "a card cannot take focus");

    tui_dismiss(f.ui);
    check(test, element_hidden(help) && !element_is_live(tui_presented(f.ui)), "help is gone");
    check(test, element_equal(tui_focused(f.ui), w.card_b), "B has focus again");
    fixture_end(&f);
}

static void test_focus_repair(Test *test)
{
    Fixture f = fixture_start(80, 24);
    Hits hits = { 0 };
    Workspace w = workspace_build(test, &f, &hits);
    check(test, element_focus(w.card_b, nullptr) == ERR_OK, "focus B");
    element_set_hidden(w.card_b, true);
    check(test, element_equal(tui_focused(f.ui), w.samples), "hiding B moves focus to Samples");
    check(test, element_focus(w.card_a, nullptr) == ERR_OK, "focus A");
    element_destroy(w.card_a);
    check(test, element_equal(tui_focused(f.ui), w.samples), "destroying A moves focus to Samples");
    element_set_hidden(w.card_b, false);
    element_detach(w.samples);
    check(test, element_equal(tui_focused(f.ui), w.card_b), "detaching Samples moves focus to B");
    element_destroy(w.card_b);
    check(test, !element_is_live(tui_focused(f.ui)), "nothing left to focus clears focus");
    fixture_end(&f);
}

static bool detach_self(Element self, const Event *event, void *state)
{
    element_detach(self);
    return false;
}

static bool count_event(Element self, const Event *event, void *state)
{
    unsigned *count = state;
    (*count)++;
    return true;
}

static void test_key_bubbling(Test *test)
{
    Fixture f = fixture_start(20, 5);
    unsigned parent_calls = 0;
    Element parent = add(test, f.root, (ElementSpec){ .ops = { .event = count_event }, .state = &parent_calls });
    Element child = add(test, parent, (ElementSpec){ .focusable = true, .ops = { .event = detach_self } });
    frame(&f);
    Event key = char_of('x');
    check(test, tui_dispatch(f.ui, f.scratch, &key), "the parent consumes the key");
    check(test, parent_calls == 1, "it bubbled to the parent though the child left it");
    check(test, !element_is_live(element_parent(child)), "the child's change applied");
    fixture_end(&f);
}

static void test_wheel_scrolls(Test *test)
{
    Fixture f = fixture_start(30, 24);
    Element list = numbered_list(test, &f, 40);
    frame(&f);
    Event down = { .key = KEY_MOUSE, .mouse = MOUSE_WHEEL_DOWN, .x = 5, .y = 5 };
    Event up = { .key = KEY_MOUSE, .mouse = MOUSE_WHEEL_UP, .x = 5, .y = 5 };
    tui_dispatch(f.ui, f.scratch, &down);
    check(test, element_scroll(list) == 1, "the wheel scrolls the list under a label");
    tui_dispatch(f.ui, f.scratch, &up);
    tui_dispatch(f.ui, f.scratch, &up);
    check(test, element_scroll(list) == 0, "scrolling stops at the top");
    fixture_end(&f);
}

static void test_batch_paints_once(Test *test)
{
    Fixture f = fixture_start(80, 24);
    Hits hits = { 0 };
    Workspace w = workspace_build(test, &f, &hits);
    frame(&f);
    element_set_z(w.card_a, 2);
    check(test, element_set_text(w.status, S("busy"), nullptr) == ERR_OK, "set the status");
    check(test, element_set_text(w.status, S("bad\x1b[2J"), nullptr) == ERR_INVALID_ARGUMENT, "controls are refused");
    add(test, w.preview, (ElementSpec){ .text = S("new") });
    element_set_hidden(w.card_b, true);
    check(test, frame(&f), "the batch paints");
    check(test, !frame(&f), "and only once");
    fixture_end(&f);
}

static void test_reparenting_memory(Test *test)
{
    Fixture f = fixture_start(80, 24);
    Hits hits = { 0 };
    Workspace w = workspace_build(test, &f, &hits);
    Element meter = meter_row(test, w, 0);
    Element cards[] = { w.card_a, w.card_b };
    for (int i = 0; i < 2; i++) {
        check(test, element_add(cards[(i + 1) % 2], meter, nullptr) == ERR_OK, "move the meter");
        frame(&f);
    }
    size_t used = arena_bytes_used(f.arena);
    for (int i = 0; i < 10000; i++) {
        if (element_add(cards[(i + 1) % 2], meter, nullptr) != ERR_OK) {
            check(test, false, "move the meter");
            break;
        }
        frame(&f);
    }
    check(test, arena_bytes_used(f.arena) == used, "10 000 moves leave the UI arena as it was");
    fixture_end(&f);
}
