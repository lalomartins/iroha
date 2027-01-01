# Aleph declarations

Aleph declares Traits, Payloads, and Components. A source file starts with a module header, followed by optional imports and declarations.

```text
module isekai::journal

trait Entry {
    name: Text!
    content: Text!
    unlocked: Bool
    some_method(foo: Text): Bool
    other_method()
}
```

A trailing `!` declares a read-only Property. Other Properties have getters and setters. Method parameters have names and types, and a method without a return annotation returns `void`. Declarations accept whitespace, optional semicolons, and `//` or `/* … */` comments. A Trait definition uses an unqualified name and belongs to the current module's namespace.

Use `world trait Journal { … }` for a World-scoped contract. The generated C++ type derives from `iroha::WorldTrait<Journal>`. Install its provider on the World. `entity.trait<Journal>()` and `self.trait<Journal>()` resolve that provider from a member Entity or directly from the World itself. See [World Traits](CAT.md#world-traits) for lookup and lifetime rules.

## Imports and type names

`import clockwork` makes `clockwork` a top-level name and emits `import clockwork;` in the C++ partition. Use explicit imports for other top-level modules. Aleph imports `iroha` implicitly and imports the current root interface when present. It skips imports of the partition's own primary module.

**Sibling modules are available by default.** Reference a sibling's exported type by its qualified name in an Aleph declaration. The transformer emits the sibling's C++ import when the type is used, so the root module doesn't have to re-export its siblings. This applies to Payload requirements, Trait implementations, and types in fields and signatures.

For example, in `module isekai::combat` these references all resolve to `::isekai::encounters::MObDefeatReport` and generate one `import isekai.encounters;`.

| Aleph type reference | Lookup |
| --- | --- |
| `encounters::MObDefeatReport` | Under the current root unless `import encounters` makes `encounters` a top-level name |
| `::encounters::MObDefeatReport` | Under the current root, even when a top-level `encounters` is imported |
| `isekai::encounters::MObDefeatReport` | Under the explicitly named root |

The same rules apply inside type arguments. A qualified name can also name a namespace within an interface, such as `clockwork::ui::Button` exported by the imported `clockwork` module. For types under the current root, Aleph uses the longest matching module name from the target's Aleph sources and C++ interfaces, including Xmake dependencies. If no sibling matches, the type can still be exported by the root interface. The generated imports are ordinary C++ module dependencies and must remain acyclic.

| Aleph | C++ |
| --- | --- |
| `Bool` | `bool` |
| `String` | `std::string` |
| `Int`, `Long` | `std::int32_t`, `std::int64_t` |
| `Float`, `Double` | `float`, `double` |
| `Text`, `Entity` | `iroha::Text`, `iroha::Entity` |
| `WorldTime`, `WorldTimestamp` | `iroha::WorldTime`, `iroha::WorldTimestamp` |
| `TickerId`, `ObserverId` | `iroha::TickerId`, `iroha::ObserverId` |
| `Duration` | `std::chrono::duration<double, std::milli>` |
| `Timestamp` | `std::chrono::sys_time<Duration>` |
| `Index` | `std::size_t` |
| `Pair<A, B>` | `std::pair<A, B>` |
| `Map<K, V>` | `std::map<K, V>` |
| `MultiMap<K, V>` | `std::multimap<K, V>` |
| `T[]` | `std::vector<T>` in Payloads, `std::span<const T>` in Behavior signatures and Trait Properties |
| `T?` | `std::optional<T>` |
| `&P` | `P` by value in Behavior arguments |

Optional and array suffixes apply after the type they follow and can be combined: `Text[]?` is an optional array, while `Text?[]` is an array of optional elements. The array context still determines whether the array maps to a vector or span. A leading `&` is allowed only on Payloads in Behavior arguments and represents an unattached Payload passed by value. The behavior either lets it be destroyed or takes ownership with `std::move`, for example by passing it with `iroha::owned(...)` to `entity.add<...>()`. Factories accept and behave like ordinary constructors: `Entry::create(parent, "Created", EntryContent{.unlocked = true})`.

Unqualified types outside this table use ordinary C++ name lookup in the current namespace. Aleph reports lexical, syntax, duplicate-name, and generated-name errors with the source file, line, and column.

## Payloads and Components

```text
payload EntryContent {
    content: Text
    unlocked = false
    tree_path: String[]
    counts: Map<String, Int>
}

payload Cache {
    valid = false
}

component Entry {
    implement Entry
    require objects::Name
    require transient Cache
    own EntryContent
    additional_method(): Float
    factory create(parent: Entity, name: String, content: &EntryContent)
}
```

Payload fields accept string, Bool, integer, and real defaults. A field with a type and no literal default is value-initialized. A literal without a type annotation infers `String`, `Bool`, `Int`, or `Double`. A string default on an explicitly typed `Text` field becomes literal text. `Duration` and `WorldTime` fields accept numeric defaults; `Index`, `TickerId`, and `ObserverId` accept non-negative integer defaults. `Timestamp` and `WorldTimestamp` fields are value-initialized.

Aleph generates field-by-field `operator==` for Payloads whose fields can all be compared for equality as const values. This includes nested Payloads, arrays, optionals, pairs, maps, and multimaps when their contents are comparable. A native C++ field without a usable equality operator disables the generated comparison, even when it appears inside one of those containers. The Payload remains usable, and Iroha's `set()` and `update()` can suppress equal-value notifications when equality is available.

Use `require` for shared Payloads and `own` for Component-owned Payloads. Requirements are persistent by default, and `persistent` spells out that default. `transient` is recorded in the compiler's semantic model. All three forms use ordinary CAT Payload storage today.

An Aleph Trait and Component in the same module can share a name. `Entry` denotes the Trait in `implement Entry` and in type signatures. In C++, the same-name Component is `Entry::Component`. Use `entity.trait<Entry>()` for the public contract and `entity.add<Entry::Component>()` when constructing the entity. Components with distinct names still generate top-level C++ types. Component types cannot appear in Aleph Properties or Behavior parameters and returns, including inside arrays or type arguments.

A Component can implement multiple Traits, including generated Traits from imported modules. Call `iroha::implement<ComponentType>({...})` in the primary module's `implement_module()` hook. Each Trait has a group named after its unqualified name, with `behaviors`, `get`, and `set` groups where applicable. If a group name is already used, the generator appends `_2`, `_3`, and so on. The Component's own Behaviors go in the top-level `behaviors` group, alongside `factories` and the `on` lifetime group. `Implementation::on` is an `iroha::Component::Lifecycle` with `initialize`, `destroy`, `load`, and `unload` Behaviors taking `const iroha::Component&`. Iroha runs `initialize` after the required Payloads are created and the instance is registered, and runs `destroy` before removing the component or destroying its Entity while its Payloads are still available. `load` and `unload` are lifecycle hooks for persistence integration.

A Component can declare multiple factories, each with a unique name. A factory exposes an `iroha::Factory` whose parameters are the declared Aleph parameters. For a standalone Component it is a static member of the Component type; for paired declarations it is a static member of the Trait, so `Entry::create` is a static `iroha::Factory<...>` rather than a function. Calling it directly omits the target `Entity` and creates one; calling `Entry::create.apply(entity, ...)` populates an existing live Entity instead:

```cpp
const auto start_here = Entry::create(
    parent, "Start Here", EntryContent{.unlocked = true});
Entry::create.apply(existing, parent, "Start Here", EntryContent{.unlocked = true});
```

Supply each backing lambda in the Implementation's `factories` group. Like `Factory::build`, the lambda receives the target `Entity` before the declared parameters. A `&Payload` factory parameter is an unattached Payload passed by value, so callers construct it directly alongside the other constructor arguments.

```cpp
void implement_module() {
    iroha::implement<Entry::Component>({
        .Entry = {
            .behaviors = {
                .some_method = [](const iroha::Component&, const iroha::Text& foo) {
                    return !foo.source().empty();
                },
                .other_method = [](const iroha::Component&) {},
            },
            .get = {
                .name = [](const iroha::Component& self) {
                    return iroha::Text{iroha::TextLiteral{self.shared<objects::Name>()->value}};
                },
                .content = [](const iroha::Component& self) { return self.get<EntryContent>()->content; },
                .unlocked = [](const iroha::Component& self) { return self.get<EntryContent>()->unlocked; },
            },
            .set = {
                .unlocked = [](const iroha::Component& self, bool value) {
                    self.update<EntryContent>([value](EntryContent& content) { content.unlocked = value; });
                },
            },
        },
        .behaviors = {
            .additional_method = [](const iroha::Component&) { return 1.0f; },
        },
        .factories = {
            .create = [](iroha::Entity self, iroha::Entity parent, std::string name,
                         EntryContent content) {
                self.add<objects::Name>(objects::Name{std::move(name)});
                self.set_parent(parent);
                self.add<Entry::Component>(iroha::owned(std::move(content)));
            },
        },
        .on = {
            .initialize = [](const iroha::Component& self) {
                self.get<EntryContent>()->counts.emplace("initial", 1);
            },
            .destroy = [](const iroha::Component&) {},
        },
    });
}
```

Behavior array parameters and results borrow contiguous storage. A getter can return a span or a reference to a vector stored in a Payload. Keep that storage alive and stable while callers use the view. Copy a span's elements before keeping them beyond a call or using them in queued work.

## Implement a contract in C++

Re-export the generated `:types` partition from the handwritten primary module with `export import :types;`. Generated accessors use `get_<property>` and, for writable Properties, `set_<property>`. The Behavior signature prepends `const iroha::Component&` to the Aleph parameters. Values are passed by value; a leading `&` marks an unattached Payload argument that the behavior destroys or takes ownership of with `std::move`. Property setters return `void`. When a Component is declared in C++, bind the generated Trait methods using ordinary CAT registration.

```cpp
// In ComponentDefinition<EntryComp>:
.implements = {iroha::implement<Entry>()
    .bind<&Entry::get_name, &EntryComp::name>()
    .bind<&Entry::get_content, &EntryComp::content>()
    .bind<&Entry::get_unlocked, &EntryComp::unlocked>()
    .bind<&Entry::set_unlocked, &EntryComp::set_unlocked>()
    .bind<&Entry::some_method, &EntryComp::some_method>()
    .bind<&Entry::other_method, &EntryComp::other_method>()},
```

Use the generated contract as an ordinary CAT Trait.

```cpp
if (auto entry = entity.trait<Entry>()) {
    entry->unlocked = true;
    auto name = entry->name.get();
    entry->some_method(name);
}
```

## Application initialization

Add `add_rules("aleph.app", {namespace = "isekai"})` to the application target. The generated `app.generated` module exports both `init_iroha()` and `isekai::init_iroha()`.

```cpp
import app.generated;

int main() {
    init_iroha();
    // Application code.
}
```

Initialization starts with Iroha and follows the top-level imports in the Aleph sources. Each generated top-level `init_module()` registers that group's Aleph Payload types and then calls the group's handwritten `implement_module()` hooks to install its Component definitions. Put each hook in the same namespace as its generated declaration. A native imported library exports `init_module()` in its top-level namespace and can use `iroha::initialize_module<&child::init_module>()` to initialize its own child modules. The application handles dependencies between top-level modules. It runs successful initialization once and rethrows an initialization failure on later calls.

Native Components continue to use `iroha::define(iroha::ComponentDefinition<C>{...})`. The smoke app exercises local Aleph and native SDK dependencies. [Journal declarations](../aleph/tests/smoke.aleph), [imported declarations](../aleph/tests/objects.aleph), [Behavior implementations](../aleph/tests/smoke.cppm), [application entry point](../aleph/tests/main.cpp).

See [Xmake integration](TOOLCHAIN.md#aleph-module-partitions) for in-tree and SDK builds. Use `xmake lua aleph/tests/names.lua` and `xmake lua aleph/tests/payloads.lua` for resolver, semantic model, and diagnostic tests.
