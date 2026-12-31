# Aleph declarations

Aleph declares typed contracts. The current compiler accepts a module header followed by zero or more Trait declarations.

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

A trailing `!` declares a read-only Property. Other Properties have getters and setters. Method parameters have names and types, and a method without a return annotation returns `void`. Declarations accept whitespace, optional semicolons, and `//` or `/* … */` comments. A qualified declaration such as `trait notes::Entry` defines a Trait in the `notes` namespace within the module's namespace. Types can also use qualified names, including a leading `::`.

| Aleph | C++ |
| --- | --- |
| `Bool` | `bool` |
| `String` | `std::string` |
| `Int`, `Long` | `std::int32_t`, `std::int64_t` |
| `Float`, `Double` | `float`, `double` |
| `Text`, `Entity` | `iroha::Text`, `iroha::Entity` |

Other type names are emitted as written and resolved by the C++ compiler. The generated partition imports `iroha`. Aleph reports lexical, syntax, duplicate-name, and generated-name errors with the source file, line, and column.

## Implement a contract in C++

Re-export the generated `:types` partition from the handwritten primary module with `export import :types;`. Bind each generated Trait method to a Component Behavior. Generated accessors use `get_<property>` and, for writable Properties, `set_<property>`. The Behavior signature prepends `const iroha::Component&` to the Aleph parameters. Values are passed by value, and property setters return `void`.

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

See the [runnable smoke test](../aleph/tests/main.cpp) for complete bindings and [Xmake integration](TOOLCHAIN.md#aleph-module-partitions) for in-tree and SDK builds.
