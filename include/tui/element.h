#pragma once

#include "mc/core/error.h"
#include "tui/layout.h"
#include "tui/tui.h"

// Work is what a change leaves to do before the next frame; each level
// includes the ones below it.
typedef enum Work { WORK_NONE, WORK_PAINT, WORK_ORDER, WORK_LAYOUT } Work;

// element_create makes a detached element from a copy of spec. Its text
// must be valid UTF-8 without terminal controls.
Element element_create(Tui *ui, ElementSpec spec);
// element_add appends child to parent's children, moving it from any parent
// it has. Adding it to its current parent does nothing. A stale handle is
// ERR_NOT_FOUND. Elements of two UIs, the root as child, or a parent inside
// child are ERR_INVALID_ARGUMENT, and then nothing changes.
[[nodiscard]] Error element_add(Element parent, Element child, Err *err);
// element_detach takes element and its subtree out of the tree, whole, to be
// added again later. The root cannot be detached.
void element_detach(Element element);
// element_destroy detaches element and frees it and its subtree; their
// handles go stale. The root cannot be destroyed.
void element_destroy(Element element);

Element element_parent(Element element);
Element element_first_child(Element element);
Element element_next_sibling(Element element);
bool element_equal(Element a, Element b);
// element_is_live reports whether element names an element that exists.
bool element_is_live(Element element);

// The setters below copy the value and record the work it needs. Setting
// the value an element already has does nothing.

// element_set_frame places the element at a fixed rectangle in its parent's
// content coordinates. This takes it out of flow and replaces its anchors.
// The rectangle includes border and padding. Negative sizes become zero.
// The next frame or pointer event uses the new layout. The root ignores
// this setter and always fills the screen.
void element_set_frame(Element element, Rect frame);
// element_set_offset moves the element from its slot or anchor.
void element_set_offset(Element element, int x, int y);
void element_set_z(Element element, int z);
int element_z(Element element);
void element_set_hidden(Element element, bool hidden);
bool element_hidden(Element element);
// element_set_text replaces the label; text that is not valid UTF-8 or holds
// terminal controls is ERR_INVALID_ARGUMENT and changes nothing.
[[nodiscard]] Error element_set_text(Element element, String text, Err *err);
// element_set_title and element_set_info replace the words on the top border
// and their colour, which the zero TuiColor leaves to the theme. The words are
// borrowed, as element_create's, and must be UTF-8 without terminal controls.
void element_set_title(Element element, String title, TuiColor color);
void element_set_info(Element element, String info, TuiColor color);
// element_set_border_color colours the border, or for the zero TuiColor
// leaves it to the theme.
void element_set_border_color(Element element, TuiColor color);
// element_set_scroll scrolls a scroller's content up by y rows; the next
// frame clamps it to the content.
void element_set_scroll(Element element, int y);
int element_scroll(Element element);
// element_invalidate records work for a change libtui cannot see, such as in
// a custom element's state: WORK_PAINT, or WORK_LAYOUT when its size changed.
void element_invalidate(Element element, Work work);
