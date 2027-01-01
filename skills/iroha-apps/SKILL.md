---
name: iroha-apps
description: Develop C++23 apps and games with Iroha CAT, Aleph declarations, Clockwork UI, and Parlay. Use for Traits, Properties, entity state, simulation, reactive UI and navigation, scripted interactions, and Xmake/SDK integration.
---

# Build apps with Iroha

Start in the app's checkout and read its local instructions, build targets, and nearest example or test. Use the API map below before opening framework source. If a signature or behavior is missing, open [the source index](references/source-index.md) and search only the relevant file and symbol. The app's installed SDK is the authority if it differs from the producer checkout.

Keep simulation and domain rules independently testable. Use Entities for objects with identity, typed Payloads for state, and Behaviors for operations. UI reads state and issues domain commands. Parlay authors interactions and exposes presentation state independently of the UI. Advance simulation time explicitly. The current libraries are in-memory C++ modules.

## Aleph declarations and startup

For new app types on an Aleph-enabled target, declare Traits, Payloads, and Components in `.aleph` and write Behavior bodies in C++. Use the app's existing native C++ conventions when its target or SDK predates Aleph. Read [the Aleph reference](references/aleph.md) when adding declarations, binding implementations, or changing startup.

- Start with `module app::domain`. A Trait Property uses `name: Text!` for read-only or `enabled: Bool` for read/write. A Component uses `implement TraitName`, `require SharedPayload`, and `own OwnedPayload`. The primary C++ module re-exports its generated partition with `export import :types;`.
- Aleph imports referenced siblings automatically. In `app::domain`, write `objects::Name`, `::objects::Name`, or `app::objects::Name` to use a sibling type. Reserve explicit `import` declarations for top-level modules such as `parlay`.
- In the module namespace, define `void implement_module()` and call `iroha::implement<MyComp>({...})`. Each implemented Trait has a named group with `.behaviors`, `.get`, and `.set` as applicable. Component-specific Behaviors, `.factories` for Aleph `factory` declarations, and the optional `.on` lifetime group (`initialize`, `destroy`, `load`, `unload`) go at the top level. Payload requirements and Trait bindings come from Aleph.
- A Trait and Component can share a name in one module. For `trait Entry` and `component Entry`, C++ uses `Entry` for Trait lookup and `Entry::Component` for Component implementation and construction. Aleph signatures can name the Trait.
- Add `aleph` to targets with `.aleph` sources and `aleph.app` with `{namespace = "app"}` to the executable. Import `app.generated` and call `init_iroha()` at startup. Top-level Aleph imports determine dependency order. Generated startup runs each group once and registers its Payloads before calling its implementation hooks.

## Iroha — `import iroha;`

### Traits and Properties

Use Traits for an Entity's public domain API. Put commands and rules in Component Behaviors. Expose readable values through Properties and provide setters when assignment is a meaningful operation. Keep Payload access for Behavior implementations, construction, and reactive subscriptions.

Isekai's Aleph `Item` Trait is implemented by `Item::Component`. The UI and Console use the same interface.

```cpp
if (auto item = entity.trait<isekai::items::Item>()) {
    unsigned count = item->quantity;
    auto uses = item->uses.get(); // optional<int>, absent for items that cannot be used
    auto result = item->use(player); // UseResult
}
```

- **Trait lifetime.** Each Entity can provide a given Trait once. Lookup returns an optional. A cached Trait or Property stays bound to its original provider. In callbacks, capture the Trait value and check `is_alive()` before calling it. Look up the Trait again when the callback should follow a replacement provider.
- **Property access.** Use `.get()` with `auto`, for chaining, or to read the value before assigning it to another Property. Assignment dispatches to the setter. Call a Behavior method directly if its return value matters.

- **Human-facing text.** Use `"key"_t(arg("count", 3)).fallback("Found {$count}.")` for deferred MF2 text and `TextLiteral{value}` for verbatim content. Clockwork displays `Text`, using the root's World `LocaleConfig` or the Host override. Parlay step IDs derive keys under `interactions.<name>` by default. See [localization and catalog setup](references/source-index.md) when configuring catalogs.
- **Factory-supplied owned data.** Use `e.add<C>(owned(std::move(payload)), owned(other))`. Each supplied type must match a distinct `.owned` requirement. Omitted requirements use their declared constructors. Move-only values work. Seeds are available before initialization and are destroyed if creation rolls back.
- **Identity and lifetime.** `Entity::create()`, `Entity::create(world)`, `Entity::create_named(world, name)`. Handles are generational, non-owning values. `Entity::None` represents a missing entity. Use `is_alive()` for liveness. `destroy()` removes the entity and its data. `destroy_tree()` also destroys descendants. Serialize table and payload operations.
- **Data and contracts.** `e.add(value)` or `e.emplace<T>(args...)` creates shared data. `e.get<T>()` returns a nullable pointer. Use `e.add<C>()`, `e.component<C>()`, and `e.remove<C>()` for concrete Component lifecycle and implementation access. An optional `.on` lifetime group supplies `initialize` and `destroy` Behaviors taking `const Component&`; initialize runs after Payload construction and destroy runs before payload teardown. Use `self.call<&C::behavior>(args...)` for concrete dispatch inside an implementation. Each Entity admits one instance per Component type. `self.get<T>()` accesses owned data and `self.shared<T>()` accesses shared data. Component removal destroys its owned data. Shared data lasts with the Entity. For handwritten contracts, use the [native CAT registration API](references/aleph.md#native-c-components).
- **State and events.** `e.set(value)` suppresses equal updates for comparable payloads. `e.update<T>([](T& next) { ... })` edits a copy of the latest committed state. `e.emit_state(value)` always replaces and notifies. Observe with `e.observe<T>(handler)` and read immutable `event.data->previous/current` snapshots. Reacquire data pointers after replacement. Direct mutation is silent. General typed events use `e.emit(EventData{...})` and `e.listen<EventData>(handler)`. Handlers receive `emitter`, `receiver`, and `data`. Use `e.unobserve(id)` for teardown. Reentrant reactions queue, so use `after_events(...)` when subsequent work needs their committed effects.
- **Hierarchy and factories.** `child.set_parent(parent, propagate = true)`, `child.clear_parent()`, `wrapper.set_child(child)`, and `parent.children()`. Use `children()` for both multi-child parents and single-child wrappers. Events visit local observers before bubbling through propagating parent links. `Factory<Args...>{.build = ...}` builds into a provided Entity. Call it to create a new Entity or use `apply(entity, args...)` to populate an existing one.
- **World Traits.** Use `world trait Journal { … }` in Aleph or derive from `iroha::WorldTrait<Journal>` in C++. Install the provider on the World. `entity.trait<Journal>()` and `self.trait<Journal>()` look on the associated World, or locally if the receiver is itself a World. Missing Worlds or providers return an empty optional. This applies to `World` and `WorldClock`. A cached Trait stays bound to its original World when the receiver changes Worlds.
- **World and clock.** `World::create({.epoch = ..., .time_scale = ..., .paused = ...})` provides the `World`, `WorldClock`, and `EntityRegistry` Traits. World association is explicit and independent of parenting. Use `world.trait<EntityRegistry>()` with `insert(name, e)` and `find(name)`. Use `self.trait<WorldClock>()` in a Behavior to call `advance(elapsed)`, `ticker(interval, [offset,] handler)`, `alarm(deadline, handler)`, or `timer(delay, handler)`. Read `elapsed` and optional `timestamp`. Set `time_scale`, `paused`, and optional `epoch`.
- **History.** Use `History::attach(e)` to install and obtain the Trait, or `e.trait<History>()` for lookup. Call `push({path, optional_entity_handle})`, `replace(entry)`, and `pop()`. Read `current` or the full `state` snapshot. Replace on empty inserts an entry. Pop on empty is a no-op. Observe `HistoryState` for changes.

## Clockwork — `import clockwork.ui;`

When creating or restructuring a UI, read the [Clockwork node reference](references/clockwork.md) before choosing builders. It lists the built-in nodes and their APIs, including tabs, navigation, and layout.

- **Recipes and realized nodes.** Use designated builders such as `Column{.children = {SimpleText{.text = iroha::TextLiteral{"Hi"}}, Button{.text = iroha::TextLiteral{"Go"}, .on_click = handler}}}`. `clockwork::ui::Component` aliases `Node`, distinct from `iroha::Component`. `Node{recipe}.create()` returns the realized entity. Use `.node_id` and `find_node(root, id)` to locate a realized descendant. Containers include Row, Column, Stack, Table, Box, Slot, TabsContainer and Tab. Slot replaces or clears its owned child tree. `NavigationSlot{.history = h, .routes = {{"/", Home{}}}}` uses a History entity. Alternatively set `.resolve` to a Behavior taking `const HistoryEntry&` and returning `optional<Node>`. Empty or unmatched routes clear the slot.
- **State and composition.** `Composite<T>{.build = [](auto ctx) -> Node { ... }}` builds a subtree per mount. Use `ctx.state().snapshot()` for reads and `ctx.update(edit)` for writes. `State<T>` owns a source and `StateSource<T>{entity}` adapts a shared payload on an existing entity. Bind a composite with `.with(entity)`, `.with(source)`, or `.with(shared_state)`. `Child(ctx)` shares the context source. `Child(ctx, StateMember<&T::field>{})` projects it.
- **Bindings and input.** `.watch(StateMember<&T::field>{}, handler)` receives the node and selected value, including initial delivery. Use `.watch(other_entity, selector, handler)` for game state elsewhere. `WholeState<T>{}` gives a `StateUpdate<T>` with previous/current snapshots. `.bind(selector)` uses the node's default setter. `.bind_two_way(selector, ctx)` or `.bind_two_way(entity, selector)` also writes user edits through the state source. Keep semantic actions in domain handlers. For external subscribers use typed `Clicked`, `LinkClicked`, `InputChanged<T>`, `InputEvent`, and `ConsoleSubmitted` events. Clockwork owns mount subscriptions. Retain manual `Subscription` values for their intended lifetime.
- **Qt boundary.** `import clockwork.qt;` and construct `clockwork::qt::Host host{window}; host.set_root(recipe_or_entity);`. The QWidget outlives Host and starts without a layout. Host owns roots made from recipes. The caller owns a supplied root entity. Use headless tests for semantic state and real interaction checks for toolkit behavior.

## Parlay — `import parlay;`

- `interaction("id", {...}, options)` creates a reusable definition Entity. `line`, `narration`, and `action` await acknowledgment. Contiguous sibling `choice` (action) or `reply` (spoken) steps form one menu. The chosen branch runs its nested steps and naturally continues after the menu. Use `node("anchor", {...})`, `jump("anchor")`, `end()`, and `yield_turn(actor)`. Builders accept static or dynamic text. Modifiers include `.actor(name)`, `.category(name)`, `.needs(label, predicate)`, and `.on_enter(effect)`. A false condition skips an ordinary step and its children. Disabled choices remain visible.
- Use `definition.trait<Interaction>()` to read `name`, `category`, and `steps()`. Call `start({.player = player, .npc = npc, .world = world, .actors = {...}})` on the Trait to create a session and run to its first boundary. Behaviors use `Context` with `session`, `world`, `player`, `npc`, and `actor(name)`. Keep session-local Payloads on `ctx.session` and lasting game state on game Entities. `InteractionOptions::setup` initializes session data and `effect(handler)` runs without a presentation step.
- On a session, use `trait<Session>()` for `state`, `status`, `message`, and `choices` and call `advance()`, `choose(id)`, `refresh_choices()`, or `cancel()`. Observe `InteractionState` for later snapshots. Commands report acceptance and can queue during event delivery. Use the current menu's opaque choice IDs, which change on refresh. Listen for `ChoiceSelected` and `InteractionFinished`. Terminal state remains inspectable until the caller destroys the session.

## SDK and validation

Use the consumer's Xmake configuration and C++23 imports. For local consumers, publish from Iroha with `./publish-local.ps1` as needed, then consume `build/sdk/sdk-packages.lua` with `add_requires` and `add_packages`. `IROHA_SDK` is the recommended override variable. Match platform, architecture, mode, compiler/runtime, and Qt kit across producer and consumer. Keep clangd and the compiler on the same LLVM build when reading compiled modules. Build and test the consumer's affected target.
