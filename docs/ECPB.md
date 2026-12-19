# ECPB — entities, components, payloads and behaviors

ECPB is Iroha's core object model. It lets you give an entity an identity, compose it from components, and associate data and executable behavior with those components.

This tutorial uses the runnable [Hello World demo](../iroha/demo/helloworld.cpp). Build and run it from the repository root with Xmake.

```sh
xmake build iroha-helloworld
xmake run iroha-helloworld
```

The demo creates an entity that can greet someone and change their name. Two components share the name, while the greeting component maintains its own count.

## The four concepts

| Concept | In Iroha | In the demo |
|---|---|---|
| Entity | An identity represented by a 32-bit generational handle | The object that greets |
| Component | A collection of behaviors and required payloads | `Greeter`, `Renamer` |
| Payload | A C++ data type stored in a global per-type table | `Name`, `GreetingCount` |
| Behavior | A callable with a C++ function signature | `greet`, `rename` |

An entity can exist on its own, and each entity can have at most one instance of a given component type.

## 1. Declare the payloads and component contracts

```cpp
#include <iostream>
#include <string>

import iroha;

using namespace iroha;

struct Name {
    std::string value = "world";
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

Here we explicitly pass a `const Component&` to each behavior so that it can identify the entity and access its payloads. Behaviors can use other signatures as needed.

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
    .owned = {require_payload<GreetingCount>()}
});
```

A `Greeter` needs two payloads. `Name` is shared, so other components of the same entity can access it. `GreetingCount` is owned by this particular `Greeter` instance. The definition groups these requirements in its `shared` and `owned` vectors.

The distinction determines the storage key used in each payload's table.

| Payload ownership | Storage key | Lifetime |
|---|---|---|
| Shared | Entity, empty component ID | Entity |
| Owned | Entity, component ID | Component instance |

Components requiring owned payloads receive unique 64-bit component IDs when instantiated. The `Component::id()` accessor returns an optional ID, which is empty for components with only shared payloads or no payloads.

The second component can mutate the same `Name` payload.

```cpp
define(ComponentDefinition<Renamer>{
    .behaviors = {
        .rename = [](const Component& self, const std::string& name) {
            self.shared<Name>()->value = name;
        }
    },
    .shared = {require_payload<Name>()}
});
```

## 3. Create an entity and its components

```cpp
Entity entity = create_entity();
create_payload<Name>(entity, "world");

const auto& greeter = create_component<Greeter>(entity);
const auto& renamer = create_component<Renamer>(entity);
```

`create_entity()` allocates an identity. `create_payload<Name>()` creates shared data directly on that entity, forwarding any additional arguments to its constructor.

When Iroha creates the `Greeter`, it reuses the existing `Name` and creates its owned `GreetingCount`. When it creates the `Renamer`, it reuses the same `Name`. If we omitted the explicit `create_payload<Name>()` call, the first component requiring it would create the shared payload automatically.

The returned `Component` references represent live instances. Each provides its entity, type (`type()`) and optional instance ID (`id()`). The behaviors and payload requirements are held in the registered type definition. All instances of a component type use the same definition.

Given an entity handle, you can retrieve one of its existing components with `find_component<Greeter>(entity)`. This returns a pointer to the instance, or `nullptr` if it is absent.

## 4. Invoke a behavior

```cpp
const auto& greetings = component_behaviors<Greeter>();
greetings.greet(greeter);

component_behaviors<Renamer>().rename(renamer, "Iroha");
greetings.greet(greeter);
```

`component_behaviors<Greeter>()` retrieves the registered `Greeter` contract containing its callable implementations. We invoke the `greet` behavior with the instance as an argument.

Inside the behavior, `self.shared<Name>()` looks up the entity's shared name, and `self.get<GreetingCount>()` selects the payload owned by the greeting component. Both methods return pointers that can be dereferenced when the required payloads exist, or `nullptr` when absent. A component without an ID has no owned payloads, so its `get<T>()` always returns `nullptr`.

Outside a behavior, use the free function `get<T>(entity)` to look up shared payloads or pass a component ID as the second argument to look up owned payloads.

The first two lines of output are

```text
Hello, world! (greeting 1)
Hello, Iroha! (greeting 2)
```

The change made by the renamer is visible to the greeter because they access the same shared payload.

## 5. Destroy and recreate components

```cpp
destroy_component<Greeter>(entity);
create_component<Greeter>(entity);

if (const auto* recreated = find_component<Greeter>(entity)) {
    greetings.greet(*recreated);
}
```

Destroying the `Greeter` removes its owned `GreetingCount`. The shared `Name` remains on the entity even when no component requires it. The new `Greeter` receives a new component ID and a fresh count, and it reuses the existing name.

The final greeting is

```text
Hello, Iroha! (greeting 1)
```

Pointers and references to a destroyed component or payload become invalid, so retrieve the new instance after recreation.

Finally, destroy the entity.

```cpp
destroy_entity(entity);
```

This destroys all of its remaining components and payloads and releases the entity handle. The old handle becomes invalid. A subsequent entity allocation may reuse the handle's slot with a new generation, protecting lookups from stale handles.

## Constructing more complex payloads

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

## API reference

| Operation | Meaning |
|---|---|
| `create_entity()` | Allocate a live entity handle |
| `is_alive(entity)` | Check whether a handle identifies a live entity |
| `destroy_entity(entity)` | Destroy an entity and its components and payloads |
| `register_payload<T>()` | Register a payload type explicitly |
| `is_payload_registered<T>()` | Check a type's registration |
| `create_payload<T>(entity, args...)` | Create a standalone shared payload and return a reference |
| `get<T>(entity, id)` | Look up a payload, returning a pointer or `nullptr`; omit the ID for shared data |
| `component.get<T>()` | Look up a payload owned by that component |
| `component.shared<T>()` | Look up a shared payload on the component's entity |
| `require_payload<T>(factory)` | Declare a payload requirement, with an optional construction factory |
| `define(definition)` | Register a component type and its required payload types |
| `find_component_definition<C>()` | Retrieve a registered definition, returning a pointer or `nullptr` |
| `component_behaviors<C>()` | Retrieve the behavior contract and implementations of type `C` |
| `create_component<C>(entity)` | Create the component and its required payloads |
| `find_component<C>(entity)` | Look up an instance, returning a pointer or `nullptr` |
| `destroy_component<C>(entity)` | Destroy the component and its owned payloads |

Creation requires a live entity. Registering a component type twice, creating a second instance of the same component type on an entity, or creating duplicate shared data directly results in an exception. Destruction functions return whether the requested entity or component existed.

The current ECPB library uses in-memory tables. Entity handle and component ID allocation are thread-safe, while component and payload registration, access and destruction require serialized use. Persistence, reflection and additional behavior invocation mechanisms will build on the model in future milestones.
