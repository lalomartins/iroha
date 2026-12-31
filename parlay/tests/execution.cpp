#include <iostream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

import parlay;

namespace {

using namespace parlay;

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

Session runner(Entity session) { return session.trait<Session>().value(); }

const InteractionState& state(Entity session) { return *session.get<InteractionState>(); }

void text(Entity session, std::string expected, MessageKind kind = MessageKind::dialogue) {
    check(state(session).status == Status::awaiting_advance && state(session).message
        && iroha::resolve_text(state(session).message->text).value == expected && state(session).message->kind == kind,
        "Unexpected interaction message");
}

struct LocalState { int count = 0; };
struct Inventory { int gold = 0; bool operator==(const Inventory&) const = default; };

void nested_branches() {
    auto definition = interaction("branch", {
        narration("intro", "Intro"),
        node({
            reply("ask", "Ask", {
                line("answer", "Answer"),
                choice("follow-up", "Follow-up", {line("more", "More")}),
                choice("no-thanks", "No thanks"),
            }).category("questions"),
            choice("skip", "Skip", {line("skipped", "Skipped")}),
        }),
        line("continue", "Continue"),
    });
    const auto authored = definition.trait<Interaction>();
    check(authored && authored->name.get() == "branch" && !authored->category.get(),
        "Interaction Trait did not expose definition metadata");
    auto session = authored->start();
    const auto run = session.trait<Session>();
    check(run && run->status == Status::awaiting_advance && run->message.get() == state(session).message,
        "Session Trait did not expose the current message");
    text(session, "Intro", MessageKind::narration);
    check(!run->choose(1) && run->advance(), "Invalid selection advanced narration");
    check(run->status == Status::awaiting_choice && run->choices.get().size() == 2,
        "Sibling choices did not form a single menu");
    const auto ask = state(session).choices[0];
    const auto skip = state(session).choices[1];
    check(ask.message.kind == MessageKind::dialogue && ask.message.actor_name == "player"
        && ask.message.category == "questions" && skip.message.kind == MessageKind::action,
        "Choice attribution or category lost");
    std::vector<ChoiceId> selections;
    session.listen<ChoiceSelected>([&](const iroha::Event<ChoiceSelected>& event) {
        selections.push_back(event.data->choice.id);
    });
    check(!run->advance() && run->choose(ask.id) && selections == std::vector{ask.id},
        "Menu accepted advance, rejected a choice or lost the selection event");
    text(session, "Answer");
    check(run->advance() && state(session).choices.size() == 2 && !run->choose(skip.id),
        "Nested menu accepted sibling's stale choice");
    check(run->choose(state(session).choices[0].id), "Nested choice failed");
    text(session, "More");
    check(run->advance(), "Nested terminal did not continue");
    text(session, "Continue");
    int completions = 0;
    session.listen<InteractionFinished>([&](const iroha::Event<InteractionFinished>& event) {
        check(state(session).status == Status::completed && event.data->status == Status::completed,
            "Completion event preceded committed state");
        ++completions;
    });
    check(run->advance() && state(session).status == Status::completed && completions == 1
        && !run->advance() && !run->cancel(), "Completion did not stop execution");
    session.destroy();
    check(!run->is_alive(), "Destroyed session left a live Trait");

    auto skip_session = definition.trait<Interaction>().value().start();
    (void)runner(skip_session).advance();
    check(runner(skip_session).choose(state(skip_session).choices[1].id), "Second sibling choice failed");
    text(skip_session, "Skipped");
    (void)runner(skip_session).advance();
    text(skip_session, "Continue");
    skip_session.destroy();

    auto empty_branch = definition.trait<Interaction>().value().start();
    (void)runner(empty_branch).advance();
    (void)runner(empty_branch).choose(state(empty_branch).choices[0].id);
    (void)runner(empty_branch).advance();
    (void)runner(empty_branch).choose(state(empty_branch).choices[1].id);
    text(empty_branch, "Continue");
    empty_branch.destroy();
    definition.destroy();
}

void dynamic_choices_and_instances() {
    int text_evaluations = 0;
    auto definition = interaction("loop", {
        node("menu", {
            node({line("should-be-skipped", "Should be skipped"), effect([](Context& ctx) { ctx.session.get<LocalState>()->count = 100; })})
                .needs([](const Context&) { return false; }),
            reply("dynamic-1", [&](const Context& ctx) {
                ++text_evaluations;
                return "Count " + std::to_string(ctx.session.get<LocalState>()->count);
            }, {
                effect([](Context& ctx) { ++ctx.session.get<LocalState>()->count; }),
                jump("menu"),
            }),
            choice("buy", "Buy", {end()}).needs("Two gold", [](const Context& ctx) { return ctx.player.get<Inventory>()->gold >= 2; }),
            choice("leave", "Leave", {end()}),
        }),
        line("unreachable", "Unreachable"),
    }, {.setup = [](Context& ctx) { ctx.session.add(LocalState{}); }});
    check(text_evaluations == 0 && definition.trait<Interaction>()->steps().size() == 2,
        "Definition evaluated dynamic text or lost authored steps");
    auto first_player = Entity::create();
    first_player.add(Inventory{2});
    auto second_player = Entity::create();
    second_player.add(Inventory{0});
    auto a = definition.trait<Interaction>().value().start({.player = first_player});
    auto b = definition.trait<Interaction>().value().start({.player = second_player});
    check(text_evaluations == 2 && iroha::resolve_text(state(a).choices[0].message.text).value == "Count 0"
        && iroha::resolve_text(state(b).choices[0].message.text).value == "Count 0", "Session initialization was shared");
    check(state(a).choices[1].available && !state(b).choices[1].available
        && iroha::resolve_text(*state(b).choices[1].condition_label).value == "Two gold", "Conditions did not use instance context");
    const auto old_a = state(a).choices[0].id;
    const auto old_b = state(b).choices[0].id;
    check(!runner(a).choose(old_b) && !runner(b).choose(state(b).choices[1].id), "Foreign or disabled choice accepted");
    check(runner(a).choose(old_a) && iroha::resolve_text(state(a).choices[0].message.text).value == "Count 1"
        && iroha::resolve_text(state(b).choices[0].message.text).value == "Count 0" && !runner(a).choose(old_a), "Jump reused choice ID or session data");
    auto buy = state(a).choices[1].id;
    first_player.set(Inventory{0});
    check(!runner(a).choose(buy) && state(a).status == Status::awaiting_choice && !state(a).choices[1].available,
        "Choice did not revalidate its condition");
    second_player.set(Inventory{2});
    check(runner(b).refresh_choices() && state(b).choices[1].available && !runner(b).choose(old_b), "Refresh did not replace stale choices");
    int cancellations = 0;
    a.listen<InteractionFinished>([&](const iroha::Event<InteractionFinished>& event) {
        check(event.data->status == Status::cancelled && state(a).status == Status::cancelled, "Wrong cancellation event");
        ++cancellations;
    });
    check(runner(a).cancel() && cancellations == 1 && !runner(a).cancel() && !runner(a).choose(old_a), "Cancellation did not terminate");
    definition.destroy(); // A running session retains its immutable program.
    check(runner(b).choose(state(b).choices[2].id) && state(b).status == Status::completed, "Active session lost destroyed definition");
    a.destroy(); b.destroy(); first_player.destroy(); second_player.destroy();
}

struct Trigger {};

void effects_and_events() {
    auto world = iroha::World::create();
    auto player = Entity::create(world);
    auto npc = Entity::create(world);
    auto guide = Entity::create(world);
    player.add(Inventory{});
    std::vector<int> order;
    auto definition = interaction("effects", {
        line("start", "Start"),
        effect([&](Context& ctx) {
            check(ctx.world == world && ctx.player == player && ctx.npc == npc && ctx.actor("guide") == guide,
                "Missing actor/world context");
            order.push_back(1);
            ctx.player.update<Inventory>([](Inventory& inventory) { inventory.gold = 1; });
        }),
        line("dynamic-2", [&](const Context& ctx) {
            order.push_back(3);
            return std::to_string(ctx.player.get<Inventory>()->gold);
        }).actor("guide").on_enter([&](Context& ctx) {
            order.push_back(2);
            check(ctx.player.get<Inventory>()->gold == 2, "Effect did not wait for prior state reactions");
            ctx.player.update<Inventory>([](Inventory& inventory) { ++inventory.gold; });
        }),
        yield_turn("guide"),
        action("take-item", "Take item"),
        end(),
        effect([](Context&) { throw std::runtime_error("Unreachable effect executed"); }),
    });
    player.observe<Inventory>([&](const iroha::StateEvent<Inventory>& event) {
        if (event.data->current->gold == 1) player.update<Inventory>([](Inventory& inventory) { ++inventory.gold; });
    });
    auto session = definition.trait<Interaction>().value().start({.player = player, .npc = npc, .actors = {{"guide", guide}}});
    text(session, "Start");
    std::vector<InteractionState> views;
    session.observe<InteractionState>([&](const iroha::StateEvent<InteractionState>& event) { views.push_back(*event.data->current); });
    world.listen<Trigger>([&](const iroha::Event<Trigger>&) {
        check(runner(session).advance() && !runner(session).advance(), "Overlapping commands were accepted");
    });
    world.emit(Trigger{});
    text(session, "3");
    check(order == std::vector{1,2,3} && state(session).message->actor == guide && views.size() == 1,
        "Effect and dynamic text ordering failed across queued events");
    check(runner(session).advance() && state(session).status == Status::yielded && state(session).turn_participant == guide,
        "Turn did not yield to named actor");
    (void)runner(session).advance();
    text(session, "Take item", MessageKind::action);
    check(runner(session).advance() && state(session).status == Status::completed, "Explicit end did not stop continuation");
    session.destroy(); definition.destroy(); player.destroy(); npc.destroy(); guide.destroy(); world.destroy();
}

void validation_and_failures() {
    auto invalid = [](auto create) {
        try { auto definition = create(); definition.destroy(); }
        catch (const std::invalid_argument&) { return; }
        throw std::runtime_error("Invalid definition was accepted");
    };
    invalid([] { return interaction("bad", {jump("missing")}); });
    invalid([] { return interaction("bad", {node("same", {}), node("same", {})}); });
    invalid([] { return interaction("bad", {choice("a", "a"), line("between", "between"), choice("b", "b")}); });
    auto loop = interaction("infinite", {node("loop", {jump("loop")})});
    auto session = loop.trait<Interaction>().value().start();
    check(state(session).status == Status::failed && !state(session).error.empty(), "Automatic loop did not stop");
    session.destroy(); loop.destroy();
    auto failure = interaction("exception", {effect([](Context&) { throw std::runtime_error("effect failed"); })});
    session = failure.trait<Interaction>().value().start();
    check(state(session).status == Status::failed && state(session).error == "effect failed", "Effect failure was not visible");
    session.destroy(); failure.destroy();
    check(!session.trait<Session>(), "Destroyed session still exposed a runner");
}

void repeated_messages() {
    const auto definition = interaction("repeat", {line("again", "Again"), line("again-2", "Again")});
    const auto session = definition.trait<Interaction>().value().start();
    auto revision = state(session).revision;
    int deliveries = 0;
    session.observe<InteractionState>([&](const iroha::StateEvent<InteractionState>& event) {
        check(event.data->current->revision == revision + 1, "A boundary reused the previous revision");
        revision = event.data->current->revision;
        ++deliveries;
    });
    check(runner(session).advance() && deliveries == 1, "Repeated identical line did not notify observers");
    text(session, "Again");
    check(runner(session).advance() && deliveries == 2, "Completion was not observable");
    session.destroy();
    definition.destroy();
}

void interrupted_selection() {
    auto definition = interaction("interrupted", {choice("select", "Select", {line("unexpected", "Unexpected")})});
    auto session = definition.trait<Interaction>().value().start();
    const auto id = state(session).choices.front().id;
    session.listen<ChoiceSelected>([](const iroha::Event<ChoiceSelected>&) {
        throw std::runtime_error("Observer interrupted delivery");
    });
    try {
        (void)runner(session).choose(id);
        throw std::logic_error("Observer exception was swallowed");
    } catch (const std::runtime_error& error) {
        check(std::string{error.what()} == "Observer interrupted delivery", "Wrong observer failure");
    }
    check(!runner(session).choose(id) && !runner(session).refresh_choices() && runner(session).cancel(),
        "An interrupted selection could be replayed or could not be cancelled");
    session.destroy(); definition.destroy();
}

}

void localization_scope() {
    using namespace parlay;
    const auto definition = interaction("camp.discovery", {
        say("intro").fallback("Hello, {$name}!").bind("name", "Ada"),
        choice("ask").bind("count", 3),
    });
    const auto session = definition.trait<Interaction>().value().start();
    const auto& intro = state(session).message->text;
    check(intro.source() == "interactions.camp.discovery.intro" && !intro.is_literal()
        && iroha::resolve_text(intro).value.find("Ada") != std::string::npos, "Scoped fallback was not bound");
    check(runner(session).advance(), "Cannot advance localized introduction");
    const auto& ask = state(session).choices.front().message.text;
    auto catalogs = std::make_shared<iroha::Catalogs>();
    catalogs->add_catalog_yaml("locale: en\nmessages: {interactions.camp.discovery.ask: 'Ask {$count} times'}\n");
    const auto resolved = iroha::resolve_text(ask, {{"en"}, catalogs});
    for (const auto& diagnostic : resolved.diagnostics) std::cerr << diagnostic << '\n';
    check(ask.source() == "interactions.camp.discovery.ask" && !ask.fallback_pattern()
        && resolved.value.find('3') != std::string::npos,
        "Catalog-only choice did not retain its bindings");
    const auto custom = interaction("camp", {say("intro")}, {.localization_scope = "custom"});
    const auto custom_session = custom.trait<Interaction>().value().start();
    check(state(custom_session).message->text.source() == "custom.intro", "Scope override was ignored");
    custom_session.destroy(); custom.destroy(); session.destroy(); definition.destroy();
}

int main() {
    try {
        nested_branches();
        dynamic_choices_and_instances();
        effects_and_events();
        validation_and_failures();
        repeated_messages();
        interrupted_selection();
        localization_scope();
        std::cout << "Parlay tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
