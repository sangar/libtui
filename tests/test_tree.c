// Step 1: the tree. Included by main.c.

static void test_reparent_subtree(Test *test)
{
    Fixture f = fixture_start(20, 10);
    Element left = add(test, f.root, (ElementSpec){ 0 });
    Element right = add(test, f.root, (ElementSpec){ 0 });
    Element subtree = add(test, left, (ElementSpec){ 0 });
    Element leaf = add(test, subtree, (ElementSpec){ 0 });

    check(test, element_add(right, subtree, nullptr) == ERR_OK, "move the subtree");
    check(test, element_equal(element_parent(subtree), right), "the subtree has its new parent");
    check(test, element_equal(element_first_child(right), subtree), "the new parent holds it");
    check(test, !element_is_live(element_first_child(left)), "the old parent is empty");
    check(test, element_equal(element_first_child(subtree), leaf), "the subtree keeps its child");
    fixture_end(&f);
}

static void test_add_to_current_parent(Test *test)
{
    Fixture f = fixture_start(20, 10);
    Element first = add(test, f.root, (ElementSpec){ 0 });
    Element second = add(test, f.root, (ElementSpec){ 0 });
    check(test, element_add(f.root, first, nullptr) == ERR_OK, "add again");
    check(test, element_equal(element_first_child(f.root), first), "the order is kept");
    check(test, element_equal(element_next_sibling(first), second), "the sibling follows");
    fixture_end(&f);
}

static void test_cycle_rejected(Test *test)
{
    Fixture f = fixture_start(20, 10);
    Element outer = add(test, f.root, (ElementSpec){ 0 });
    Element inner = add(test, outer, (ElementSpec){ 0 });
    Err err = { 0 };
    check(test, element_add(inner, outer, &err) == ERR_INVALID_ARGUMENT, "a cycle is rejected");
    check(test, element_add(outer, outer, nullptr) == ERR_INVALID_ARGUMENT, "a self cycle is rejected");
    check(test, err.msg[0] != '\0', "the error says why");
    check(test, element_equal(element_parent(outer), f.root), "the outer parent is unchanged");
    check(test, element_equal(element_parent(inner), outer), "the inner parent is unchanged");
    check(test, element_equal(element_first_child(f.root), outer), "the root still holds outer");
    fixture_end(&f);
}

static void test_root_and_other_ui_rejected(Test *test)
{
    Fixture f = fixture_start(20, 10);
    Fixture other = fixture_start(20, 10);
    Element child = add(test, f.root, (ElementSpec){ 0 });
    Element stranger = element_create(other.ui, (ElementSpec){ 0 });
    check(test, element_add(child, f.root, nullptr) == ERR_INVALID_ARGUMENT, "the root cannot be a child");
    check(test, element_add(child, stranger, nullptr) == ERR_INVALID_ARGUMENT, "another UI's element is rejected");
    check(test, !element_is_live(element_parent(stranger)), "the stranger stays detached");
    fixture_end(&other);
    fixture_end(&f);
}

static void test_destroy_frees_slots(Test *test)
{
    Fixture f = fixture_start(20, 10);
    Element top = add(test, f.root, (ElementSpec){ 0 });
    Element middle = add(test, top, (ElementSpec){ 0 });
    Element bottom = add(test, middle, (ElementSpec){ 0 });
    uint32_t freed = 1u << top.slot.index | 1u << middle.slot.index | 1u << bottom.slot.index;

    element_destroy(top);
    check(test, !element_is_live(top) && !element_is_live(middle) && !element_is_live(bottom),
          "the whole subtree is stale");
    check(test, !element_is_live(element_first_child(f.root)), "the root no longer holds it");
    uint32_t reused = 0;
    for (int i = 0; i < 3; i++) {
        reused |= 1u << element_create(f.ui, (ElementSpec){ 0 }).slot.index;
    }
    check(test, reused == freed, "new elements take the three freed slots");
    fixture_end(&f);
}

static void test_reused_slot(Test *test)
{
    Fixture f = fixture_start(20, 10);
    Element old = add(test, f.root, (ElementSpec){ 0 });
    element_destroy(old);
    Element reuser = element_create(f.ui, (ElementSpec){ 0 });
    check(test, reuser.slot.index == old.slot.index, "the slot is reused");
    check(test, !element_is_live(old), "the old handle is stale");
    check(test, element_add(f.root, old, nullptr) == ERR_NOT_FOUND, "adding the old handle is not found");
    check(test, element_set_text(old, S("x"), nullptr) == ERR_NOT_FOUND, "setting its text is not found");
    fixture_end(&f);
}
