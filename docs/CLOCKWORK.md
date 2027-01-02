# Clockwork

## Design commitments

Clockwork is a general interactive interface toolkit, not a desktop-only GUI framework. Desktop/mobile applications, game HUDs and menus, diegetic world interfaces and XR are first-class architectural targets. Applications must be able to express their own design language, including replacing node presentation, not merely choosing a palette.

Keep these responsibilities distinct:

| Responsibility | Examples |
|---|---|
| Semantic node | value, enabled state, activation, validation, application events |
| Presentation | geometry, layout, style, animation, visual feedback, interaction mapping |
| Rendering | drawing shapes/text/images; eventually meshes/materials/compositing |
| Platform/interaction integration | windows, device events, input translation, IME, clipboard, DPI, lifecycle |

A button's activation does not depend on SDL, a rectangle, a mouse or a particular color. A presentation can use those mechanisms to implement activation. Geometry, hit testing and transient pointer interaction may live in the presentation or its interaction machinery; do not store renderer-specific objects in the semantic model. Multiple presentations of one semantic control should be possible without duplicating application state.

Customization should eventually span tokens, state-dependent styling, templates and custom presentations. A fantasy lever and a desktop slider may share bounded-value semantics while differing radically in appearance and interaction. The specific styling API is not settled.

Do not assume the interface root is an OS window, a screen or even a plane. A 2D layout is a valid presentation strategy, not a universal model. A rendered UI texture suffices for many game/XR surfaces but not volumetric controls. Keep an extension path for genuinely spatial presentation, hit testing and manipulation. Do not implement a spatial layout engine or XR API in the first milestone.

Separate raw physical events from semantic interaction. Mouse click, touch, keyboard, gamepad and XR activation may ultimately target the same operation. Retain access to lower-level events where meaningful. Test and agent access should use the semantic model rather than rely exclusively on simulated input.

## Entities and construction

Every live Clockwork node, including a Composite, has its own Iroha Entity. The Composite's visual root is a child Entity. Layouts use the core Parent/Children hierarchy, while Slots and Boxes use WrapperOf for their single child. Node types such as `SimpleText` and `Button` are shared Payloads on live nodes. Their `NodeBehavior<T>` Component definitions supply applicable semantic Behaviors, such as activation or input changes.

`Node` is the type-erased DSL recipe and live entity handle; the original `Component` name remains as an alias for existing recipes. A recipe's `factory()` returns an Iroha Factory. Calling it produces a fresh entity tree. A live node is retrieved using `Node::from_entity(entity)`. Destroy an owned tree with `iroha::destroy_tree(entity)`.

`Composite<T>` retains its declarative `build(context)` DSL. Its Factory creates the Composite Entity, gives it a fresh shared state Payload by default, and realizes the returned recipe as a child. The Qt Host can own a tree constructed from a recipe or present an existing Entity owned by the application.

### Node IDs

Every built-in node recipe accepts an optional `node_id` as its first designated property. A supplied ID creates a shared `NodeId` Payload on the live Entity. An omitted ID or `std::nullopt` creates no such Payload.

```cpp
auto root = Node{Column{.node_id = "panel", .children = {
    Button{.node_id = "confirm", .text = iroha::TextLiteral{"Confirm"}}
}}}.create();

if (auto button = find_node(root, "confirm")) {
    iroha::listen<Clicked>(button, [](const iroha::Event<Clicked>& event) {
        // Handle the click from event.emitter.
    });
}
```

`find_node(root, id)` returns an Entity or `iroha::Entity::None` when no match exists. It searches the root itself and its descendants in depth-first tree order. Duplicate IDs are allowed; lookup returns the first match in the chosen subtree, so repeated Composites can reuse internal IDs.

A Composite can declare its own `node_id`, or an individual use can override it with `MyComposite().with_id("instance")`. The ID belongs to the Composite Entity itself, and its visual root can have a separate ID. `with_id(std::nullopt)` removes a recipe's assigned ID.

The live `NodeId` Payload is the source of truth. Lookup follows the current Iroha hierarchy and Payloads, so it reflects Slot changes, destruction, and renaming through `iroha::set<NodeId>()`.

## Tables

`Table` lays out Clockwork nodes in cells under a list of column headers. Supply one child per column in each row, in row-major order. Cells can contain interactive nodes such as buttons as well as text. For changing row counts, rebuild the table in a `Slot` while binding cell values to their sources normally.

```cpp
Table{.headers = {iroha::TextLiteral{"Item"}, iroha::TextLiteral{"Action"}}, .children = {
    SimpleText{.text = iroha::TextLiteral{"Apple"}}, Button{.text = iroha::TextLiteral{"Use"}},
    SimpleText{.text = iroha::TextLiteral{"Waterskin"}}, Button{.text = iroha::TextLiteral{"Use"}},
}};
```

## Layout sizing

A node can carry a `LayoutSizing` Payload to guide how a Row, Column or Table allocates space in its parent layout. `SizingMode` is `min`, `max`, `dp` or `weight`; `value` is the pixel or weight amount for `dp` and `weight`.

```cpp
Row{.children = {
    SimpleText{.text = iroha::TextLiteral{"Name"}}.shrink(),      // min: natural size, no grow
    Input<>{}.grow(),                    // max: take available space (default)
    Button{.text = iroha::TextLiteral{"Go"}}.fixed(80.f),    // dp: fixed extent along the layout axis
    SimpleText{.text = iroha::TextLiteral{"Detail"}}.grow(2.f),    // weight: share space 1:2 with grow()
}};
```

`shrink()`, `grow()`, `fixed(value)` and `grow(weight)` are fluent helpers on node recipes; the recipe materializes them as a live `LayoutSizing` payload. Layouts read the payload from each child, while Tables read it from cells to size their columns. Updating the payload triggers a layout refresh. Qt applies these hints on a best-effort basis, so exact results are not guaranteed.

## Visibility and NodePresentation

Every required node recipe accepts an optional `.visible` flag, defaulting to true. Supplying it creates the shared optional `NodePresentation` payload; when the payload is absent, the node is visible. `NodePresentation` is the shared place for node-wide presentation properties beyond visibility.

```cpp
Column{.visible = false, .children = {SimpleText{.text = iroha::TextLiteral{"Hidden"}}}};
```

Hiding a node affects presentation only: its live children, subscriptions and state are retained. Updating an existing `NodePresentation` payload with `entity.set(NodePresentation{.visible = true})` refreshes the presentation. The node payload's fluent `.hide()` and `.show()` helpers update it as well: `hide()` creates the payload if absent and updates subscribers; `show()` only updates an existing payload and does nothing when the payload is absent. Both helpers can also be chained on recipes.

```cpp
find_node(root, "label").get<SimpleText>()->hide();
```

## Dialogs

A `Dialog` wraps one child and starts hidden. Create a reusable Entity with
`Node{Dialog{.title = title, .is_modal = true, .child = content}}.create()`.
Call `entity.get<Dialog>()->show()`, `hide()`, or `close()`. Hiding only
changes visibility. Closing a dialog hides it and emits `DialogClosed`.
A one-shot dialog destroys its subtree after close listeners run.

`Dialog::popup(title, content)` and `Dialog::modal(title, content)` show
one-shot dialogs and return their Entities for subscriptions. Qt uses the
localized window title and honors modality. Keep a Qt Host available when opening a detached popup.

## Observable state and bindings

The state source of a binding is the Entity holding the Payload, whether that is the current Composite, another UI Entity or an unrelated game object. For example:

```cpp
SimpleText{}.watch(game, Score{}, [](SimpleText& text, int score) {
    text.set_text(iroha::TextLiteral{std::to_string(score)});
});

Input<int>{}.bind_two_way(game, Score{});
```

`Score` is a typed `StateMember` selector. When the source is omitted, the binding uses the current Composite context. Watchers subscribe directly to Iroha and release their observation when their node is destroyed. Typed node data remains accessible through the Entity, and node updates invalidate the presentation via propagating `NodeChanged` events. Presentation dispatch uses a scoped guard to prevent synchronous input feedback.

Calling a Composite with no arguments gives it fresh state on each construction. `Child.with(entity)` uses the specified Entity's Payload. `Child(context)` and `Child.with(context.state())` use the context's source; `Child(context, Member{})` and `Child.with(context.project(Member{}))` select a writable member view.

The `StateSource<T>` adapter routes reads, observers and edits to the actual state Entity, including projected edits that preserve sibling fields. `State<T>` remains a compatibility owner for applications that need a standalone Entity and snapshot history. `State::sub()` exposes a read-only projected view.

## Box

`Box` wraps a single child node and decorates its surface. Colors are 32-bit ARGB values (`0xAARRGGBB`), and border width and radius are in logical pixels. The default background and border are transparent, with zero width and radius.

```cpp
Box{
    .node_id = "panel",
    .border_color = 0xFF60A5FA,
    .border_width = 2,
    .border_radius = 10,
    .background_color = 0x303B82F6,
    .child = SimpleText{.text = iroha::TextLiteral{"Rounded Box"}},
}
```

The child can be any Clockwork node, including a layout. It participates in normal node lookup, state subscriptions and event propagation through the Box. The Qt presentation uses a solid rounded border and ARGB background, with room for the border around the child.

## Tabs

`TabsContainer` contains `Tab` children. Each Tab is a WrapperOf with a single content node, and its shared `Name` Payload provides the text label. An optional `TabTitle` Payload identifies a Clockwork node or Composite that can supply a richer tab label.

```cpp
TabsContainer{.children = {
    Tab{.name = iroha::TextLiteral{"Common controls"}, .child = Column{.children = {
        Button{.text = iroha::TextLiteral{"Click me"}},
        Slider{.value = 0.5f},
    }}},
    Tab{.name = iroha::TextLiteral{"Console"}, .title = SimpleText{.text = iroha::TextLiteral{"Console"}, .style = SimpleTextStyle::strong},
        .child = TextConsole{}},
}}
```

The optional `title` recipe realizes a separate title tree, referenced by `TabTitle::entity`. The tab owns a title tree created from a recipe, while an existing title node supplied through `Node::from_entity()` retains its original ownership. Its content remains the Tab's sole hierarchy child. A UIKit that supports custom tab headers can render the title entity. Otherwise, or if the title is absent, the `Name` value is used. Qt renders custom titles in its native tab bar.

The container's `selected` property defaults to the first tab (index zero). `select_tab(container, index)` changes the live selection and emits `TabSelected` with the index and selected Tab Entity. An invalid or already selected index has no effect. Switching tabs preserves the live content trees and their state, including subscriptions and console output while a page is hidden.

The gallery uses four tabs: Common controls, Console, Rich Text and Event Handling, sharing the same gallery state and event listeners.

## RichText

`RichText` displays formatted Markdown stored in its shared `RichTextContent` payload. `RichTextContent::markdown_source` holds the Markdown source of truth; the `RichText` payload identifies the node and carries subscriptions. A static initial value can be supplied directly with `.markdown_source` on the recipe; an attached `.watch(...)` still supplies the live value.

Human-facing fields use `iroha::Text`. Use a catalog reference for localized content or `TextLiteral` for verbatim content. See [Localization](LOCALIZATION.md) for catalog registration and Host locale configuration.

```cpp
RichText{.node_id = "notes", .markdown_source = iroha::TextLiteral{"## Notes"}};
RichText{.node_id = "journal"}.watch(JournalMarkdown{}, [](RichTextContent& content, const std::string& source) {
    content.markdown_source = iroha::TextLiteral{source};
});
```

The Qt realization uses `QTextBrowser` with Qt's GitHub-dialect Markdown reader and HTML disabled. CommonMark formatting, tables, task lists, strikethrough and underline are supported. Image syntax is not supported yet and is replaced by its alt text. Clicking a link emits `LinkClicked` on the `RichText` node with the target URL in `url`; links do not navigate. Replacing or updating the `RichTextContent` payload refreshes the presentation, while equal replacements are silent.

## Interaction events

Every Clockwork node can emit `InputEvent`. An Iroha listener on the node or an ancestor receives the event with its semantic `emitter` and `receiver`. The event carries the pointer or keyboard device type, on/off/move action, primary coordinates, pointer button masks, keyboard modifier mask, and a logical keysym and native keycode for keyboard events. `button` identifies the button that changed and `buttons` identifies all currently held buttons.

```cpp
root.listen<InputEvent>([](const iroha::Event<InputEvent>& event) {
    if (event.data->device_type == InputDeviceType::keyboard &&
        event.data->action == InputAction::off && event.data->keysym == "`") {
        event.stop_propagation();
    }
});
```

Qt supplies coordinates in host-window logical pixels with `z = 0`, mouse events (including Qt-synthesized mouse events), and key press/release events. For keys, coordinates describe the current mouse position, `keysym` is the printable logical symbol or a named key, and `keycode` is the native scan code (zero if unavailable). `text_input` identifies a keyboard target that edits text, including native editors contained in a Clockwork node. `repeat` identifies auto-repeat keyboard events. Stopping Iroha propagation leaves native Qt default interaction intact.

Hidden nodes retain their live child nodes and their state.

Semantic activation of an enabled `Button` or `IconButton` emits a `Clicked` event on its Entity. Input controls and radio groups emit `InputChanged<T>`, whose data contains the proposed input value. Clicking a rendered Markdown link in a `RichText` or `TextConsole` node emits `LinkClicked` on that node with the link URL in `url`; links do not navigate on their own. The events follow Iroha's normal parent propagation, so a UI root can listen for interactions and trigger actions on other Entities.

```cpp
iroha::listen<Clicked>(ui_root, [game](const iroha::Event<Clicked>& event) {
    // Use event.emitter to identify the clicked button.
    iroha::update<GameState>(game, [](GameState& state) {
        ++state.score;
    });
});
```

`on_click` and `on_change` remain DSL sugar for local event listeners. They react only to their own node's events. Interaction Behaviors emit events even without such callbacks; a listener decides whether to commit a proposed input value. Programmatic presentation refreshes suppress interaction emission to prevent feedback.

## TextConsole

TextConsole is a scrollable rich-text output buffer with optional input history and single-line or multiline input. Its output entries and history belong to the live node's `TextConsole` Payload, independent of the renderer.

```cpp
TextConsole{
    .node_id = "console",
    .prompt = iroha::TextLiteral{"> "},
    .history = true,
    .multiline = false,
}.on_submit(execute_command)
 .completion(complete_command);
```

The submission handler receives a `std::string`. It is sugar for the console's `ConsoleSubmitted` event, whose `text` field contains the submitted input. Other entities can listen for this event through the normal Iroha hierarchy. The completion handler takes the current input as a string and returns a `std::vector<std::string>` of complete replacement inputs.

Use the live node to append output from any Behavior or state subscription.

```cpp
if (auto* console = find_node(root, "console").get<TextConsole>()) {
    console->print("World initialized.");
    console->warn("Entity has no World.");
    console->error("Unknown component type.");
    console->important("A new session started.");
    console->note("Connected.");
    console->markdown(iroha::TextLiteral{"**Welcome** to the console."});
}
```

`clear()` empties the output buffer and preserves input history. Output methods trigger a presentation refresh. `submit(text)` triggers the semantic submission Behavior on a live console, and empty submissions are ignored. Submitting does not echo input automatically, so the application can choose its own output style.

For log and event viewers, use `TextConsole{.show_input = false}` to omit the entire input row, including the prompt and Send button. Input history records consecutive identical submissions only once. Each submission still emits its own event.

The Qt realization uses `QTextBrowser` for selectable, styled output and a separate editor for input. It follows appended output while scrolled to the bottom and preserves the position when reading earlier entries. Enter submits single-line input; multiline input uses Enter for newlines and Ctrl+Enter to submit. The Send button works in either mode. Up and Down recall history (Ctrl+Up and Ctrl+Down in multiline mode), and Tab cycles through completion candidates when configured. Markdown links in output emit `LinkClicked` from the console node.

The gallery includes a TextConsole that echoes input in note style, watches the entire gallery state, and listens for the demo button's `Clicked` event by matching its node ID. State changes and button clicks are printed in human-readable form. The Common controls tab is a two-column Table with its label column sized to `min`. The Rich Text tab demonstrates live Markdown editing, counts `LinkClicked` events from its preview in a `min`-sized counter row; the Event Handling tab holds the counter demo.
