# libtui proof of concept

Build a retained-mode terminal UI library in C23 on top of libmc. An application creates
a tree of **Elements** once, keeps references to the parts it wants to change, and
responds to events. libtui measures and arranges the tree recursively, composites it
into a libmc `Screen`, and routes input using the same geometry and stacking order.

**When two opaque cards overlap, swapping their Z-order must change both what
you see and what you can click, without moving either card.**

## Acceptance demo

Build one example, `examples/layers.c`. The left pane lists 40 sample readings. The
right pane holds two overlapping cards. A custom meter shows the selected reading
and remembers the highest reading seen. The bottom line shows the active keys.

```text
Root                         column, fills the terminal
├── Workspace                row, fills the space above the status line
│   ├── Samples              22 columns, border, vertical scrolling
│   │   └── 40 labels        one row each
│   └── Preview              fill, border
│       ├── Card A           absolute (2, 1), 22 × 7, z = 0
│       │   └── Meter        custom element
│       └── Card B           absolute (14, 4), 22 × 7, z = 1
├── Status                   fit height, one line
└── Help                     absolute fill, modal, initially hidden
    └── Dialog               centred, bordered, with a Close button
```

1. Start at **80 × 24** with focus on Samples. Move with the arrows or `j`/`k`.
   Scrolling the list keeps the selection visible and leaves both pane borders fixed.
2. Click column 40, row 6, counting from zero. Card B gets focus. Press `z` to
   raise A to 2, then click the same cell. A gets focus. Press `z` again to restore
   the original order. Raising a card alone leaves focus and Tab order unchanged.
3. Press `m` to move the meter between cards. Its handle, reading and peak survive.
   Its old location immediately shows the card underneath.
4. Press `?` to open Help over both panes. The background dims. Tab stays in the
   dialog and clicks outside it cannot reach a card. Close with Enter or Esc.
   The previous focus, selection and scroll position return.
5. Resize to **60 × 15**, the minimum supported size, then **40 × 10**, then back.
   Below the minimum, show only the required and actual dimensions. Restoring the
   window reveals the same tree.
   Press `q` to quit and verify the shell is usable.

The demo should work with the keyboard alone. Tab and Shift-Tab cycle through
Samples, A and B. Mark focus with a heavy border and selection with a `>`, so both
remain visible with `NO_COLOR`.

## One visual type

`Element` plays the part of UIKit's `UIView`, Terminal.Gui's `View` and OpenTUI's
`Renderable`. Follow Firebox's model of retaining an element and changing its
properties through a stable reference. In C, a control combines an element,
optional children and a small table of callbacks.

libmc already handles raw terminal I/O, input decoding, text width, colours and
cell-by-cell frame differences. Its `mc/term/layout.h` lays out blocks of text.
libtui adds persistent identity, relationships, geometry and interaction. A
container can lay out a button, a scroller or an application-defined control
without knowing how any of them draw.

| Concept | Proposed libtui interface |
| --- | --- |
| Superview and subviews | `element_parent`, `element_first_child`, `element_next_sibling` |
| Add or move a child | `element_add(parent, child, err)` |
| Remove temporarily or permanently | `element_detach`, `element_destroy` |
| Frame | `element_frame` returns the arranged rectangle in parent content coordinates |
| Position and dimensions | `ElementSpec` describes flow, offsets, anchors and sizing |
| Layout | Measure children, then assign their frames recursively |
| Stacking | `element_set_z` changes the order among siblings |
| First responder | `element_focus` and `tui_focused` |
| Scroll view | A container with a clipped viewport and scroll offset |
| Modal presentation | `tui_present` and `tui_dismiss` restrict input and restore focus |

### Proposed C interface

Use `Element` itself as the typed handle. The private node holds tree links, layout
inputs, computed geometry, style and callbacks. The following sketches show the
intended calling convention. No public ABI is promised during the POC.

```c
typedef struct Tui Tui;
typedef struct Canvas Canvas;
typedef struct TuiSize {
    int width, height;
} TuiSize;

typedef struct Element {
    Tui *owner;
    PoolHandle slot;
} Element;

typedef struct ElementOps {
    TuiSize (*measure)(const void *state);
    void (*paint)(Canvas *canvas, const void *state);
    bool (*event)(Element self, const Event *event, void *state);
} ElementOps;
```

The example creates its meter once. The demo owns `readings` and implements
the callbacks using the public canvas operations.

```c
Element meter = element_create(ui, (ElementSpec){
    .width = tui_fill(), .height = tui_fit(),
    .ops = { .measure = meter_measure, .paint = meter_paint },
    .state = &readings, .pass_through = true,
});
```

Attach it to a card inside Preview during setup.

```c
[[nodiscard]] Error add_card_a(Tui *ui, Element preview, Element meter,
                               Element *card, Err *err)
{
    *card = element_create(ui, (ElementSpec){
        .position = TUI_ABSOLUTE, .x = 2, .y = 1,
        .width = tui_cells(22), .height = tui_cells(7),
        .border = BORDER_NORMAL, .opaque = true, .focusable = true,
    });
    Error result = element_add(preview, *card, err);
    if (result != ERR_OK) {
        return result;
    }
    return element_add(*card, meter, err);
}
```

Later, `element_add(card_b, meter, err)` moves the existing meter in one operation.
Fallible operations return libmc's `[[nodiscard]] Error` with an optional trailing
`Err *` for details. The application checks the result. Invalidation is automatic.

### Ownership and mutation

- `tui_create(arena)` creates one root and a libmc `Pool` in the caller's arena.
  One UI thread owns the tree. All handles expire with that arena. A zero handle
  means no element. Resolve handles afresh after allocations because the pool can move.
- A new element starts detached. Adding it appends it to the parent's children.
  Adding it to its current parent is a no-op. Check both handles, reject moves
  between UIs and rule out cycles **before** unlinking anything. The root cannot
  be a child. Return
  `ERR_NOT_FOUND` for stale handles and `ERR_INVALID_ARGUMENT` for invalid relationships.
- Detaching preserves the whole subtree. Destroying frees its pool slots in
  postorder. A reused slot has a new generation. Only tearing down the UI can
  remove its root.
- Copy specs and callback tables by value. The caller keeps borrowed state and
  label bytes alive until replaced or destroyed. Frame scratch holds temporary
  measurements, sorted child lists and output bytes only.
- Measure and paint are read-only. Apply structural edits after event dispatch
  returns, so an event always bubbles along one stable path.

## Recursive layout

All geometry uses zero-based integer cells and half-open libmc `Rect` bounds.
The frame includes border and padding. Inset it to get the content viewport.
Clamp negative extents to zero. Each axis independently requests a fixed cell
count (`tui_cells`), its intrinsic size (`tui_fit`) or a share of available
space (`tui_fill`). A zero-initialised spec is a transparent column with fill
dimensions, relative positioning and `z = 0`.

**1. Measure from the leaves up.** A label wants its width in display columns and
one row. A custom leaf supplies its intrinsic size through `measure`. A row sums
child widths and takes the tallest height. A column does the reverse. Include
borders and padding once. Hidden subtrees take no space. Measure absolute children
for their own use but exclude them from the parent's size. A fixed dimension
contributes its requested cells. A fill child contributes its intrinsic size when
measuring a fit parent, so measuring never depends on the parent's final size.

**2. Arrange from the root down.** Give the root the terminal bounds. In each
row or column, reserve fixed and fit sizes first. Divide the remaining cells
equally among fill children, giving spare cells to earlier siblings. On the cross
axis, fill takes the viewport extent. If space runs out, fill gets zero and the
viewport clips overflow. Recurse with each child's assigned frame.

| Position | Placement |
| --- | --- |
| Relative, the default | Reserve a flow slot, then apply signed `x` and `y` offsets. Later siblings keep their slots. |
| Absolute | Take no flow space. Resolve size against the parent viewport, anchor each axis at start, centre or end, then apply offsets. |

**3. Project into screen coordinates.** Keep the local frame unchanged when
scrolling. Compute the following for each child, starting with the screen as
the root clip.

```text
origin    = parent.viewport.origin + child.frame.origin - parent.scroll
bounds    = Rect(origin, child.frame.size)
clip      = intersect(parent.clip, parent.viewport, bounds)
viewport  = inset(bounds, child.border + child.padding)
```

The viewport above is in screen coordinates. Use its unclipped origin even when
an ancestor hides part of it. A vertical scroller clamps its offset to
`0 … max(0, content_height - viewport.height)`, using the unscrolled extent of
its flow children. Only descendants move when the offset changes. An empty
clip skips the subtree for painting and hit testing.

**Worked example.** At 80 × 24 the workspace is 80 × 23. Preview starts at
`(22, 0)`, so its one-cell border puts its content origin at `(23, 1)`.
A starts at `(25, 2)` and B at `(37, 5)`. Their intersection is
`[37, 47) × [5, 9)`. The demo click at `(40, 6)` lands at `(3, 1)` in B
and `(15, 4)` in A. Those coordinates make a headless regression test.

## Z-order and compositing

Keep children in insertion order for layout and keyboard traversal. For painting,
stable-sort a copy of each sibling list by ascending signed `z` using libmc
`sort_stable`. Equal values put the later child on top. Visit a parent before
its children and finish each subtree before starting its next sibling.

This gives each parent a **local stacking context**. Even at `z = 999`, the meter
inside A stays behind B when A is below B. Present Help last at the root so it
can cover both panes.

Keep one ordered list of visible handles with their bounds and clips in the UI
context. Paint it forward into a single `Screen`. Hit-test it backward. Rebuild
it when the tree, geometry or order changes.

- **Background and border.** Start a dirty frame with blank cells on the terminal
  default background. An opaque element fills its clipped bounds, including spaces.
  A transparent element leaves untouched cells visible. Draw the border at the
  original edges, clipping each edge individually. Scrolling must never invent a
  border at the clip boundary.
- **Custom drawing.** Give `paint` a content-local `Canvas` with clipped fill,
  glyph and text operations. The canvas translates coordinates and enforces the
  viewport. Controls have no access to escape sequences or the underlying screen.
- **Opacity.** For this POC, support a translucent backdrop through
  `screen_fade`. Skip the fade entirely at 0 to preserve terminal default colours.
  At 1 both foreground and background reach the tint colour. With `NO_COLOR`,
  use `ATTR_DIM` instead. Paint the dialog above the backdrop. Defer arbitrary
  subtree opacity and blending two glyphs in one cell.
- **Text.** Normalise input to NFC, reject terminal controls in labels and use
  libmc's UTF-8 width functions for both measurement and drawing. Skip a two-column
  glyph if either column falls outside the clip.
  The POC follows libmc's code point widths, with full grapheme shaping deferred.

**Wide glyphs at an overlay edge.** At libmc revision `4768334`, `screen_paint`
can overwrite one half of `界` and leave the other half in the grid. Before a
rectangular fill, check both vertical edges for a wide glyph crossing the edge.
Write a space with `screen_glyph` on the covered half first. libmc then blanks
the exposed half too. Test both directions and verify the next frame restores
the complete glyph when the overlay moves.

## Input, focus and invalidation

Route mouse input to the first hit-testable element in reverse paint order whose
clip contains the point. Subtract each receiver's bounds origin from the screen
point to obtain its local coordinates. A transparent
background still accepts hits unless explicitly marked pass-through. Decorative
labels and the meter pass through to their card or list. A press focuses the
nearest focusable ancestor including the target. Wheel events bubble to the
nearest scroller.

Keys start at the focused element. Bubble unhandled events to parents until
consumed or the active scope ends. Tab traverses focusable elements in tree order.
Keep focus across a move within the same scope. When focus becomes hidden,
detached or stale, choose the first eligible element in scope, or clear focus.
Presenting Help saves focus and limits both keyboard and mouse routing to its
subtree. Dismissal restores the saved handle if still eligible.

Setters mark the following work as pending. Equal assignments do nothing. A custom
control that changes borrowed state calls `element_invalidate` with paint or
layout as appropriate.

| Change | Work before the next frame |
| --- | --- |
| Resize, add, remove, reparent, hide, text size, border thickness | Measure and arrange the tree, project, rebuild paint order and paint |
| Scroll or Z-order | Rebuild projected bounds, clips and paint order, then paint |
| Focus decoration, colour, meter reading with fixed size | Paint |
| No change | Sleep in `terminal_wait` |

The host calls `tui_frame` once at startup, then feeds decoded events to
`tui_dispatch`. Refresh stale geometry and order before the next pointer event,
even when several events arrive together. Coalesce all pending changes into one
call to `tui_frame` with a scratch arena and a borrowed `Screen`.

On a dirty frame, recompose the whole screen in memory so moving or removing an
overlay reveals the correct cells. The host calls libmc's `screen_render` to
diff against the previous picture and sends any resulting bytes with one
`terminal_write`. Reserve
`screen_invalidate` for lost terminal contents, such as resuming after suspension.

## Implementation plan

Target Modern C Level 2, with C23, Clang 18+ or GCC 14+, warnings as errors,
AddressSanitizer and UBSan. Build `libtui.a` one translation unit per module.
Pin [libmc](https://github.com/sangar/libmc) by commit and content hash in
`deps.lock`. Build it with its own `tools/build.c`. Target macOS arm64 and
Linux arm64 and x86-64, matching libmc's platform support.

| Step | Deliverable | Pass condition |
| --- | --- | --- |
| 1. Tree | `include/tui/element.h`, `src/element.c`, `tests/main.c` and `tools/build.c` | Reparent a live subtree. Reject a cycle without changing either parent. Reuse a freed slot and reject the old handle. |
| 2. Layout | `src/layout.c` with measure, arrange and projection | Assert the demo rectangles, odd fill splits, zero space, nested clips and scroll clamping after resize. |
| 3. Composition | `src/canvas.c` and `src/paint.c` over `mc/term/screen.h` | Inspect `screen_cell` for Z ties, subtree isolation, overlay removal, clipped borders, `æøå`, decomposed `å` and `界`. An identical second render emits zero bytes. |
| 4. Interaction | `src/input.c` and `src/focus.c` using libmc `Event` | Inject the demo clicks and keys. Verify the target, local coordinates, focus repair, modal isolation and one paint after a batch of mutations. |
| 5. Terminal demo | `examples/layers.c` using `mc/platform/terminal.h` and `mc/term/input.h` | Replay the acceptance demo headlessly and in a real terminal. A custom meter works through the public API alone. |

Keep terminal ownership in the example so the library can also run inside an
existing event loop. The host owns the `Screen`, calls `screen_resize` on size
changes, decodes input with `input_decode` and restores every terminal mode it
enabled. Use the same example tree for a scripted `--snapshot` mode without a TTY.

### Verification

Once implemented, a fresh checkout should support these commands.

```sh
cc tools/build.c -o nob
./nob build
./nob test
./nob check
./nob ci
out/debug/layers --snapshot 80x24
out/debug/layers
```

Compare headless snapshots at 80 × 24, 60 × 15 and 40 × 10. Drive the executable
in tmux, checking the alternate screen, cursor, mouse reporting and raw mode
after quit, Ctrl-C, suspend/resume, termination and a forced error. Verify that
idle input produces no frames and that repeated reparenting keeps memory bounded.

Stop when the demo and tests pass. A general constraint solver, a widget catalogue,
nested modals, animation and partial repainting can wait until a real application
needs them.
