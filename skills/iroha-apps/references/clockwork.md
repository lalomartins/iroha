# Clockwork nodes

Import `clockwork.ui` and use `clockwork::ui`. Builders are aggregate recipes. Set `.node_id` and use `find_node(root, id)` to retrieve a realized node's Entity, then `entity.get<NodeType>()` for its payload. `Component` is an alias for the type-erased `Node`.

Human-facing builder fields take `iroha::Text`. Use a catalog key such as `"inventory.title"_t` or wrap verbatim content with `iroha::TextLiteral{value}`. Input values and node identifiers are strings.

## Containers and navigation

| Node | Builder fields and operations |
|---|---|
| `Row`, `Column`, `Stack` | `.children = {...}`. Horizontal, vertical, and layered layouts respectively. |
| `Table` | `.headers` is a list of column labels. `.children` contains cells in row-major order. |
| `Separator` | Divider. |
| `Box` | One `.child`, `.border_color`, `.background_color` (ARGB), `.border_width`, `.border_radius`. |
| `Dialog` | One `.child`, `.title` as Text, `.is_modal`, and `.one_shot`. Call `show()`, `hide()`, or `close()` on the live Payload. `Dialog::popup(title, child)` and `Dialog::modal(title, child)` show one-shot dialogs and return their Entities. Listen for `DialogClosed` before one-shot teardown. |
| `Slot` | Optional initial `.child`. On the realized payload, use `set_child(node)`, `clear()`, `empty()`, or `child()`. Replacing or clearing destroys the old subtree. |
| `NavigationSlot` | `.history` is an Iroha Entity with `History`. Supply `.routes = {{path, node}, ...}` or `.resolve` taking `const HistoryEntry&` and returning `std::optional<Component>`. Missing or unmatched entries leave the slot empty. |
| `TabsContainer` | `.children` contains `Tab` nodes. `.selected` is the initial zero-based index, default `0`. Call `select_tab(entity, index)` to set the active tab. Listen for `TabSelected` with `index` and `tab`. |
| `Tab` | `.name` is the header label. Optional `.title` supplies a custom header node where supported. `.child` is the single content node. |

Use `TabsContainer` for switching among peer views within the same screen. Use `NavigationSlot` for history-backed routing and back navigation.

```cpp
TabsContainer{.node_id = "panels", .children = {
    Tab{.name = iroha::TextLiteral{"Inventory"}, .child = InventoryView()},
    Tab{.name = iroha::TextLiteral{"Map"}, .child = MapView()},
}}
```

## Layout sizing

Guide Row, Column and Table allocation with a `LayoutSizing` Payload: `SizingMode` is `min`, `max`, `dp` or `weight`, with `value` used for `dp` (fixed pixels along the layout axis) and `weight` (share of available space). Fluent helpers on node recipes create the Payload and return the recipe: `.shrink()` (`min`, natural size, no grow), `.grow()` (`max`, fill available space; the default), `.fixed(100.f)` (`dp`) and `.grow(2.f)` (`weight`).

```cpp
Row{.children = {
    SimpleText{.text = iroha::TextLiteral{"Name"}}.shrink(),
    Input<>{}.grow(),
    Button{.text = iroha::TextLiteral{"Go"}}.fixed(80.f),
}}
```

Rows and Columns read sizing from their children; Tables use cell sizing to size columns. Update a live node with `entity.set(LayoutSizing{...})`. Qt applies sizing approximately.

## Visibility

Every required node recipe accepts optional `.visible` (default `true`). Setting it creates a shared `NodePresentation` payload; an absent payload means the node is visible. Update an existing payload with `entity.set(NodePresentation{.visible = false})` to show or hide the node reactively. On live node payloads, `.hide()` adds the payload if absent and updates subscribers, while `.show()` updates an existing payload and does nothing when absent; both also chain on recipes. Hidden nodes keep their live children and state.

## Display and controls

| Node | Builder fields and operations |
|---|---|
| `SimpleText` | `.text`, `.style = SimpleTextStyle::title` or another style such as `normal`, `strong`, `header1`, `caption`. `set_text(Text)`. |
| `RichText` | Markdown display node. Give initial/static content with `RichText{.markdown_source = iroha::TextLiteral{"..."}}`. Content is a separate `RichTextContent` payload with `.markdown_source`; update it with `.watch(selector, [](RichTextContent& content, const std::string& source) { content.markdown_source = iroha::TextLiteral{source}; })` or replace the payload with `RichTextContent{...}`. Tables and common GitHub Markdown formatting render; image syntax becomes alt text for now. Clicking a link emits `LinkClicked` on the node with its target in `url` instead of navigating. |
| `Button` | `.text`, `.on_click` (`void()`), `.enabled`. `activate()` dispatches activation on a realized button. |
| `IconButton` | `.icon = Icons::back` or `Icons::forward`, `.label`, `.on_click`, `.enabled`. Also has `activate()`. |
| `Toggle`, `Checkbox` | `.value` (`bool`), `.on_change(bool)`, `set(bool)`. |
| `ProgressBar`, `Slider` | `.value` (`float`, 0–1), `set(float)` clamps to range. Slider also has `.on_change(float)`. |
| `Input<>` | String `.value`, `.lines` (default `1`), `.on_change(string)`, `set(string)`. |
| `Input<int>`, `Input<float>` | Numeric `.value`, `.min`, `.max`, `.on_change(T)`, `set(T)` clamps to range. |
| `RadioGroup<T>`, `Radio<T>` | Group has `.value`, `.children`, `.on_change(T)`, `set(T)`. Each option has `.value` and `.text`. Use matching explicit types, such as `Radio<int>`. |
| `TextConsole` | `.prompt`, `.placeholder`, `.history`, `.multiline`, `.show_input`. Chain `.on_submit(handler)` and `.completion(handler)`. On the payload use `print`, `warn`, `error`, `important`, `note`, `markdown`, `clear`, or `submit`. |

Use `Composite<T>{.build = ...}` for reusable stateful recipes. See the main skill for state binding and the [source index](source-index.md) for targeted implementation or example lookups.
