// Scrolling entries of different heights. Included by main.c.

static bool scroll_is(TuiScrollView view, int above, int shown, int below)
{
    return view.above == above && view.shown == shown && view.below == below;
}

static void test_scroll_follows_and_holds(Test *test)
{
    TuiScroll scroll = { 0 };
    int rows[] = { 2, 5, 3, 4, 6 };
    check(test, scroll_is(tui_scroll_resolve(&scroll, 0, rows, 2, 10), 0, 7, 0), "what fits shows whole");
    check(test, scroll_is(tui_scroll_resolve(&scroll, 0, rows, 4, 10), 4, 10, 0), "then the last rows follow");
    scroll.by = 3;
    check(test, scroll_is(tui_scroll_resolve(&scroll, 0, rows, 4, 10), 1, 10, 3) && scroll.held && scroll.by == 0,
          "scrolling up holds the view");
    check(test, scroll_is(tui_scroll_resolve(&scroll, 0, rows, 5, 10), 1, 10, 9), "what comes in below does not move it");
    scroll.by = 100;
    check(test, scroll_is(tui_scroll_resolve(&scroll, 0, rows, 5, 10), 0, 10, 10), "it stops at the first row");
    scroll.by = -100;
    check(test, scroll_is(tui_scroll_resolve(&scroll, 0, rows, 5, 10), 10, 10, 0) && !scroll.held,
          "and at the last row follows again");
}

static void test_scroll_holds_in_a_tall_entry(Test *test)
{
    TuiScroll scroll = { .by = 17 };
    int rows[] = { 50000 };
    check(test, scroll_is(tui_scroll_resolve(&scroll, 0, rows, 1, 10), 49973, 10, 17), "the view is far down the entry");
    check(test, scroll_is(tui_scroll_resolve(&scroll, 0, rows, 1, 10), 49973, 10, 17), "and stays there");
}

static void test_scroll_keeps_its_place(Test *test)
{
    TuiScroll scroll = { .by = 8 };
    int rows[] = { 2, 4, 3, 4 };
    check(test, scroll_is(tui_scroll_resolve(&scroll, 7, rows, 4, 1), 4, 1, 8) && scroll.entry == 8 && scroll.row == 2,
          "the view starts halfway down the second entry");
    int rewrapped[] = { 5, 8, 6, 9 };
    check(test, scroll_is(tui_scroll_resolve(&scroll, 7, rewrapped, 4, 10), 9, 10, 9), "and still does when all rewrap");
    check(test, scroll_is(tui_scroll_resolve(&scroll, 8, rewrapped + 1, 3, 10), 4, 10, 9), "or the first entry goes");
    check(test, scroll_is(tui_scroll_resolve(&scroll, 9, rewrapped + 2, 2, 10), 0, 10, 5) && scroll.entry == 9,
          "when its own goes it starts at the oldest left");
    check(test, scroll_is(tui_scroll_resolve(&scroll, 0, rows, 2, 3), 3, 3, 0) && !scroll.held,
          "after a clear it follows");
    scroll = (TuiScroll){ .held = true, .entry = 11 };
    check(test, scroll_is(tui_scroll_resolve(&scroll, 11, rows, 0, 3), 0, 0, 0) && !scroll.held, "as it does with nothing to show");
    scroll.by = 1;
    check(test, scroll_is(tui_scroll_resolve(&scroll, 11, rows, 2, 0), 5, 0, 1), "a view without height has its place too");
}
