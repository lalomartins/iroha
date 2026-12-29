# Localization

Use `iroha::Text` for content people read. A `Text` carries an identifier, typed arguments and an optional MessageFormat 2 fallback. It stays unresolved until presentation. Use `TextLiteral{value}` for verbatim user data or other deliberately unlocalized content.

```cpp
import iroha;
import clockwork.ui;

using namespace iroha;

auto title = "inventory.title"_t.fallback("Inventory");
auto notice = "inventory.received"_t(arg("item", item_name), arg("count", 3))
    .fallback("Received {$count :number} × {$item}.");
auto label = clockwork::ui::SimpleText{.text = title};
```

## Catalogs and locale

Catalogs are UTF-8 YAML documents with a BCP 47 locale. Under `messages`, nest mappings or write dotted keys to address the same identifiers. Nested keys are joined with dots. Each identifier can appear only once per file.

```yaml
locale: en
messages:
  inventory:
    title: Inventory
    received: 'Received {$count :number} × {$item}.'
  interactions.camp.discovery.ask: What did you find?
```

`Catalogs::add_catalog` accepts a `Catalog`, a character array or an unsigned byte array. Array inputs are length-delimited, so applications can use `#embed` with an unsigned byte array. `add_catalog_file(path)` reads a file relative to the current working directory. `add_catalog_directory(path)` loads `.yaml` files throughout the directory tree and reports individual file failures. Files for the same locale merge. If multiple files define the same identifier for that locale, the winning pattern is unspecified.

```cpp
auto catalogs = std::make_shared<Catalogs>();
catalogs->add_catalog_file("locales/en.yaml");
auto report = catalogs->add_catalog_directory("translations");
auto world = World::create();
world.add(LocaleConfig{.locales = {"fr-CA", "en-GB"}, .catalogs = catalogs});
```

Use `system_locales()` to initialize a context from the user's preferences. On both Unix and Windows, it reads `LC_ALL`, `LC_MESSAGES`, then `LANG`, with GNU `LANGUAGE` preferences prepended. An explicit `C` or `POSIX` locale yields an empty preference list. With no nonempty environment overrides, Windows reads the preferred UI language list and falls back to the user's locale. Results are ordered, deduplicated BCP 47 tags. The helper reads system settings without changing them.

For example, set `$env:LANG = 'ja_JP.UTF-8'` in PowerShell before launching the application. Higher-priority environment settings still apply.

Qt `Host` takes an optional `LocaleConfig` override. Otherwise it uses the World associated with its root entity when realizing the tree. Hosts can present the same entity using different configurations. For a custom presenter use `resolve_text(text, config)` and report the returned diagnostics. Lookup tries each preferred locale in order, from specific to general, such as `zh-Hant-TW`, `zh-Hant`, then `zh`. It then tries `fallback_locale` and the inline pattern. Unresolved text displays a marked placeholder and produces a diagnostic.

Clockwork takes `Text` for `SimpleText`, button and radio text, table headers, tab names, icon labels, console prompts and output, and `RichTextContent`. Raw user input, URLs, node IDs, and navigation paths stay strings. Bind editable Markdown as `TextLiteral{source}` when it should be displayed verbatim as Markdown source.

## Parlay

Text-bearing steps take unique IDs within their interaction. `InteractionOptions::localization_scope` overrides the default `interactions.<name>` prefix. Use `.fallback(pattern)` for inline copy and `.bind(name, value)` for a constant or context-dependent argument. The presentation snapshot carries unresolved `Text`.

```cpp
auto discovery = parlay::interaction("camp.discovery", {
    parlay::say("intro", "archaeologist")
        .fallback("Hello, {$name}!")
        .bind("name", player_name),
    parlay::choice("ask"),
});
```

The choice uses `interactions.camp.discovery.ask`. It can be supplied entirely by a catalog.
