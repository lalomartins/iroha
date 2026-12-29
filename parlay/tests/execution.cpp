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
    check(!advance(session) && choose(session, ask.id) && selections == std::vector{ask.id},
        "Menu accepted advance, rejected a choice or lost the selection event");
    text(session, "Answer");
    check(advance(session) && state(session).choices.size() == 2 && !choose(session, skip.id),
        "Nested menu accepted sibling's stale choice");
    check(choose(session, state(session).choices[0].id), "Nested choice failed");
    text(session, "More");
    check(advance(session), "Nested terminal did not continue");
    text(session, "Continue");
    int completions = 0;
    session.listen<InteractionFinished>([&](const iroha::Event<InteractionFinished>& event) {
        check(state(session).status == Status::completed && event.data->status == Status::completed,
            "Completion event preceded committed state");
        ++completions;
    });
    check(advance(session) && state(session).status == Status::completed && completions == 1
        && !advance(session) && !cancel(session), "Completion did not stop execution");
    session.destroy();

    auto skip_session = start_interaction(definition);
    (void)advance(skip_session);
    check(choose(skip_session, state(skip_session).choices[1].id), "Second sibling choice failed");
    text(skip_session, "Skipped");
    (void)advance(skip_session);
    text(skip_session, "Continue");
    skip_session.destroy();

    auto empty_branch = start_interaction(definition);
    (void)advance(empty_branch);
    (void)choose(empty_branch, state(empty_branch).choices[0].id);
    (void)advance(empty_branch);
    (void)choose(empty_branch, state(empty_branch).choices[1].id);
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
    check(text_evaluations == 0 && definition.get<InteractionDefinition>()->steps().size() == 2,
        "Definition evaluated dynamic text or lost authored steps");
    auto first_player = Entity::create();
    first_player.add(Inventory{2});
    auto second_player = Entity::create();
    second_player.add(Inventory{0});
    auto a = start_interaction(definition, {.player = first_player});
    auto b = start_interaction(definition, {.player = second_player});
    check(text_evaluations == 2 && iroha::resolve_text(state(a).choices[0].message.text).value == "Count 0"
        && iroha::resolve_text(state(b).choices[0].message.text).value == "Count 0", "Session initialization was shared");
    check(state(a).choices[1].available && !state(b).choices[1].available
        && iroha::resolve_text(*state(b).choices[1].condition_label).value == "Two gold", "Conditions did not use instance context");
    const auto old_a = state(a).choices[0].id;
    const auto old_b = state(b).choices[0].id;
    check(!choose(a, old_b) && !choose(b, state(b).choices[1].id), "Foreign or disabled choice accepted");
    check(choose(a, old_a) && iroha::resolve_text(state(a).choices[0].message.text).value == "Count 1"
        && iroha::resolve_text(state(b).choices[0].message.text).value == "Count 0" && !choose(a, old_a), "Jump reused choice ID or session data");
    auto buy = state(a).choices[1].id;
    first_player.set(Inventory{0});
    check(!choose(a, buy) && state(a).status == Status::awaiting_choice && !state(a).choices[1].available,
        "Choice did not revalidate its condition");
    second_player.set(Inventory{2});
    check(refresh_choices(b) && state(b).choices[1].available && !choose(b, old_b), "Refresh did not replace stale choices");
    int cancellations = 0;
    a.listen<InteractionFinished>([&](const iroha::Event<InteractionFinished>& event) {
        check(event.data->status == Status::cancelled && state(a).status == Status::cancelled, "Wrong cancellation event");
        ++cancellations;
    });
    check(cancel(a) && cancellations == 1 && !cancel(a) && !choose(a, old_a), "Cancellation did not terminate");
    definition.destroy(); // A running session retains its immutable program.
    check(choose(b, state(b).choices[2].id) && state(b).status == Status::completed, "Active session lost destroyed definition");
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
    auto session = start_interaction(definition, {.player = player, .npc = npc, .actors = {{"guide", guide}}});
    text(session, "Start");
    std::vector<InteractionState> views;
    session.observe<InteractionState>([&](const iroha::StateEvent<InteractionState>& event) { views.push_back(*event.data->current); });
    world.listen<Trigger>([&](const iroha::Event<Trigger>&) {
        check(advance(session) && !advance(session), "Overlapping commands were accepted");
    });
    world.emit(Trigger{});
    text(session, "3");
    check(order == std::vector{1,2,3} && state(session).message->actor == guide && views.size() == 1,
        "Effect and dynamic text ordering failed across queued events");
    check(advance(session) && state(session).status == Status::yielded && state(session).turn_participant == guide,
        "Turn did not yield to named actor");
    (void)advance(session);
    text(session, "Take item", MessageKind::action);
    check(advance(session) && state(session).status == Status::completed, "Explicit end did not stop continuation");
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
    auto session = start_interaction(loop);
    check(state(session).status == Status::failed && !state(session).error.empty(), "Automatic loop did not stop");
    session.destroy(); loop.destroy();
    auto failure = interaction("exception", {effect([](Context&) { throw std::runtime_error("effect failed"); })});
    session = start_interaction(failure);
    check(state(session).status == Status::failed && state(session).error == "effect failed", "Effect failure was not visible");
    session.destroy(); failure.destroy();
    check(!advance(session) && !choose(session, 1) && !cancel(session), "Stale session accepted a command");
}

void repeated_messages() {
    const auto definition = interaction("repeat", {line("again", "Again"), line("again-2", "Again")});
    const auto session = start_interaction(definition);
    auto revision = state(session).revision;
    int deliveries = 0;
    session.observe<InteractionState>([&](const iroha::StateEvent<InteractionState>& event) {
        check(event.data->current->revision == revision + 1, "A boundary reused the previous revision");
        revision = event.data->current->revision;
        ++deliveries;
    });
    check(advance(session) && deliveries == 1, "Repeated identical line did not notify observers");
    text(session, "Again");
    check(advance(session) && deliveries == 2, "Completion was not observable");
    session.destroy();
    definition.destroy();
}

void interrupted_selection() {
    auto definition = interaction("interrupted", {choice("select", "Select", {line("unexpected", "Unexpected")})});
    auto session = start_interaction(definition);
    const auto id = state(session).choices.front().id;
    session.listen<ChoiceSelected>([](const iroha::Event<ChoiceSelected>&) {
        throw std::runtime_error("Observer interrupted delivery");
    });
    try {
        (void)choose(session, id);
        throw std::logic_error("Observer exception was swallowed");
    } catch (const std::runtime_error& error) {
        check(std::string{error.what()} == "Observer interrupted delivery", "Wrong observer failure");
    }
    check(!choose(session, id) && !refresh_choices(session) && cancel(session),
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
    const auto session = start_interaction(definition);
    const auto& intro = state(session).message->text;
    check(intro.source() == "interactions.camp.discovery.intro" && !intro.is_literal()
        && iroha::resolve_text(intro).value.find("Ada") != std::string::npos, "Scoped fallback was not bound");
    check(advance(session), "Cannot advance localized introduction");
    const auto& ask = state(session).choices.front().message.text;
    auto catalogs = std::make_shared<iroha::Catalogs>();
    catalogs->add_catalog_yaml("locale: en\nmessages: {interactions.camp.discovery.ask: 'Ask {$count} times'}\n");
    const auto resolved = iroha::resolve_text(ask, {{"en"}, catalogs});
    for (const auto& diagnostic : resolved.diagnostics) std::cerr << diagnostic << '\n';
    check(ask.source() == "interactions.camp.discovery.ask" && !ask.fallback_pattern()
        && resolved.value.find('3') != std::string::npos,
        "Catalog-only choice did not retain its bindings");
    const auto custom = interaction("camp", {say("intro")}, {.localization_scope = "custom"});
    const auto custom_session = start_interaction(custom);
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
