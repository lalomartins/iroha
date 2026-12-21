#include <charconv>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

import parlay;

namespace {

using namespace parlay;

struct TutorialState {
    std::string name;
    int gold = 0;
};

struct FadeRequested { float duration; };

Entity readme_example() {
    return interaction("readme", {
        narration("Parlay lets you author branching game conversations with a C++ DSL."),
        node({
            choice("Wow, some options!", {narration("You got it, pal!")}),
            choice("Can options contain text?", {
                narration("Of course! Options can even contain more options."),
                choice("Like this!", {narration("Wow!")}),
                choice("Or this!", {narration("Incredible!")}),
            }),
        }),
        narration("Whichever branch you chose, execution continues here."),
        effect([](Context& ctx) { ctx.session.emit(FadeRequested{0.5f}); }),
    });
}

Entity simple_example() {
    return interaction("simple", {
        narration("This tutorial introduces branching dialogue, effects, dynamic text, conditions and jumps. "
                  "Try it while reading the example source."),
        node({
            choice("Wow, some options!", {narration("You got it, pal!")}),
            choice("Can I put text inside options?", {
                narration("Yes! You can have lines and even other options inside a choice."),
                choice("Like this!", {narration("Wow!")}),
                choice("Or this!", {narration("Incredible!")}),
            }),
        }),
        node({
            narration("Effects represent things that happen in the game, such as fading the screen or taking damage."),
            effect([](Context& ctx) { ctx.session.emit(FadeRequested{0.5f}); }),
            choice("Nice!", {narration("Thanks!")}),
            choice("But it didn't actually fade!", {
                narration("This command-line host just prints the fade request. A real game can handle the event."),
            }),
        }),
        node({
            narration("In Parlay, ordinary Iroha Payloads can store state between steps. Let's give this session a name."),
            effect([](Context& ctx) { ctx.session.get<TutorialState>()->name = "Bob"; }),
            narration([](const Context& ctx) {
                return "Dynamic text can read that data. My name is " + ctx.session.get<TutorialState>()->name;
            }),
            choice("What can I store?", {narration("Any supported C++ Payload type, including your own structures.")}),
            choice("Where do variables live?", {
                narration("Interaction-local data lives on the session. Persistent data belongs to the related game entities."),
            }),
        }),
        node({
            narration("Conditions can control whether a node runs or a choice is available. Start with five gold."),
            effect([](Context& ctx) { ctx.session.get<TutorialState>()->gold = 5; }),
        }),
        node("gold check", {
            narration("The following choices depend on how much gold you have."),
            reply([](const Context& ctx) { return "Wow, I have " + std::to_string(ctx.session.get<TutorialState>()->gold) + " gold!"; }, {
                line("You can buy an item!"),
                line("You can buy a weapon!"),
            }).needs("More than five gold", [](const Context& ctx) { return ctx.session.get<TutorialState>()->gold > 5; }),
            reply([](const Context& ctx) { return "I have only " + std::to_string(ctx.session.get<TutorialState>()->gold) + " gold!"; }, {
                line("You can't buy an item!"),
            }).needs("Five gold or less", [](const Context& ctx) { return ctx.session.get<TutorialState>()->gold <= 5; }),
        }),
        node({
            narration("Jumps return to a named anchor. Try changing your gold and visiting the check again."),
            reply("Please give me gold", {
                line("Sure!"),
                effect([](Context& ctx) { ++ctx.session.get<TutorialState>()->gold; }),
                jump("gold check"),
            }),
            reply("Here, have some gold", {
                line("Thanks!"),
                effect([](Context& ctx) { --ctx.session.get<TutorialState>()->gold; }),
                jump("gold check"),
            }),
            choice("I'm done", {narration("Thanks for playing!")}),
        }),
    }, {.category = "tutorial", .setup = [](Context& ctx) { ctx.session.add(TutorialState{}); }});
}

struct PlayerState { int bread = 0; bool hungry = true; };

Entity quartermaster_example() {
    return interaction("quartermaster.intro", {
        narration("The quartermaster looks up from his ledger."),
        line("Need something?"),
        node("questions", {
            reply("Where am I?", {
                line("An archaeological camp."),
                reply("What are you digging for?", {line("That's a question for the scholars.")}),
                reply("Never mind."),
            }),
            reply("Do you have anything to eat?", {
                line("I suppose we can spare something."),
                effect([](Context& ctx) {
                    ctx.player.update<PlayerState>([](PlayerState& state) {
                        ++state.bread;
                        state.hungry = false;
                    });
                }),
                narration([](const Context& ctx) {
                    return "You now have " + std::to_string(ctx.player.get<PlayerState>()->bread) + " bread.";
                }),
            }).needs("Hungry", [](const Context& ctx) { return ctx.player.get<PlayerState>()->hungry; }),
            choice("Leave", {line("Much appreciated."), end()}),
        }),
        line("Anything else?"),
        jump("questions"),
    }, {.category = "camp"});
}

void show_message(const Message& message) {
    if (message.kind == MessageKind::dialogue) std::cout << message.actor_name << ": ";
    if (message.kind == MessageKind::action) std::cout << "[" << message.actor_name << "] ";
    std::cout << message.text;
}

// This host reads the current snapshot and issues commands. The library has no
// dependency on this loop, and another presentation can attach to the session.
int run(Entity session) {
    session.listen<FadeRequested>([](const iroha::Event<FadeRequested>& event) {
        std::cout << "[fadeUp(" << event.data->duration << ")]\n";
    });
    for (;;) {
        const auto state = *session.get<InteractionState>();
        if (state.status == Status::completed) return 0;
        if (state.status == Status::cancelled) return 0;
        if (state.status == Status::failed) {
            std::cerr << state.error << '\n';
            return 1;
        }
        if (state.message) { show_message(*state.message); std::cout << "\n\n"; }
        if (state.status == Status::awaiting_choice) {
            for (std::size_t i = 0; i < state.choices.size(); ++i) {
                const auto& option = state.choices[i];
                if (option.available) std::cout << i + 1 << ") ";
                else std::cout << "-- ";
                show_message(option.message);
                if (!option.available && option.condition_label) std::cout << " (requires " << *option.condition_label << ')';
                std::cout << '\n';
            }
            std::cout << "Choose a number (r to refresh, q to quit): ";
        } else {
            if (state.status == Status::yielded) std::cout << "Turn yielded to " << state.turn_actor << '\n';
            std::cout << "Enter to continue, q to quit: ";
        }
        std::string input;
        if (!std::getline(std::cin, input) || input == "q") {
            (void)cancel(session);
            continue;
        }
        if (state.status != Status::awaiting_choice) {
            (void)advance(session);
        } else if (input == "r") {
            (void)refresh_choices(session);
        } else {
            std::size_t index = 0;
            const auto result = std::from_chars(input.data(), input.data() + input.size(), index);
            if (result.ec != std::errc{} || result.ptr != input.data() + input.size()
                || index == 0 || index > state.choices.size() || !choose(session, state.choices[index - 1].id)) {
                std::cout << "Invalid or unavailable choice.\n";
            }
        }
    }
}

}

int main(int argc, char** argv) {
    const std::string_view example = argc == 1 ? "simple" : argc == 3 && std::string_view{argv[1]} == "--example" ? argv[2] : "";
    if (example != "simple" && example != "readme" && example != "quartermaster") {
        std::cout << "Usage: parlay-demo [--example simple|readme|quartermaster]\n";
        return argc == 2 && std::string_view{argv[1]} == "--help" ? 0 : 1;
    }
    auto world = iroha::World::create();
    auto player = Entity::create_named(world, "player");
    player.add(PlayerState{});
    auto npc = Entity::create_named(world, "quartermaster");
    auto definition = example == "simple" ? simple_example() : example == "readme" ? readme_example() : quartermaster_example();
    auto session = start_interaction(definition, {.player = player, .npc = npc});
    const auto result = run(session);
    session.destroy();
    definition.destroy();
    player.destroy();
    npc.destroy();
    world.destroy();
    return result;
}
