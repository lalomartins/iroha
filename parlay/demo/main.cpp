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

struct TutorialProgress : iroha::Trait<TutorialProgress> {
    int read_gold() const { return call<&TutorialProgress::read_gold>(); }
    void write_gold(int value) const { call<&TutorialProgress::write_gold>(value); }
    iroha::Property<int, &TutorialProgress::read_gold, &TutorialProgress::write_gold> gold{*this};
};

struct TutorialProgressComponent {
    iroha::Behavior<int(const iroha::Component&)> read_gold;
    iroha::Behavior<void(const iroha::Component&, int)> write_gold;
};

void setup_tutorial(Context& ctx) {
    if (!iroha::find_component_definition<TutorialProgressComponent>()) {
        iroha::define(iroha::ComponentDefinition<TutorialProgressComponent>{
            .behaviors = {
                .read_gold = [](const iroha::Component& self) { return self.shared<TutorialState>()->gold; },
                .write_gold = [](const iroha::Component& self, int value) { self.shared<TutorialState>()->gold = value; },
            },
            .shared = {iroha::require_payload<TutorialState>()},
            .implements = {iroha::implement<TutorialProgress>()
                .bind<&TutorialProgress::read_gold, &TutorialProgressComponent::read_gold>()
                .bind<&TutorialProgress::write_gold, &TutorialProgressComponent::write_gold>()},
        });
    }
    ctx.session.add<TutorialProgressComponent>();
}

struct FadeRequested { float duration; };

Entity readme_example() {
    return interaction("readme", {
        narration("parlay-lets-you-author-branching", "Parlay lets you author branching game conversations with a C++ DSL."),
        node({
            choice("wow-some-options", "Wow, some options!", {narration("you-got-it-pal", "You got it, pal!")}),
            choice("can-options-contain-text", "Can options contain text?", {
                narration("of-course-options-can-even", "Of course! Options can even contain more options."),
                choice("like-this", "Like this!", {narration("wow", "Wow!")}),
                choice("or-this", "Or this!", {narration("incredible", "Incredible!")}),
            }),
        }),
        narration("whichever-branch-you-chose-execution", "Whichever branch you chose, execution continues here."),
        effect([](Context& ctx) { ctx.session.emit(FadeRequested{0.5f}); }),
    });
}

Entity simple_example() {
    const auto gold = [](const Context& ctx) { return ctx.session.trait<TutorialProgress>()->gold.get(); };
    return interaction("simple", {
        narration("this-tutorial-introduces-branching-dialogue", "This tutorial introduces branching dialogue, effects, dynamic text, conditions and jumps. "
                  "Try it while reading the example source."),
        node({
            choice("wow-some-options-2", "Wow, some options!", {narration("you-got-it-pal-2", "You got it, pal!")}),
            choice("can-i-put-text-inside", "Can I put text inside options?", {
                narration("yes-you-can-have-lines", "Yes! You can have lines and even other options inside a choice."),
                choice("like-this-2", "Like this!", {narration("wow-2", "Wow!")}),
                choice("or-this-2", "Or this!", {narration("incredible-2", "Incredible!")}),
            }),
        }),
        node({
            narration("effects-represent-things-that-happen", "Effects represent things that happen in the game, such as fading the screen or taking damage."),
            effect([](Context& ctx) { ctx.session.emit(FadeRequested{0.5f}); }),
            choice("nice", "Nice!", {narration("thanks", "Thanks!")}),
            choice("but-it-didn-t-actually", "But it didn't actually fade!", {
                narration("this-command-line-host-just", "This command-line host just prints the fade request. A real game can handle the event."),
            }),
        }),
        node({
            narration("in-parlay-ordinary-iroha-payloads", "In Parlay, ordinary Iroha Payloads can store state between steps. Let's give this session a name."),
            effect([](Context& ctx) { ctx.session.get<TutorialState>()->name = "Bob"; }),
            narration("session-name", "Dynamic text can read that data. My name is {$name}")
                .bind("name", [](const Context& ctx) { return ctx.session.get<TutorialState>()->name; }),
            choice("what-can-i-store", "What can I store?", {narration("any-supported-c-payload-type", "Any supported C++ Payload type, including your own structures.")}),
            choice("where-do-variables-live", "Where do variables live?", {
                narration("interaction-local-data-lives-on", "Interaction-local data lives on the session. Persistent data belongs to the related game entities."),
            }),
        }),
        node({
            narration("conditions-can-control-whether-a", "Conditions can control whether a node runs or a choice is available. Start with five gold."),
            effect([](Context& ctx) { ctx.session.trait<TutorialProgress>()->gold = 5; }),
        }),
        node("gold check", {
            narration("the-following-choices-depend-on", "The following choices depend on how much gold you have."),
            reply("enough-gold", "Wow, I have {$gold :number} gold!", {
                line("you-can-buy-an-item", "You can buy an item!"),
                line("you-can-buy-a-weapon", "You can buy a weapon!"),
            }).bind("gold", gold)
                .needs("More than five gold", [gold](const Context& ctx) { return gold(ctx) > 5; }),
            reply("too-little-gold", "I have only {$gold :number} gold!", {
                line("you-can-t-buy-an", "You can't buy an item!"),
            }).bind("gold", gold)
                .needs("Five gold or less", [gold](const Context& ctx) { return gold(ctx) <= 5; }),
        }),
        node({
            narration("jumps-return-to-a-named", "Jumps return to a named anchor. Try changing your gold and visiting the check again."),
            reply("please-give-me-gold", "Please give me gold", {
                line("sure", "Sure!"),
                effect([gold](Context& ctx) { ctx.session.trait<TutorialProgress>()->gold = gold(ctx) + 1; }),
                jump("gold check"),
            }),
            reply("here-have-some-gold", "Here, have some gold", {
                line("thanks-2", "Thanks!"),
                effect([gold](Context& ctx) { ctx.session.trait<TutorialProgress>()->gold = gold(ctx) - 1; }),
                jump("gold check"),
            }),
            choice("i-m-done", "I'm done", {narration("thanks-for-playing", "Thanks for playing!")}),
        }),
    }, {.category = "tutorial", .setup = setup_tutorial});
}

struct PlayerState { int bread = 0; bool hungry = true; };

Entity quartermaster_example() {
    return interaction("quartermaster.intro", {
        narration("the-quartermaster-looks-up-from", "The quartermaster looks up from his ledger."),
        line("need-something", "Need something?"),
        node("questions", {
            reply("where-am-i", "Where am I?", {
                line("an-archaeological-camp", "An archaeological camp."),
                reply("what-are-you-digging-for", "What are you digging for?", {line("that-s-a-question-for", "That's a question for the scholars.")}),
                reply("never-mind", "Never mind."),
            }),
            reply("do-you-have-anything-to", "Do you have anything to eat?", {
                line("i-suppose-we-can-spare", "I suppose we can spare something."),
                effect([](Context& ctx) {
                    ctx.player.update<PlayerState>([](PlayerState& state) {
                        ++state.bread;
                        state.hungry = false;
                    });
                }),
                narration("bread-count", "You now have {$count :number} bread.")
                    .bind("count", [](const Context& ctx) { return ctx.player.get<PlayerState>()->bread; }),
            }).needs("Hungry", [](const Context& ctx) { return ctx.player.get<PlayerState>()->hungry; }),
            choice("leave", "Leave", {line("much-appreciated", "Much appreciated."), end()}),
        }),
        line("anything-else", "Anything else?"),
        jump("questions"),
    }, {.category = "camp"});
}

void show_message(const Message& message) {
    if (message.kind == MessageKind::dialogue) std::cout << message.actor_name << ": ";
    if (message.kind == MessageKind::action) std::cout << "[" << message.actor_name << "] ";
    std::cout << iroha::resolve_text(message.text).value;
}

// This host reads the current snapshot and issues commands. The library has no
// dependency on this loop, and another presentation can attach to the session.
int run(Entity session) {
    const auto runner = session.trait<Session>().value();
    session.listen<FadeRequested>([](const iroha::Event<FadeRequested>& event) {
        std::cout << "[fadeUp(" << event.data->duration << ")]\n";
    });
    for (;;) {
        const auto state = runner.state.get();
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
                if (!option.available && option.condition_label) std::cout << " (requires " << iroha::resolve_text(*option.condition_label).value << ')';
                std::cout << '\n';
            }
            std::cout << "Choose a number (r to refresh, q to quit): ";
        } else {
            if (state.status == Status::yielded) std::cout << "Turn yielded to " << state.turn_actor << '\n';
            std::cout << "Enter to continue, q to quit: ";
        }
        std::string input;
        if (!std::getline(std::cin, input) || input == "q") {
            (void)runner.cancel();
            continue;
        }
        if (state.status != Status::awaiting_choice) {
            (void)runner.advance();
        } else if (input == "r") {
            (void)runner.refresh_choices();
        } else {
            std::size_t index = 0;
            const auto result = std::from_chars(input.data(), input.data() + input.size(), index);
            if (result.ec != std::errc{} || result.ptr != input.data() + input.size()
                || index == 0 || index > state.choices.size() || !runner.choose(state.choices[index - 1].id)) {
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
    auto session = definition.trait<Interaction>()->start({.player = player, .npc = npc});
    const auto result = run(session);
    session.destroy();
    definition.destroy();
    player.destroy();
    npc.destroy();
    world.destroy();
    return result;
}
