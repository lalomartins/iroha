# Iroha consumer source index

Paths are relative to the Iroha producer checkout unless indicated otherwise. Search for the listed symbols before reading a module.

For `Text`, MF2 catalogs, or locale configuration, start with `docs/LOCALIZATION.md`. The value API lives in `iroha/src/localization.cppm` and YAML parsing and formatting live in `iroha/src/localization.cpp`.

| Need | File | Search anchors |
|---|---|---|
| CAT API and behavior examples | `docs/CAT.md`, `iroha/demo/helloworld.cpp` | `ComponentDefinition`, Trait properties, Events, `observe`, World and clock examples |
| Aleph app contracts, C++ implementations and startup | `docs/ALEPH.md`, `aleph/tests/smoke.aleph`, `aleph/tests/smoke.cppm`, `aleph/tests/objects.aleph`, `aleph/tests/main.cpp` | `Entry::Component`, `implement_module`, `implement<Entry::Component>`, `app.generated`, `init_iroha` |
| Aleph Xmake and SDK wiring | `docs/TOOLCHAIN.md`, `aleph/tests/xmake.lua`, `aleph/tests/sdk/xmake.lua`, `aleph/rules/aleph/xmake.lua` | `aleph`, `aleph.app`, generated sources, module scanning |
| App-level Trait and Property usage | `src/items.aleph` and `src/items.cppm` in the Isekai checkout, with callers in `src/console.cppm` and `src/ui.cpp` | `Item`, `Item::Component`, `trait<items::Item>` |
| Entity, component, payload, events, factories, world, clock, registry, history | `iroha/src/core.cppm` | `class Entity`, `class Component`, `component_behaviors`, `StateEvent`, `after_events`, `struct Factory`, `WorldClock`, `HistoryState` |
| Hierarchy and cleanup | `iroha/src/hierarchy.cppm` | `register_hierarchy`, `set_parent`, `set_child`, `children_of`, `destroy_tree` |
| Iroha public module entry and semantic fixtures | `iroha/src/iroha.cppm`, `iroha/tests/cat.cpp` | Module re-exports, lifecycle, observation, clocks, `verify_history` |
| Clockwork binding, UI DSL and runtime | `clockwork/src/ui.cppm` | `StateSource`, `RequiredComponent`, `ComponentSubscriptions`, node names, `Node::populate`, `CompositeContext`, `Composite`, `find_node` |
| Clockwork composition examples | `clockwork/src/demo/counter.cppm`, `clockwork/src/demo/gallery.cppm`, `clockwork/tests/composition.cpp` | Counter context and Slot, gallery control recipes, projected state, event routing, `verify_navigation_slot` |
| Qt host and realization | `clockwork-qt/src/qt.cppm`, `clockwork-qt/src/qt.cpp` | `Host`, `render_content`, `render_wrapper`, `render_tabs`, input router |
| Qt runnable example and interaction tests | `clockwork-qt/demo/main.cpp`, `clockwork-qt/tests/interaction.cpp` | Host lifetime, mounting, actual input and rendering checks |
| Parlay authoring and execution | `parlay/src/parlay.cppm`, `docs/PARLAY.md` | `Interaction`, `Session`, `Node`, `Participants`, `Context`, `InteractionState`, `interaction` |
| Parlay examples and edge cases | `parlay/demo/main.cpp`, `parlay/tests/execution.cpp` | CLI presenter, example selector, branches, queued effects, stale choices, independent sessions |
| SDK and target wiring | `publish-local.ps1`, `build-rules/sdk-packages.lua`, root and per-library `xmake.lua`, `docs/TOOLCHAIN.md` | `iroha-sdk`, install paths, packages, module scanning and toolchain |
| Architecture and UI design boundaries | `AGENTS.md`, `docs/ARCHITECTURE.md`, `docs/CLOCKWORK.md` | Entity semantics, presentation separation, scope and deferred work |

For a real consumer, use the app's own `xmake.lua` and tests as the integration reference. Find the module by declaration if the implementation is split across files.
