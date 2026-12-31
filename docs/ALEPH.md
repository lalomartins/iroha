# Aleph declarations

Aleph declares typed contracts. A source file starts with a module header, followed by optional imports and Trait declarations.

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

## Imports and type names

`import clockwork` makes `clockwork` a top-level name and emits `import clockwork;` in the C++ partition. The C++ build resolves the imported module. Aleph implicitly imports `iroha` and the current module's top-level module, deduplicates explicit imports, and skips a C++ import of the partition's own primary module.

The table shows how names resolve in `isekai::journal` with `import clockwork`.

| Aleph type reference | Resolved name |
| --- | --- |
| `clockwork::ui::Button` | `::clockwork::ui::Button` in the imported module |
| `objects::Name` | `::isekai::objects::Name` when `objects` is unimported |
| `::objects::Name` | `::isekai::objects::Name` even when `objects` is imported |
| `isekai::objects::Name` | `::isekai::objects::Name` via the implicit top-level import |
| `iroha::Children` | `::iroha::Children` via the implicit Iroha import |

An imported top-level name takes precedence over a sibling of the same name. In Aleph, a leading `::` starts at the current module's top level. The same resolution rules apply inside type arguments, so `Pair<objects::Name, clockwork::ui::Button>` can contain both sibling and imported types. The imported C++ modules must make the referenced types visible.

| Aleph | C++ |
| --- | --- |
| `Bool` | `bool` |
| `String` | `std::string` |
| `Int`, `Long` | `std::int32_t`, `std::int64_t` |
| `Float`, `Double` | `float`, `double` |
| `Text`, `Entity` | `iroha::Text`, `iroha::Entity` |
| `Pair<A, B>` | `std::pair<A, B>` |

Unqualified types outside this table use ordinary C++ name lookup in the current namespace. Aleph reports lexical, syntax, duplicate-name, and generated-name errors with the source file, line, and column.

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

See the [runnable smoke test](../aleph/tests/main.cpp) for complete bindings and [Xmake integration](TOOLCHAIN.md#aleph-module-partitions) for in-tree and SDK builds. Run the name resolution and diagnostic tests with `xmake lua aleph/tests/names.lua`.
