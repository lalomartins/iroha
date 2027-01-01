# Aleph in C++ applications

Keep app contracts in `.aleph` and executable code in the matching C++ primary module. A typical journal module looks like this.

```text
module game::journal

trait Entry {
    content: Text!
    unlocked: Bool
}

payload EntryContent {
    content: Text
    unlocked = false
}

component Entry {
    implement Entry
    own EntryContent
    reveal()
}
```

Methods take named parameters (`find(name: String): Entity`). Omit the return type for void. Payload fields can specify a type, infer it from a literal default, or specify both. `T[]` maps to `std::vector<T>` in Payloads and `std::span<const T>` in Behavior signatures and Properties. Copy a span's elements if they must outlive the call or backing storage. `T?` maps to `std::optional<T>`; combine suffixes after their type, so `T[]?` is an optional array and `T?[]` is an array of optional elements. `Map<K, V>` maps to `std::map<K, V>`, and `MultiMap<K, V>` maps to `std::multimap<K, V>`. `WorldTime`, `WorldTimestamp`, `TickerId`, and `ObserverId` map to their `iroha::` types. `Duration` maps to `std::chrono::duration<double, std::milli>`, `Timestamp` to `std::chrono::sys_time<Duration>`, and `Index` to `std::size_t`. `&P` is allowed only on a Payload in a Behavior argument and marks an unattached Payload passed by value (`P`), which the behavior either destroys or takes ownership of with `std::move`. Factories therefore accept Payload initializer arguments directly, like ordinary constructors. Use `require` for shared Payloads and `own` for Component-owned Payloads. `transient` and `persistent` describe future persistence semantics.

Definitions use unqualified names in the current namespace. Sibling modules are available by default. In `game::journal`, write `objects::Name`, `::objects::Name`, or `game::objects::Name` to use a type from a sibling. Aleph finds the sibling among the target's module sources and Xmake dependencies and generates `import game.objects;`. Use explicit imports such as `import parlay` for external top-level modules and their application initialization hooks. An explicitly imported top-level `objects` takes precedence over an unprefixed `objects::Name`; the other two spellings still select the sibling. Generated C++ module dependencies must be acyclic.

Aleph Payloads get field-by-field equality when every field supports it. Non-comparable fields disable generated equality even inside arrays, optionals, pairs, maps, or multimaps. Iroha uses this equality to suppress redundant state notifications from `set()` and `update()`.

Use `world trait Journal { … }` for a contract provided by a World. The generated type derives from `iroha::WorldTrait<Journal>`. Implement and bind it like any other Trait. Install its provider on the World so callers can use `entity.trait<Journal>()` or `self.trait<Journal>()` from World members.

```cpp
export module game.journal;
export import :types;
import iroha;

namespace game::journal {
void implement_module() {
    iroha::implement<Entry::Component>({
        .Entry = {
            .get = {
                .content = [](const iroha::Component& self) {
                    return self.get<EntryContent>()->content;
                },
                .unlocked = [](const iroha::Component& self) {
                    return self.get<EntryContent>()->unlocked;
                },
            },
            .set = {
                .unlocked = [](const iroha::Component& self, bool value) {
                    self.update<EntryContent>([value](EntryContent& next) { next.unlocked = value; });
                },
            },
        },
        .behaviors = {
            .reveal = [](const iroha::Component& self) {
                self.update<EntryContent>([](EntryContent& next) { next.unlocked = true; });
            },
        },
    });
}
}
```

Declare Component factories with `factory name(params...)`. Each factory name must be unique and maps to an `iroha::Factory` static member on the Component (standalone) or paired Trait. Calling the static Factory creates an Entity; use `.apply(entity, ...)` to populate an existing Entity. Supply backing lambdas in the Implementation's `.factories` group; each lambda takes the target `Entity` followed by the declared parameters, like `iroha::Factory::build`.

Within a Trait group, put method bodies in `.behaviors`, getters in `.get`, and setters in `.set`. Use declaration order for C++ designated initializers within each group. Trait group names use the final segment of the Trait name, with numeric suffixes such as `_2` for collisions. Use the top-level `.on` lifetime group for `initialize` (after Payload construction), `destroy` (before removal and payload teardown), and the persistence hooks `load` and `unload`.

A same-name pair is optional. In this example, use `entity.trait<Entry>()` for the Trait and `entity.add<Entry::Component>()` for the Component. A differently named Component such as `EntryComp` generates a top-level C++ type. Aleph Properties and Behavior signatures can refer to Traits. Component types are reserved for implementation and construction.

## Xmake and startup

- An SDK consumer includes `path.join(sdk, "sdk-packages.lua")` and `path.join(sdk, "aleph")`. Targets that own Aleph files use `add_rules("aleph")` and list those files in `add_files(...)` alongside their handwritten modules.
- On the executable target, add `add_rules("aleph.app", {namespace = "game"})`. It discovers Aleph files in the executable and its Xmake dependencies. Both the `:types` partitions and `app.generated` are generated before module scanning in the build directory.
- In `main`, `import app.generated;` and call `init_iroha();` before using registered types. Generated startup initializes Iroha, follows the Aleph imports for top-level dependency order, and calls the local groups. A group registers its declared Payloads before executing its `implement_module()` hooks. Imported native libraries expose a top-level `init_module()` hook. Clockwork and Parlay already provide theirs. Generated startup guards calls centrally.

## Native C++ Components

Handwritten contracts still use `iroha::define(iroha::ComponentDefinition<C>{...})`. Specify `.behaviors`, `.shared`, `.owned`, `.on`, and `.implements` as needed. A native Trait derives from `iroha::Trait<T>`. Forward methods with `call<&T::method>(...)` and bind them with `iroha::implement<T>().bind<&T::method, &C::behavior>()` in `.implements`. Declare `iroha::Property<Value, &T::get_value>{*this}` for read-only Properties and add a setter as the third template argument for writable ones. A native requirement can use `require_payload<T>(factory)` with a factory returning `std::unique_ptr<T>`.

For working module and SDK examples, see [the source index](source-index.md).
