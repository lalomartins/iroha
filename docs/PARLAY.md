# Parlay

Parlay is a C++23 library for authoring and executing game interactions, conversations and narrative sequences. It continues the approach of [Interaction Builder](https://github.com/lalomartins/interaction-builder), using a typed DSL in application code and implicit continuation through nested branches.

Parlay depends on Iroha and has no presentation dependencies. The same interaction can be presented in a console, a graphical dialogue interface, an in-world scene or a test.

## Run the examples

From the monorepo root:

```sh
xmake build parlay-demo
xmake run parlay-demo --example simple
xmake run parlay-demo --example readme
xmake run parlay-demo --example quartermaster
xmake test parlay-tests/default
```

`simple` adapts the original Kotlin tutorial, including nested choices, effects, dynamic text, state, conditional choices and a gold-check loop. `readme` adapts the short introductory example. `quartermaster` demonstrates the same techniques with persistent player data.

The source of all three examples and the command-line presentation is [parlay/demo/main.cpp](../parlay/demo/main.cpp). Enter acknowledges a line, a numbered selection chooses an available alternative, `r` refreshes a menu and `q` cancels the session.

## Start with a conversation

```cpp
#include <string>
import parlay;

using namespace parlay;

const auto greeting = interaction("greeting", {
    narration("someone-knocks-at-the", "Someone knocks at the door."),
    line("hello-there", "Hello there!"),
    node({
        reply("who-are-you", "Who are you?", {
            line("a-travelling-merchant", "A travelling merchant."),
            reply("what-are-you-selling", "What are you selling?", {line("maps-and-supplies", "Maps and supplies.")}),
            reply("never-mind", "Never mind."),
        }),
        choice("close-the-door", "Close the door", {end()}),
    }),
    line("safe-travels", "Safe travels."),
});
```

The first step is the entry point. Steps execute in their declared order. A contiguous sequence of sibling choices forms a single menu. After selecting a choice, its children execute, including any nested menus. At the end of that branch, execution continues after the entire menu. In this example, either nested alternative leads to the farewell. Closing the door explicitly ends the interaction.

Use `node({...})` to group steps or define distinct menus. A sibling list can have one contiguous group of alternatives, with ordinary steps before or after it. Additional menus can be grouped as separate nodes. Lines, narration and actions can also contain nested steps directly.

An ordinary line, narration, or action presents a message and awaits acknowledgment before entering its children. A choice is itself a selection boundary and its continuation begins on selection.

## Dialogue, narration and action

Give each text-bearing step a unique identifier within the interaction. Parlay derives its catalog key from `interactions.<name>` and that identifier. Set `InteractionOptions::localization_scope` to override the prefix. The fallback is optional, and `.bind(name, value)` can supply either a constant or a callable evaluated with the running context. See [Localization](LOCALIZATION.md) for catalog setup and presentation.

| Builder | Meaning |
|---|---|
| `line(id, [fallback,] children)` | Dialogue, attributed to `npc` by default |
| `narration(id, [fallback,] children)` | Narration, attributed to `narrator` by default |
| `action(id, [fallback,] children)` | A contextual action presented for acknowledgment, attributed to `player` |
| `choice(id, [fallback,] children)` | A selectable action, attributed to `player` |
| `reply(id, [fallback,] children)` | A selectable spoken line, attributed to `player` |

The fluent `.actor("guide")` modifier attributes a step to a named actor. `.category("trade")` attaches application metadata. A choice label is presented as an alternative, and selecting it executes its effects and children. Applications can use its semantic kind to decide whether to echo a selected line as dialogue.

## Context and payloads

Each running interaction is an Iroha Entity with its own participant bindings and execution state. Behaviors receive a `Context` with `session`, `world`, `player`, `npc`, and `actor(name)`.

```cpp
struct Inventory {
    int gold = 5;
    bool operator==(const Inventory&) const = default;
};

struct LocalState {
    std::string name;
};

const auto trading = interaction("trade", {
    narration("dynamic-1", [](const Context& ctx) {
        return "Welcome, " + ctx.session.get<LocalState>()->name;
    }),
    line("dynamic-2", [](const Context& ctx) {
        return "You have " + std::to_string(ctx.player.get<Inventory>()->gold) + " gold.";
    }),
    choice("buy-a-map", "Buy a map", {
        effect([](Context& ctx) {
            ctx.player.update<Inventory>([](Inventory& inventory) { inventory.gold -= 2; });
        }),
        line("here-s-your-map", "Here's your map.").actor("merchant"),
    }).needs("Two gold", [](const Context& ctx) {
        return ctx.player.get<Inventory>()->gold >= 2;
    }).category("trade"),
    choice("leave", "Leave"),
}, {
    .category = "market",
    .setup = [](Context& ctx) { ctx.session.add(LocalState{"Bob"}); },
});
```

The `setup` Behavior runs once per session, before its first step. Local state can be any ordinary Payload on `ctx.session`. The player's inventory is a Payload belonging to the player Entity and survives the interaction. Conditions and dynamic strings are evaluated using runtime data. The definition itself is reusable and does not store the evaluated text or the player's progress.

`effect(behavior)` performs work without presenting a message. `.on_enter(behavior)` attaches one or more effects to an individual node and runs them in declaration order, after its condition passes and before evaluating its text or entering its children. Parlay uses Iroha's after-emissions continuation to allow queued state changes and their reactions to settle between effects and later steps, including when a UI handler starts or advances an interaction.

## Conditions and jumps

`.needs(predicate)` conditionally enables a node or choice. `.needs("label", predicate)` or `.needs(predicate, "label")` adds an explanatory label. Disabled choices remain visible to the presentation, with their availability and optional condition label. A conditional ordinary step skips both its effects and its descendants when false.

```cpp
auto loop = interaction("check", {
    node("questions", {
        reply("ask-another-question", "Ask another question", {
            line("of-course", "Of course."),
            jump("questions"),
        }),
        choice("leave-2", "Leave", {end()}),
    }),
});
```

`node("questions", {...})` defines an anchor. Other non-choice steps can use `.anchor("name")`. `jump("name")` transfers execution to that step, using the continuation belonging to its destination. Missing or duplicate anchors are rejected at definition construction. `end()` ends the current session. Unconditional cycles without an external boundary fail after a bounded number of automatic instructions.

`yield_turn("guide")` presents a yielded turn to an external consumer and pauses until `advance()` is called. It carries the named actor binding, and leaves turn policy to the application.

## Run an interaction

```cpp
auto world = iroha::World::create();
auto player = Entity::create_named(world, "player");
player.add(Inventory{});
auto merchant = Entity::create(world);

auto authored = trading.trait<Interaction>().value();
auto session = authored.start({
    .player = player,
    .npc = merchant,
    .actors = {{"merchant", merchant}},
});
```

If omitted, the World is inferred from the player or NPC; `.world` can set it explicitly. Named actor bindings identify additional participants. The session is linked to that World independently of any hierarchy. Definitions and participants have independent lifetimes. Destroy the session when the application no longer needs it; ending or cancelling a session preserves its final observable state for consumers.

The shared `InteractionState` Payload is a presentation snapshot. Read it at any time, or observe it through Iroha:

```cpp
auto runner = session.trait<Session>().value();
auto current = runner.state.get();

auto observer = session.observe<InteractionState>([](const iroha::StateEvent<InteractionState>& event) {
    const auto& next = *event.data->current;
    // Present next.message, next.choices, next.turn_actor, or next.status.
});
```

The definition's `Interaction` Trait exposes read-only `name` and `category` Properties. The `Session` Trait exposes read-only `status`, `message`, and `choices` for individual reads. Use its `state` Property to read one complete snapshot, including the yielded actor, execution error, and revision. A message has a semantic kind, actor name and Entity, text, and optional category. Each choice has an opaque `ChoiceId`, its message, availability, and condition label.

| Operation | Meaning |
|---|---|
| `authored.start(participants)` | Create a session and begin execution |
| `runner.advance()` | Acknowledge the current message or yielded turn |
| `runner.choose(choice_id)` | Select an available choice from the current menu |
| `runner.refresh_choices()` | Reevaluate the menu against current game state |
| `runner.cancel()` | Cancel an unfinished session |

Each command returns whether it was accepted. From ordinary application code the runner reaches its next boundary before the call returns. From within Iroha event delivery it resumes after queued reactions settle. A command pending in that queue prevents overlapping commands. A selection's condition is checked again before its effects execute, and if its availability has changed the menu is refreshed. Each visit or refresh generates new choice IDs. Consequently an old selection or an ID belonging to another session can never select a different branch.

The statuses are `running`, `awaiting_advance`, `awaiting_choice`, `yielded`, `completed`, `cancelled`, and `failed`. A menu with every choice disabled remains open for refresh or cancellation. `ChoiceSelected` carries the selected choice's snapshot before its branch runs, allowing observers to display selected dialogue or respond to actions. `InteractionFinished` is emitted after a terminal state is committed. Exceptions in authored behaviors transition the session to `failed` with an error message. Game effects already executed are the application's responsibility.

## Integration and lifetime

The local SDK publishing script (`publish-local.ps1`) includes Parlay alongside Iroha and Clockwork. SDK consumers can add the `parlay` package and import the `parlay` module.

An interaction definition is an Entity with an immutable `InteractionDefinition` Payload. It stores the authored tree and a compiled continuation graph, both shared by running instances. `definition.get<InteractionDefinition>()->steps()` returns the const authored steps for tools that need to inspect or convert that structure. A session's `InteractionSession` Component manages its independent cursor and pending menu as owned runtime state. The session retains the immutable definition program even if the definition Entity is destroyed.

For simple games, use the runner and read its presentation state directly as the command-line example does. For other engines, inspect the authoring tree or subscribe to the session and adapt the messages and choices to the desired presentation. Individual scripted steps are compact immutable data within a definition. Entity identity is allocated for definitions, sessions and the game objects those interactions reference.
