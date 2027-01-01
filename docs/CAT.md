# Composite Architecture of Types (CAT)

CAT is Iroha's core object model. Entities have identities and are composed from Components that associate Payloads with Behaviors. Traits give callers typed access to those Behaviors, and Events let entities communicate.

This tutorial uses the runnable [Hello World demo](../iroha/demo/helloworld.cpp). Build and run it from the repository root with Xmake.

```sh
xmake build iroha-helloworld
xmake run iroha-helloworld
```

The demo creates an entity that can greet someone and change their name. Two components share the name, while the greeting component maintains its own count.

## Core concepts

| Concept | In Iroha | In the demo |
|---|---|---|
| Entity | An identity represented by a 32-bit generational handle | The object that greets |
| Component | A collection of behaviors and required payloads | `Greeter`, `Renamer` |
| Payload | A C++ data type stored in a global per-type table | `Name`, `GreetingCount` |
| Behavior | A callable with a C++ function signature | `greet`, `rename` |
| Trait | A typed behavior interface exposed by a Component | `Greeting` |
| Event | A typed notification delivered to listeners | `StateEvent<Name>` |

An entity can exist on its own, and each entity can have at most one instance of a given component type.

## 1. Declare the payloads and component contracts

```cpp
#include <iostream>
#include <string>

import iroha;

using namespace iroha;

struct Name {
    std::string value = "world";
    bool operator==(const Name&) const = default;
};

struct GreetingCount {
    int value = 0;
};

struct Greeter {
    Behavior<void(const Component&)> greet;
};

struct Renamer {
    Behavior<void(const Component&, const std::string&)> rename;
};
```

`Name` and `GreetingCount` are ordinary C++ types. Iroha keeps a table for each registered payload type and owns the individual objects in those tables.

`Greeter` and `Renamer` are component contracts. Their C++ types identify the component types, while their members specify the available behaviors and signatures. A `Behavior<R(Args...)>` can hold a compatible callable, such as a lambda, and be invoked through its call operator.

Component behaviors in this example take a `const Component&` called `self` so they can identify the entity and access its payloads. Other behaviors can have their own signatures, including the event-driven behaviors used by observers.

## 2. Register the component definitions

The component definition supplies implementations of the behaviors in its contract and declares the payloads needed by its instances. Register each definition once, before creating instances of that type.

```cpp
define(ComponentDefinition<Greeter>{
    .behaviors = {
        .greet = [](const Component& self) {
            auto& name = *self.shared<Name>();
            auto& count = *self.get<GreetingCount>();

            std::cout << "Hello, " << name.value << "! (greeting "
                      << ++count.value << ")\n";
        }
    },
    .shared = {require_payload<Name>()},
    .owned = {require_payload<GreetingCount>()},
    .on = {
        .initialize = [](const Component& self) {
            component_behaviors<Greeter>().greet(self);
        },
    },
});
```

A `Greeter` needs two payloads. `Name` is shared, so other components of the same entity can access it. `GreetingCount` is owned by this particular `Greeter` instance. The definition groups these requirements in its `shared` and `owned` vectors.

The distinction determines the storage key used in each payload's table.

| Payload ownership | Storage key | Lifetime |
|---|---|---|
| Shared | Entity, empty component ID | Entity |
| Owned | Entity, component ID | Component instance |

Components requiring owned payloads receive unique 64-bit component IDs when instantiated. The `Component::id()` accessor returns an optional ID, which is empty for components with only shared payloads or no payloads.

The optional `on.initialize` Behavior runs once per component creation, after all required payloads are available and the instance is registered. Here it invokes `greet` to print the initial greeting. A definition can also supply `on.destroy`, which runs before the component is removed or its entity is destroyed while its payloads are still available. `on.load` and `on.unload` are lifecycle hooks for persistence integration.

The second component can mutate the same `Name` payload.

```cpp
define(ComponentDefinition<Renamer>{
    .behaviors = {
        .rename = [](const Component& self, const std::string& name) {
            self.entity().set(Name{name});
        }
    },
    .shared = {require_payload<Name>()}
});
```

## 3. Create an entity and its components

```cpp
Entity entity = Entity::create();
entity.add(Name{"world"});

entity.add<Greeter>();
const auto& renamer = entity.add<Renamer>();
```

`Entity::create()` allocates an identity.

`Entity` is a 32-bit typed handle. Its zero value, `Entity::None`, represents an absent Entity and converts to false in a condition. Lookup operations that return Entities use this value when no match exists.

When Iroha creates the `Greeter`, it reuses the existing `Name` and creates its owned `GreetingCount`. When it creates the `Renamer`, it reuses the same `Name`. If we omitted the explicit `entity.add()` call, the first component requiring it would create the shared payload automatically.

The `entity.add<C>()` overload creates a Component of registered type `C` and returns its instance. The value overload `entity.add(payload)` creates shared data, while `entity.emplace<T>(args...)` constructs shared data directly in its storage. The returned `Component` references represent live instances. Each provides its entity, type (`type()`) and optional instance ID (`id()`). The behaviors and payload requirements are held in the registered type definition. All instances of a component type use the same definition.

Given an entity handle, you can retrieve one of its existing components with `entity.component<Greeter>()`. This returns a pointer to the instance, or `nullptr` if it is absent.

Use `clone_tree(source)` to copy a template hierarchy into the source's World and leave its root unparented. Use `clone_tree(source, parent)` to copy into the parent's World and attach the completed tree. Destination observers see the complete clone in the attachment notification. Copy-constructible shared payloads are copied by value, and descendant entities receive fresh identities. Components are initialized with fresh owned data before their entities are attached. Observers and parent/child links are rebuilt. Entity handles stored inside user payloads retain their values. Cloning a World or cloning into the source subtree is rejected.

## 4. Observe payload changes

```cpp
entity.observe<Name>([](const StateEvent<Name>& event) {
    if (const auto* greeter = event.receiver.component<Greeter>()) {
        component_behaviors<Greeter>().greet(*greeter);
    }
});

component_behaviors<Renamer>().rename(renamer, "Iroha");
component_behaviors<Renamer>().rename(renamer, "Iroha"); // Unchanged; no greeting.
```

`observe<Name>()` registers a behavior that receives a typed event whenever a `Name` replacement is emitted to this entity. The renamer uses `set<Name>()` to commit a changed payload and notify observers. Our observer finds the current greeter and invokes its behavior. Because `Name` defines equality, renaming it to the same value again produces no event.

Inside the behavior, `self.shared<Name>()` looks up the entity's shared name, and `self.get<GreetingCount>()` selects the payload owned by the greeting component. Both methods return pointers that can be dereferenced when the required payloads exist, or `nullptr` when absent. A component without an ID has no owned payloads, so its `get<T>()` always returns `nullptr`.

With an entity handle, use `entity.get<T>()` to look up shared payloads. Use the Component instance for owned data, or the free function `get<T>(entity, id)` if you have its component ID.

The first two lines of output are

```text
Hello, world! (greeting 1)
Hello, Iroha! (greeting 2)
```

The change made by the renamer is visible to the greeter because they access the same shared payload. The observer automatically triggers the second greeting.

## 5. Destroy and recreate components

```cpp
entity.remove<Greeter>();
entity.add<Greeter>();
```

Destroying the `Greeter` removes its owned `GreetingCount`. The shared `Name` remains on the entity even when no component requires it. The new `Greeter` receives a new component ID and a fresh count, and it reuses the existing name.

The new component's initialize Behavior triggers the final greeting.

```text
Hello, Iroha! (greeting 1)
```

Pointers and references to a destroyed component or payload become invalid, so retrieve the new instance after recreation.

Finally, destroy the entity.

```cpp
entity.destroy();
```

This destroys all of its remaining components and payloads and releases the entity handle. The old handle becomes invalid. A subsequent entity allocation may reuse the handle's slot with a new generation, protecting lookups from stale handles.

## Traits

Use Traits as the public behavior API for entities. A Trait is a typed interface that multiple Component definitions can implement. A caller only needs the entity and the Trait type.

```cpp
struct Greeting : iroha::Trait<Greeting> {
    void greet() const { call<&Greeting::greet>(); }
};

// In the Greeter ComponentDefinition:
// .implements = {iroha::implement<Greeting>().bind<&Greeting::greet, &Greeter::greet>()},

if (auto greeting = entity.trait<Greeting>()) {
    greeting->greet();
}
```

Each binding checks the method signature against the Component's `Behavior` at compile time. The implementation receives its own Component as `self`, so it can use that instance's payloads. Bind every callable method when defining an implementation. Invoking an unbound method throws `std::logic_error`.

`entity.trait<T>()` returns an empty optional when the entity has no provider. Use `trait->entity()` to recover the bound Entity handle. An entity can have only one provider of a given Trait at a time. Adding a second provider throws and rolls back the attempted addition. A previously looked-up Trait remains tied to its original Component instance. Capture it by value in a callback and check `trait.is_alive()` before calling it. Removal or destruction makes that check false permanently, even if a new provider of the same type is attached. Invoking an expired Trait throws `std::logic_error`. Look it up again explicitly when the callback should follow replacement providers.

### Trait properties

Declare a property on an aggregate Trait with `Trait<T>` as its first base. Initialize the property with `{*this}` so it captures the same provider as the Trait. Bind its getter and optional setter just like any other Trait method.

```cpp
struct Counter : iroha::Trait<Counter> {
    int read() const { return call<&Counter::read>(); }
    void write(int value) { call<&Counter::write>(value); }
    iroha::Property<int, &Counter::read, &Counter::write> count{*this};
};

if (auto counter = entity.trait<Counter>()) {
    int value = counter->count;
    counter->count = value + 1;
    auto next = counter->count.get();
}
```

Omit the setter template argument for a read-only property. Use `.get()` for `auto` deduction, chained member access, and copying a value between properties. Copying the property itself retains a live reference to the same provider. Assignment invokes the setter and discards its return value. Call the setter method directly when you need its result.

## General events

An `Event<T>` contains the originating Entity (`emitter`), the receiving Entity (`receiver`), and immutable typed event data (`std::shared_ptr<const T> data`). Event data can be an ordinary C++ type, without being registered or stored as a Payload on the emitter.

```cpp
Entity entity = Entity::create();

struct DamageTaken {
    int amount;
};

entity.listen<DamageTaken>([](const Event<DamageTaken>& event) {
    std::cout << event.data->amount << '\n';
});

entity.emit<DamageTaken>({20});
entity.destroy();
```

`listen<T>()` registers a typed event listener on an Entity, automatically creating its Observable Component if needed. `emit<T>()` delivers the event to matching listeners, including on propagating ancestors. Any Behavior can emit an event. Remove a listener by calling `entity.unobserve(id)` with its returned ID.

## Observables and partial updates

Use `component.observe<T>(handler)` and `component.update<T>(edit)` for a component's owned payload. The update uses the same copy-and-compare semantics as `entity.update<T>()`. Owned notifications are local to that component's payload and carry immutable previous and current snapshots. Remove a subscription early with `component.entity().unobserve(id)`. Removing the component expires its subscriptions and discards pending edits for that instance.

The built-in `Observable` Component requires the `Observers` shared payload. You can create it explicitly with `entity.add<Observable>()`, or let `observe()` create it automatically. An observation belongs to the receiving entity, so it can also observe events propagated from descendants that have the relevant data.

Destroying the Observable Component deactivates delivery on that entity. Its shared observer registry survives, following the usual shared payload lifetime rules. Recreating the Component reactivates the existing registrations; `unobserve()` can remove registrations while the Component is absent.

```cpp
Entity entity = Entity::create();
entity.emplace<Name>();

auto observer = entity.observe<Name>([](const StateEvent<Name>& event) {
    std::cout << event.data->previous->value << " -> " << event.data->current->value << '\n';
});

entity.emit_state(Name{"another name"});

entity.unobserve(observer);
```

A `StateEvent<T>` is an alias for `Event<PayloadChanged<T>>`. Its event data contains immutable previous and current Payload snapshots (`std::shared_ptr<const T>`). Their values remain available even if the live Payload changes again. `observe<T>()` is shorthand for `listen<PayloadChanged<T>>()`. The unconditional `emit_state<T>()` operation commits a complete replacement before emitting the state event. Direct assignment through a mutable Payload pointer remains available for silent changes.

Use `set<T>()` for change-aware assignment. Passing the very same stored payload object is a no-op. If the type supports equality, a distinct but equal object is also a no-op. Otherwise, a distinct object is considered a change. A changed value is always committed, with event snapshots and delivery only when a matching observer exists on the entity or along its propagating parent chain.

```cpp
entity.set(Name{"another name"}); // Equal to the last emitted value.
entity.set(Name{"a new name"});
```

This prevents feedback loops in which an observer writes the value it just received. Use `emit_state<T>()` when a state event should be delivered even if the value compares equal.

To modify selected fields, use a copy-and-edit operation.

```cpp
struct Appearance {
    std::string theme = "light";
    int scale = 100;
    bool operator==(const Appearance&) const = default;
};

entity.emplace<Appearance>();
entity.update<Appearance>([](Appearance& next) {
    next.theme = "dark";
});

entity.destroy();
```

The edit receives a copy of the latest committed payload. Other fields retain their values, and the complete result goes through the same change detection as `set<T>()`. Emissions, sets and edits requested from an observer are queued until delivery of the current event finishes, preserving their order. Comparisons are against the value current when the operation is processed. These operations require an existing, copy-constructible shared payload so event snapshots are independent of mutable live data. Reacquire payload pointers after a changed value is committed, because replacement can invalidate them.

`after_events(behavior)` schedules a zero-argument Behavior after queued events, state changes and their reactions have settled. When called outside event delivery it drains the queue immediately. It is useful when a multi-step operation needs its next Behavior to read the committed results of the previous step, as in Parlay's runner and the WorldClock's deadline processing.

Observers remain registered on their entity until removed with `unobserve` or the entity is destroyed. Changes to an observer list during local delivery affect subsequent events; the current list is snapshotted before invoking its behaviors.

If an edit throws, its replacement is discarded. If an observer throws, the replacement has already committed. Delivery stops, any queued operations are discarded, and the exception reaches the caller.

## Parent and children

Observe `Parent` on a child, `Children` on a multi-child parent, or `Child` on a wrapper. `set_parent`, `set_child`, and `clear_parent` update the links before emitting state events for the changed payloads. Reparenting also notifies the previous container. Destroying an entity notifies surviving relatives whose links changed. Repeating an unchanged operation emits no event.

Iroha provides built-in `ChildOf`, `ParentOf` and `WrapperOf` Component types. `ChildOf` requires the shared `Parent` Payload. `ParentOf` stores a sequence of children in `Children`, while `WrapperOf` stores a single nullable Entity in `Child`. An Entity can be a child and also a parent or wrapper. The hierarchy implementation lives in the `iroha:hierarchy` module partition, imported automatically by `import iroha;`.

```cpp
Entity parent = Entity::create();
Entity child = Entity::create();
child.add(Name{"child"});

child.set_parent(parent);
parent.observe<Name>([](const StateEvent<Name>& event) {
    // event.emitter is child; event.receiver is parent.
    std::cout << event.data->current->value << '\n';
});

child.emit_state(Name{"new name"});
```

`set_parent` creates any missing hierarchy Components and updates both sides of the relationship. `child.get<Parent>()->entity` is the optional parent identity. Use `parent.children()` or `children_of(parent)` to enumerate either kind of parent through a read-only span, valid until its hierarchy changes. Reparenting removes the previous link, and cyclic relationships are rejected. Use `child.clear_parent()` to detach an Entity.

```cpp
auto wrapper = Entity::create();
wrapper.add<WrapperOf>();
child.set_parent(wrapper);
auto other = Entity::create();
wrapper.set_child(other); // Detaches child and attaches other.
```

`set_parent` rejects attaching a second child to an occupied WrapperOf. `set_child(wrapper, child)` is the explicit replacement operation and creates a missing WrapperOf. Passing `Entity::None` detaches its current child. Detached children remain live.

Adding ParentOf to a WrapperOf converts its single child into the Children sequence and removes the old WrapperOf and Child Payload. Adding WrapperOf to a ParentOf converts an empty or single-child sequence and removes the old ParentOf and Children Payload. A sequence with more than one child rejects the conversion. Both conversions preserve existing ChildOf Components, Parent Payloads and propagation settings without emitting events.

On emission, the first receiver is the emitter itself. After all local observers run, Iroha follows its `Parent` link when `propagate` is true (the default). Each subsequent receiver handles the same event snapshots before propagation continues to its own parent. An observer may call `event.stop_propagation()` to stop that emission from reaching subsequent ancestors. Other observers on the current receiver still run. Use `child.set_parent(parent, false)` to disable propagation along that link.

Destroying an entity detaches it from its parent and its children, which remain live entities. Hierarchy links belong to their entities because their payloads are shared. Manage link changes through `child.set_parent()` and `child.clear_parent()` so both payloads remain consistent.

## Factories

A `Factory<Args...>` provides a construction Behavior with a target Entity followed by typed initializer arguments. Calling the Factory allocates an Entity and invokes that Behavior. For example:

```cpp
const Factory<std::string> named{
    .build = [](Entity self, std::string name) {
        self.add(Name{std::move(name)});
    }
};

Entity object = named("Iroha");
```

A Factory can also populate an existing live Entity via `named.apply(entity, "Iroha")`. That keeps its handle and leaves unrelated data alone; its construction Behavior determines how to configure or replace existing Payloads and Components. A Factory may create children and associate them using `set_parent`.

When construction of a new entity fails, its attached tree is destroyed. Application to an existing Entity leaves responsibility for its changes with the construction Behavior. Destroy an owned tree explicitly using `root.destroy_tree()`; ordinary `entity.destroy()` detaches its children.

## Worlds

`World` is a built-in Component marking an Entity as a world. It has no required Payloads. A World can participate in the same Parent/Children hierarchy as other entities, including as a child of another World.

Associate an Entity with a World using `set_world(entity, world)` or `entity.set_world(world)`, independently of its hierarchy.

```cpp
Entity world = World::create({.time_scale = 60.0});
Entity actor = Entity::create(world);
```

`Entity::create(world)` allocates a new Entity and establishes its World reference in one operation.

`Component::world()` resolves the associated World Entity. `entity.world()` and `get_world(entity)` perform the same lookup. For example, within a component Behavior:

```cpp
[](const Component& self) {
    timer(self.world(), std::chrono::minutes{10}, [] {
        // Runs ten world minutes later.
    });
}
```

The helpers manage the shared WorldRef Payload internally. Setting a World does not validate or take ownership of its target, and setting it to `Entity::None` clears the association. Looking up a missing, stale or non-World reference returns `Entity::None`. An operation such as `timer()` that requires a valid clock will reject that null Entity. Destroying a World does not destroy unrelated entities that refer to it.

`World::create()` uses the static `World::factory` to create an Entity that provides the `World`, `WorldClock`, and `EntityRegistry` Traits. The optional `WorldInit` argument accepts an epoch, a time scale (default 1), and pause status (default false). Applying `World::factory` to an existing Entity installs missing providers and configures its clock.

### World Traits

Declare a World Trait with `world trait Journal { … }` in Aleph or derive from `iroha::WorldTrait<Journal>` in C++. Install its Component on each World that provides it. Both `entity.trait<Journal>()` and `self.trait<Journal>()` look up the provider on the associated World and skip providers on ordinary Entities. When the receiver is a World, lookup stays on that World, including in a hierarchy of Worlds. A missing World or provider returns an empty optional.

`World` and `WorldClock` are World Traits. `entity.trait<World>()->entity()` gives the resolved World handle when lookup succeeds. Compare it to the original Entity to check whether that Entity is itself a World. A cached Trait remains bound to its original provider when the Entity changes Worlds. Look it up again to use the new World.

## Named entities

Use `world.trait<EntityRegistry>()` to look up or register names through the World's registry. `registry->insert(name, entity)` sets the mapping, and `registry->find(name)` returns `Entity::None` for missing or destroyed entries.

An EntityRegistry associates string names with Entity handles. Each world created by `World::create()` has its own registry, so different worlds can use the same names.

```cpp
auto world = World::create();
auto player = Entity::create_named(world, "player");

// From a Behavior belonging to any component linked to this world:
// auto player = self.world().trait<EntityRegistry>()->find("player");
```

`register_entity()` copies the name and associates it with a live Entity. Registering the same name again replaces the previous association. Names are case-sensitive. `find_entity()` returns `Entity::None` when the name is absent, its target has been destroyed, or the registry is unavailable.

`Entity::create_named(world, name)` creates an Entity linked to the supplied World and registers its name there. If registration fails, the newly created Entity is destroyed.

Registrations refer to entities without owning them or modifying their World associations. Use `EntityRegistry::attach(entity)` for a standalone registry. `EntityRegistry::detach(entity)` removes the built-in provider and discards its associations. Applying the World Factory again preserves existing entries.

## History

Use `History::attach(entity)` to install a History and obtain its Trait. Look up an existing History with `entity.trait<History>()`. Use `push`, `pop`, and `replace` for navigation. The read-only `current` and `state` Properties return snapshots. Observe the shared `HistoryState` Payload to react to committed changes. `History::detach(entity)` removes the built-in provider and preserves the shared state.

```cpp
auto history = History::attach(entity);
history.push({"inventory", player});
auto current = history.current.get();
```

## WorldClock

`WorldClock` tracks elapsed world time and schedules recurring and one-shot work. Look it up on a World or an Entity associated with that World. A new clock starts at zero with a time scale of 1. The application advances the clock by elapsed wall time on the thread that owns the world.

The `WorldClock` Trait exposes read-only `elapsed` and `timestamp` Properties, writable `time_scale`, `paused`, and `epoch` Properties, and scheduling Behaviors.

```cpp
auto clock = world.trait<WorldClock>().value();
clock.time_scale = 2.0;
clock.timer(std::chrono::minutes{10}, alarm_handler);
clock.advance(frame_elapsed);
auto time = clock.timestamp.get();
```

```cpp
#include <chrono>
using namespace std::chrono;

Entity world = World::create({
    .epoch = WorldTimestamp{sys_days{year{772} / March / 27} + hours{9}},
    .time_scale = 60.0
});
auto clock = world.trait<WorldClock>().value();
clock.advance(seconds{1});

// clock.elapsed.get() == minutes{1}
// clock.timestamp.get() == the fictional date at 09:01
```

`WorldTime` is a fractional-millisecond `std::chrono::duration`, so ordinary chrono durations work as arguments. `clock.elapsed` gives the duration since the clock started. `clock.timestamp` gives an optional `WorldTimestamp` equal to the configured epoch plus elapsed time. Assign `std::nullopt` to `clock.epoch` to remove the epoch.

The scale can be any finite nonnegative number. Zero scale freezes time, and `clock.paused = true` temporarily freezes it while retaining the configured scale. Changes to either setting emit a `TimeScaleChanged` event containing the previous and new scale and pause status. An identical setting produces no event.

```cpp
world.listen<TimeScaleChanged>([](const Event<TimeScaleChanged>& event) {
    double scale = event.data->paused ? 0.0 : event.data->scale;
    // Reflect the effective scale in a clock display.
});
```

### Tickers

A ticker has a positive resolution and a nonnegative offset from clock-zero. It ticks on that recurring schedule, starting at the first boundary strictly after the time at which it was registered.

```cpp
auto minute_id = clock.ticker(minutes{1}, [](const Event<Tick>& event) {
    // event.data->time is the elapsed world time at the minute boundary.
});

auto hourly_id = clock.ticker(hours{1}, [](const Event<Tick>& event) {
    // Runs on hour boundaries relative to the clock start.
});

auto half_past_id = clock.ticker(hours{1}, minutes{30}, [](const Event<Tick>& event) {
    // Runs on the corresponding half-hour boundaries.
});
```

`ticker()` creates or reuses the ticker identified by its resolution and offset, registers the supplied Behavior for its events, and returns its unique `TickerId`. Several Behaviors may subscribe to the same ticker without creating duplicate schedules. Use `create_ticker()` to establish a schedule without a handler and `listen<Tick>()` to observe its general events. Every tick carries its ID and exact elapsed deadline, and can propagate through the Entity hierarchy.

Each call to `create_ticker()` acquires the schedule. Pair it with `clock.release_ticker(id)` when its owner no longer needs the ticker. Shared schedules are removed only after their last acquisition is released. Convenience `ticker()` listeners retain their acquisition until the clock is destroyed.

### Alarms and timers

An alarm runs its Behavior once at an elapsed world deadline or at a world timestamp if an epoch has been configured. A timer is an alarm relative to the current elapsed time. Alarm Behaviors may accept the elapsed deadline or take no arguments.

```cpp
clock.alarm(hours{2}, [](WorldTime deadline) {
    // Runs at the two-hour mark since clock start.
});

clock.timer(minutes{10}, [] {
    // Runs ten world minutes after registration.
});
```

An advance processes every crossed deadline in chronological order, including missed ticker boundaries. Ties are delivered in schedule registration order. During each callback, `now()` reports that callback's deadline, and queued Iroha events and state changes are processed before the next deadline. Alarms are discarded before invoking their Behaviors, so a callback can safely schedule new work.

An alarm in the past is rejected. A deadline equal to now can run during the current advance or the next positive advance. A scale change during an advance applies to the next wall-time advance; pausing or setting the scale to zero stops the current advance at its last delivered time.

`WorldClock::detach(world)` removes the built-in clock, discards pending alarms and tickers, and unregisters their convenience listeners. `WorldClock::attach(world)` restores a missing clock on a World. Previously acquired Traits stay expired after reattachment.

## Constructing more complex payloads

When a factory already has values for a component's owned payloads, pass them to component creation:

```cpp
entity.add<Inventory>(owned(std::move(contents)), owned(Capacity{20}));
```

Declare both types in `Inventory`'s `.owned` requirements. Iroha matches arguments by type in any order and uses the declared constructors for omitted requirements. Supplying a duplicate type or a type outside `.owned` raises `std::invalid_argument`. Move-only values are supported. The initialize Behavior sees all payloads through `self.get<T>()`.

If initialize throws, Iroha removes the component and the payloads created for that attempt. Existing shared payloads survive. Values moved into `owned(...)` are consumed even if creation fails.

`require_payload<T>()` default-constructs `T` when a component requires a missing payload. For types needing specific constructor arguments, supply a factory that returns a `std::unique_ptr<T>`.

```cpp
#include <memory>

struct Settings {
    explicit Settings(int volume) : volume(volume) {}
    int volume;
};

auto settings = require_payload<Settings>([] {
    return std::make_unique<Settings>(80);
});
```

Use `settings` in either a component definition's `shared` or `owned` vector, depending on its intended lifetime. The factory allows Iroha to construct objects in their final storage, including types that cannot be copied or moved. If component creation fails, Iroha destroys the payloads created during that attempt and preserves previously existing shared payloads.

An initialize Behavior that throws also removes its component instance and newly constructed payloads. Side effects it performs on existing data or other entities remain the caller's responsibility.

## API reference

Entity methods are convenience APIs for the existing free functions, which remain available. The methods use the same storage, lifetime rules and dispatch system.

| Operation | Meaning |
|---|---|
| `Entity::create()` | Allocate a live entity handle |
| `Entity::create(world)` | Create an Entity linked to a World |
| `Entity::create_named(world, name)` | Create and register a named Entity linked to a World |
| `entity.is_alive()` | Check whether a handle identifies a live entity |
| `entity.destroy()` | Destroy an entity and its components and payloads |
| `register_payload<T>()` | Register a payload type explicitly |
| `is_payload_registered<T>()` | Check a type's registration |
| `entity.emplace<T>(args...)` | Create a standalone shared payload and return a reference |
| `entity.add(payload)` | Add a shared Payload value to an Entity |
| `entity.get<T>()` | Look up shared data, returning a pointer or `nullptr` |
| `get<T>(entity, id)` | Look up data by explicit component ID |
| `component.get<T>()` | Look up a payload owned by that component |
| `component.shared<T>()` | Look up a shared payload on the component's entity |
| `entity.world()`, `component.world()`, `get_world(entity)` | Resolve the associated World Entity or return `Entity::None` |
| `set_world(entity, world)`, `entity.set_world(world)`, `component.set_world(world)` | Set or clear an Entity's World association |
| `require_payload<T>(factory)` | Declare a payload requirement, with an optional construction factory |
| `define(definition)` | Register a component type and its required payload types |
| `find_component_definition<C>()` | Retrieve a registered definition, returning a pointer or `nullptr` |
| `component.call<&C::behavior>(args...)` | Invoke a registered behavior with the component as its first argument. A mismatched contract throws `std::invalid_argument`. |
| `component_behaviors<C>()` | Retrieve the behavior contract and implementations of type `C` |
| `entity.add<C>(owned(value), ...)` | Create a component, optionally supplying values for its owned requirements |
| `entity.component<C>()` | Look up an instance, returning a pointer or `nullptr` |
| `entity.remove<C>()` | Destroy the component and its owned payloads |
| `child.set_parent(parent, propagate)` | Set or change the parent relationship; propagation defaults to true |
| `child.clear_parent()` | Detach a child from its parent |
| `wrapper.set_child(child, propagate)` | Replace the single child of a wrapper or detach it with `Entity::None` |
| `parent.children()` / `children_of(parent)` | Enumerate either hierarchy representation through a read-only span |
| `root.destroy_tree()` | Destroy an entity and its descendant tree |
| `Factory<Args...>` | Construct an Entity; `apply(entity, args...)` populates an existing Entity |
| `World::create(init)` | Create a World with a WorldClock and EntityRegistry |
| `register_entity(world, name, entity)` | Register or replace a named Entity in the registry |
| `find_entity(world, name)` | Look up a live named Entity or return `Entity::None` |
| `entity.listen<T>(behavior)` | Listen for general typed events and return an observer ID |
| `entity.observe<T>(behavior)` | Listen for changes to a Payload of type `T` |
| `entity.unobserve(id)` | Remove a registered observer |
| `entity.emit(data)` | Deliver a general typed event |
| `after_events(behavior)` | Continue after queued events and their reactions settle |
| `entity.emit_state(payload)` | Replace a shared Payload unconditionally and deliver its state change event |
| `entity.set(payload)` | Replace a shared payload if changed and notify matching observers |
| `entity.update<T>(edit)` | Copy and edit the latest shared payload, then apply change-aware set semantics |
| `clock.advance(elapsed)` | Advance a WorldClock by elapsed wall time |
| `clock.elapsed`, `clock.timestamp` | Read elapsed world time or its optional epoch-based timestamp |
| `clock.time_scale`, `clock.paused` | Control how wall time advances world time |
| `clock.epoch` | Set or remove the WorldClock's reference timestamp |
| `clock.create_ticker(resolution, offset)` | Acquire a recurring ticker |
| `clock.release_ticker(id)` | Release a ticker acquisition |
| `clock.ticker(resolution, offset, behavior)` | Create or reuse a ticker and subscribe a Behavior, with the offset defaulting to zero |
| `clock.alarm(deadline, behavior)` | Schedule a one-shot Behavior |
| `clock.timer(delay, behavior)` | Schedule a one-shot Behavior relative to now |

Creation requires a live entity. Registering a component type twice, creating a second instance of the same component type on an entity, or creating duplicate shared data directly results in an exception. Destruction functions return whether the requested entity or component existed.

Iroha's CAT implementation uses in-memory tables. Entity handle and component ID allocation are thread-safe, while component and payload registration, access and destruction require serialized use. Persistence, reflection and additional behavior invocation mechanisms will build on the model in future milestones.
