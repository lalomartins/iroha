#include <any>
#include <deque>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

import clockwork.ui;

namespace {

using namespace clockwork::ui;

void check(bool condition, const char* failure) {
    if (!condition) {
        throw std::runtime_error(failure);
    }
}

struct TestState {
    struct Left {
        int count = 23;
        bool operator==(const Left&) const = default;
    };
    struct Right {
        int count = 42;
        bool operator==(const Right&) const = default;
    };

    int unrelated = 7;
    Left left;
    Right right;

    bool operator==(const TestState&) const = default;
};

using LeftMember = StateMember<&TestState::left>;
using RightMember = StateMember<&TestState::right>;

const Composite<TestState> shared_counter{
    .build = [](auto context) -> Component {
        return Row{.children = {
            SimpleText{}.watch(WholeState<TestState>{}, [](SimpleText& target, const StateUpdate<TestState>& update) {
                target.set_text(iroha::TextLiteral{std::to_string(update.current->unrelated)});
            }),
            Button{.on_click = [context] { context.update([](auto& state) { ++state.unrelated; }); }},
        }};
    },
};

template <typename T>
const Composite<T> projected_counter{
    .build = [](auto context) -> Component {
        return Row{.children = {
            SimpleText{}.watch(WholeState<T>{}, [](SimpleText& target, const StateUpdate<T>& update) {
                target.set_text(iroha::TextLiteral{std::to_string(update.current->count)});
            }),
            Button{.on_click = [context] { context.update([](T& state) { ++state.count; }); }},
            Button{.on_click = [context] { context.emit(T{.count = 0}); }},
        }};
    },
};

const std::vector<Component>& children(const CompositeMount& mount) {
    return mount.root.get_if<Column>()->children;
}

const std::string& displayed(const CompositeMount& mount) {
    return mount.root.get_if<Row>()->children[0].get_if<SimpleText>()->text.source();
}

void activate(const CompositeMount& mount, std::size_t index = 1) {
    mount.root.get_if<Row>()->children[index].get_if<Button>()->activate();
}

void verify_shared_state() {
    const Composite<TestState> parent{
        .build = [](auto context) -> Component {
            return Column{.children = {
                shared_counter(context),
                Separator{},
                shared_counter.with(context.state()),
                shared_counter(),
            }};
        },
    };
    auto source = std::make_shared<State<TestState>>(TestState{});
    auto root = parent.with(source).mount();
    auto left = children(*root)[0].mount();
    auto right = children(*root)[2].mount();
    auto independent = children(*root)[3].mount();
    check(displayed(*left) == "7" && displayed(*right) == "7", "shared initial state");

    activate(*left);
    check(displayed(*left) == "8" && displayed(*right) == "8", "siblings update together");
    check(displayed(*independent) == "7", "default child keeps its own state");
    check(source->history().size() == 2, "shared edit produces one commit");
}

void verify_projected_state() {
    const Composite<TestState> parent{
        .build = [](auto context) -> Component {
            return Column{.children = {
                projected_counter<TestState::Left>.with(context.project(LeftMember{})),
                Separator{},
                projected_counter<TestState::Right>(context, RightMember{}),
            }};
        },
    };
    auto source = std::make_shared<State<TestState>>(TestState{});
    auto observer = source->sub(&TestState::left);
    auto root = parent.with(source).mount();
    auto left = children(*root)[0].mount();
    auto right = children(*root)[2].mount();
    check(displayed(*left) == "23" && displayed(*right) == "42", "projected initial state");

    int right_refreshes = 0;
    right->on_change = [&] { ++right_refreshes; };
    activate(*left);
    check(displayed(*left) == "24" && right_refreshes == 0, "unchanged projection is silent");
    check(source->snapshot()->unrelated == 7 && observer->snapshot()->count == 24,
          "writeback preserves other fields and updates existing projections");
    check(source->history().size() == 2, "projected edit produces one parent commit");

    activate(*right, 2);
    check(displayed(*right) == "0" && source->snapshot()->left.count == 24 &&
          source->snapshot()->unrelated == 7, "projected emit replaces only its member");

    auto queued = source->subscribe(WholeState<TestState>{}, [&](const StateUpdate<TestState>& update) {
        if (update.current->unrelated == 8 && update.current->left.count == 24) {
            activate(*left);
            activate(*right);
        }
    });
    source->update([](auto& value) { value.unrelated = 8; });
    const auto latest = source->snapshot();
    check(latest->left.count == 25 && latest->right.count == 1 && latest->unrelated == 8,
          "queued projected edits compose against the latest parent snapshot");
}

void verify_initial_slot_child() {
    using Count = StateMember<&TestState::unrelated>;
    auto text = SimpleText{}.watch(Count{}, [](SimpleText& target, int count) {
        target.set_text(iroha::TextLiteral{std::to_string(count)});
    });
    const auto slot = Slot{.child = text};
    const Composite<TestState> definition{
        .build = [slot](auto) -> Component { return slot; },
    };
    auto source = std::make_shared<State<TestState>>(TestState{});
    auto first = definition.with(source).mount();
    auto second = definition().mount();
    auto first_child = first->root.get_if<Slot>()->child();
    auto second_child = second->root.get_if<Slot>()->child();
    check(first_child && second_child && first_child != second_child, "slot copies own their initial child");
    check(first_child->get_if<SimpleText>()->text.source() == "7", "slot delivers initial state to its child");

    source->update([](auto& value) { value.unrelated = 8; });
    check(first_child == first->root.get_if<Slot>()->child() && first_child->get_if<SimpleText>()->text.source() == "8",
          "slot keeps its initial child mounted through state updates");
    check(second_child->get_if<SimpleText>()->text.source() == "7", "other slot mounts stay independent");

    auto changed = slot;
    changed.clear();
    check(changed.empty(), "initial slot child can be cleared");
    changed.set_child(SimpleText{.text = iroha::TextLiteral{"replacement"}});
    check(changed.child()->get_if<SimpleText>()->text.source() == "replacement", "slot accepts a replacement");
}

struct GameState {
    int score = 10;
    bool operator==(const GameState&) const = default;
};

void verify_entity_nodes() {
    using Score = StateMember<&GameState::score>;
    using Count = StateMember<&TestState::unrelated>;
    const auto game = iroha::create_entity();
    iroha::create_payload<GameState>(game);

    const Composite<TestState> screen{
        .build = [game](auto context) -> Node {
            return Row{.children = {
                SimpleText{}.watch(game, Score{}, [](SimpleText& text, int value) {
                    text.set_text(iroha::TextLiteral{std::to_string(value)});
                }),
                Input<int>{}.bind_two_way(game, Score{}),
                SimpleText{}.watch(Count{}, [](SimpleText& text, int value) {
                    text.set_text(iroha::TextLiteral{std::to_string(value)});
                }),
                Slot{.child = Button{.text = iroha::TextLiteral{"Initial"}}}
            }};
        }
    };
    auto entity = screen.factory()();
    check(iroha::get<TestState>(entity) && !iroha::get<GameState>(entity),
          "Composite's own state did not live on its entity");
    auto* mount = iroha::get<CompositeMount>(entity);
    auto row = mount->root.entity();
    auto children = iroha::get<iroha::Children>(row)->entities;
    check(iroha::get<iroha::Parent>(row)->entity == entity && children.size() == 4,
          "Composite hierarchy did not match its node tree");
    auto label = children[0], input = children[1], own_label = children[2], slot = children[3];
    check(iroha::find_component<NodeBehavior<SimpleText>>(label) && iroha::get<SimpleText>(label)->text.source() == "10"
        && iroha::get<SimpleText>(own_label)->text.source() == "7", "Initial external and local watches did not run");
    check(iroha::get<Input<int>>(input)->value == 10, "External binding did not read game state");
    change_node<Input<int>>(input, 12);
    check(iroha::get<GameState>(game)->score == 12 && iroha::get<SimpleText>(label)->text.source() == "12",
          "External binding did not write the actual game entity");
    present_node(input, [&] { change_node<Input<int>>(input, 99); });
    check(iroha::get<GameState>(game)->score == 12, "Presentation feedback was not blocked");
    iroha::update<TestState>(entity, [](auto& value) { value.unrelated = 13; });
    check(iroha::get<SimpleText>(own_label)->text.source() == "13" && iroha::get<SimpleText>(label)->text.source() == "12",
          "Local state and external state were mixed");

    auto original = slot.children().front();
    iroha::get<Slot>(slot)->set_child(SimpleText{.text = iroha::TextLiteral{"Replacement"}});
    auto replacement = slot.children().front();
    check(!iroha::is_alive(original) && iroha::get<SimpleText>(replacement)->text.source() == "Replacement",
          "Replacing a Slot did not replace the real subtree");
    iroha::get<Slot>(slot)->clear();
    check(!iroha::is_alive(replacement) && slot.children().empty(),
          "Clearing a Slot did not release the real subtree");

    iroha::destroy_tree(entity);
    check(!iroha::is_alive(entity) && !iroha::is_alive(row) && !iroha::is_alive(label)
        && iroha::is_alive(game), "Destroying UI incorrectly retained nodes or destroyed external state");
    check(iroha::get<iroha::Observers>(game)->entries.empty(), "Unmount retained external observers");
    iroha::set<GameState>(game, {14});
    iroha::destroy_entity(game);
}

void verify_slot_unmount_during_delivery() {
    using Count = StateMember<&TestState::unrelated>;
    const Composite<TestState> screen{
        .build = [](auto) -> Node {
            return Slot{.child = SimpleText{}.watch(Count{}, [](SimpleText& text, int value) {
                text.set_text(iroha::TextLiteral{std::to_string(value)});
            })}.watch(Count{}, [](Slot& slot, int value) {
                if (value == 0) slot.clear();
            });
        }
    };
    auto mount = screen().mount();
    const auto slot = mount->root.entity();
    auto child = slot.children().front();
    iroha::update<TestState>(mount->entity, [](auto& value) { value.unrelated = 0; });
    check(!iroha::is_alive(child) && iroha::get<Slot>(slot)->empty(),
        "A removed child survived its source event");
    iroha::update<TestState>(mount->entity, [](auto& value) { value.unrelated = 2; });
}

void verify_interaction_events() {
    const auto game = iroha::create_entity();
    iroha::create_payload<GameState>(game);
    int local_clicks = 0;
    int local_input = 0;
    const auto root = Node{Row{.children = {
        Button{.on_click = [&] { ++local_clicks; }},
        Button{.enabled = false},
        IconButton{.icon = Icons::back},
        Input<int>{.value = 3, .on_change = [&](int value) { local_input = value; }},
        Slider{},
        RadioGroup<int>{.value = 1, .on_change = [](int) {}}
    }}}.create();
    auto children = iroha::get<iroha::Children>(root)->entities;
    auto button = children[0], disabled = children[1], icon = children[2];
    auto input = children[3], slider = children[4], radio = children[5];

    std::vector<iroha::Entity> clicks;
    iroha::listen<Clicked>(root, [&](const iroha::Event<Clicked>& event) {
        check(event.receiver == root, "Click did not bubble to root");
        clicks.push_back(event.emitter);
        iroha::update<GameState>(game, [](auto& state) { ++state.score; });
    });

    // The legacy widget method and the Component Behavior use the same event path.
    iroha::get<Button>(button)->activate();
    check(local_clicks == 1 && clicks == std::vector{button} && iroha::get<GameState>(game)->score == 11,
          "Click did not invoke both DSL sugar and external game action");
    activate_node<Button>(disabled);
    present_node(button, [&] { activate_node<Button>(button); });
    check(clicks.size() == 1 && local_clicks == 1, "Disabled or presenting button emitted a click");

    activate_node<IconButton>(icon);
    check(clicks == std::vector{button, icon} && iroha::get<GameState>(game)->score == 12,
          "Button without DSL callback did not emit");
    iroha::set_parent(icon, button);
    activate_node<IconButton>(icon);
    check(clicks.back() == icon && clicks.size() == 3 && local_clicks == 1,
          "Bubbled child click incorrectly invoked ancestor DSL callback");

    iroha::get<Button>(button)->on_click = [&] { local_clicks += 2; };
    activate_node<Button>(button);
    check(local_clicks == 3 && clicks.size() == 4, "Click listener used an outdated DSL callback");
    iroha::set<Button>(button, Button{.on_click = [&] { local_clicks += 4; }});
    iroha::get<Button>(button)->activate();
    check(local_clicks == 7 && clicks.size() == 5, "Replacing a widget payload lost its interaction route");

    std::vector<std::pair<iroha::Entity, int>> integer_changes;
    iroha::listen<InputChanged<int>>(root, [&](const iroha::Event<InputChanged<int>>& event) {
        integer_changes.emplace_back(event.emitter, event.data->value);
    });
    int slider_changes = 0;
    iroha::listen<InputChanged<float>>(root, [&](const iroha::Event<InputChanged<float>>& event) {
        check(event.emitter == slider && event.data->value == 0.5f, "Incorrect slider event");
        ++slider_changes;
    });
    change_node<Input<int>>(input, 7);
    check(local_input == 7 && integer_changes == std::vector{std::pair{input, 7}}
        && iroha::get<Input<int>>(input)->value == 3, "Input event did not preserve controlled state");
    present_node(input, [&] { change_node<Input<int>>(input, 9); });
    check(local_input == 7 && integer_changes.size() == 1, "Presentation emitted an input change");
    change_node<Slider>(slider, 0.5f);
    check(slider_changes == 1, "Slider without a callback did not emit an event");
    change_node<RadioGroup<int>>(radio, -1);
    check(integer_changes.back() == std::pair{radio, -1} && iroha::get<RadioGroup<int>>(radio)->value == 1,
          "Radio input event incorrectly committed an unaccepted value");

    iroha::destroy_tree(root);
    check(iroha::is_alive(game), "Unmount destroyed unrelated game state");
    iroha::destroy_entity(game);
}

void verify_node_ids() {
    const Composite<TestState> composable{
        .node_id = "composable",
        .build = [](auto) -> Node {
            return Column{.node_id = "body", .children = {
                Button{.node_id = "deep", .text = iroha::TextLiteral{"Action"}}
            }};
        }
    };

    const auto root = Node{Column{.node_id = "root", .children = {
        composable(),
        composable().with_id("second"),
        Row{.node_id = "row"},
        Stack{.node_id = "stack"},
        Separator{.node_id = "separator"},
        SimpleText{.node_id = "text"},
        RichText{.node_id = "rich-text"},
        IconButton{.node_id = "icon", .icon = Icons::back},
        Toggle{.node_id = "toggle"},
        Checkbox{.node_id = "checkbox"},
        ProgressBar{.node_id = "progress"},
        Slider{.node_id = "slider"},
        Input<>{.node_id = "text-input"},
        Input<int>{.node_id = "integer-input"},
        Input<float>{.node_id = "float-input"},
        RadioGroup<int>{.node_id = "radio-group", .value = 1, .children = {
            Radio<int>{.node_id = "radio", .value = 1, .text = iroha::TextLiteral{"One"}}
        }},
        Slot{.node_id = "slot", .child = SimpleText{.node_id = "old-child"}},
        SimpleText{.node_id = ""},
        SimpleText{.node_id = std::nullopt},
        Node{SimpleText{.node_id = "cleared"}}.with_id(std::nullopt)
    }}}.create();

    check(find_node(root, "root") == root, "Root ID was not found");
    check(find_node(root, "missing") == iroha::Entity::None, "Missing ID was found");
    for (auto id : {"row", "stack", "separator", "text", "rich-text", "icon", "toggle", "checkbox",
                    "progress", "slider", "text-input", "integer-input", "float-input",
                    "radio-group", "radio", "slot", "old-child", ""}) {
        auto node = find_node(root, id);
        check(node && iroha::get<NodeId>(node)->value == id, "Builder ID was not materialized");
    }
    const auto& children = iroha::get<iroha::Children>(root)->entities;
    check(!iroha::get<NodeId>(children[children.size() - 2])
        && !iroha::get<NodeId>(children.back()) && !find_node(root, "cleared"),
        "Nullable or cleared recipe ID created a payload");

    auto first = find_node(root, "composable");
    auto second = find_node(root, "second");
    auto body = find_node(first, "body");
    check(iroha::get<CompositeMount>(first) && iroha::get<CompositeMount>(second)
        && iroha::get<iroha::Parent>(first)->entity == root
        && iroha::get<iroha::Parent>(body)->entity == first,
        "Composite ID identified the wrong entity in the hierarchy");
    auto first_deep = find_node(first, "deep");
    auto second_deep = find_node(second, "deep");
    check(first_deep != second_deep && find_node(root, "deep") == first_deep,
          "Repeated Composite IDs were not scoped by subtree or tree order");

    int clicks = 0;
    iroha::listen<Clicked>(second_deep, [&](const iroha::Event<Clicked>&) { ++clicks; });
    activate_node<Button>(first_deep);
    activate_node<Button>(second_deep);
    check(clicks == 1, "Lookup did not identify the correct event source");
    iroha::set<NodeId>(second_deep, {"renamed"});
    check(!find_node(second, "deep") && find_node(second, "renamed") == second_deep,
          "Lookup did not reflect the current NodeId payload");

    auto slot = find_node(root, "slot");
    auto old_child = find_node(slot, "old-child");
    iroha::get<Slot>(slot)->set_child(SimpleText{.node_id = "new-child"});
    check(!iroha::is_alive(old_child) && !find_node(root, "old-child") && find_node(slot, "new-child"),
          "Lookup retained a replaced Slot child");
    iroha::get<Slot>(slot)->clear();
    check(!find_node(root, "new-child"), "Lookup retained a removed node");
    iroha::destroy_tree(root);
    check(!find_node(root, "root"), "Lookup accessed a destroyed tree");
}

void verify_rich_text() {
    struct ContentState {
        std::string markdown = "# Initial";
        bool operator==(const ContentState&) const = default;
    };
    using MarkdownMember = StateMember<&ContentState::markdown>;
    auto source = std::make_shared<State<ContentState>>(ContentState{});
    auto root = Node{Column{.children = {
        RichText{.node_id = "rich-text"}.watch(source->entity(), MarkdownMember{},
            [](RichTextContent& content, const std::string& markdown) {
                content.markdown_source = iroha::TextLiteral{markdown};
            }),
        RichText{.node_id = "static-rich-text", .markdown_source = iroha::TextLiteral{"## Static *text*"}},
    }}}.create();
    const auto entity = find_node(root, "rich-text");
    check(entity.get<RichText>() && entity.get<RichTextContent>()
        && entity.get<RichTextContent>()->markdown_source.source() == "# Initial",
        "RichText did not materialize its node and content payloads or deliver its initial binding");
    const auto static_entity = find_node(root, "static-rich-text");
    check(static_entity.get<RichTextContent>()
        && static_entity.get<RichTextContent>()->markdown_source.source() == "## Static *text*"
        && !static_entity.get<RichText>()->markdown_source,
        "RichText .markdown_source did not materialize its content payload or remained on the widget");

    int refreshes = 0;
    root.listen<NodeChanged>([&](const iroha::Event<NodeChanged>&) { ++refreshes; });
    source->update([](ContentState& state) { state.markdown = "| A | B |\n| --- | --- |\n| 1 | 2 |"; });
    check(entity.get<RichTextContent>()->markdown_source.source()
        == "| A | B |\n| --- | --- |\n| 1 | 2 |" && refreshes == 1,
        "RichText binding did not update the content payload or signal a refresh");
    iroha::set<RichTextContent>(entity, RichTextContent{.markdown_source = iroha::TextLiteral{"## Direct"}});
    check(entity.get<RichTextContent>()->markdown_source.source() == "## Direct" && refreshes == 2,
        "RichTextContent replacement did not signal a refresh");
    iroha::set<RichTextContent>(entity, RichTextContent{.markdown_source = iroha::TextLiteral{"## Direct"}});
    check(refreshes == 2, "Equal RichTextContent replacement signaled a refresh");
    root.destroy_tree();

    auto initial_source = std::make_shared<State<ContentState>>(ContentState{});
    auto initial_root = Node{Column{.children = {
        RichText{.node_id = "initial-rich-text", .markdown_source = iroha::TextLiteral{"# Recipe"}}.watch(
            initial_source->entity(), MarkdownMember{},
            [](RichTextContent& content, const std::string& markdown) {
                content.markdown_source = iroha::TextLiteral{markdown};
            }),
    }}}.create();
    const auto initial_entity = find_node(initial_root, "initial-rich-text");
    check(initial_entity.get<RichTextContent>()
        && initial_entity.get<RichTextContent>()->markdown_source.source() == "# Initial",
        "RichText binding did not override initial .markdown_source content");
    initial_root.destroy_tree();
}

void verify_text_console() {
    std::vector<std::string> submissions;
    auto root = Node{Column{.children = {
        TextConsole{.node_id = "console", .prompt = iroha::TextLiteral{"> "}}
            .on_submit([&](std::string value) { submissions.push_back(std::move(value)); })
            .completion([](const std::string& value) { return std::vector<std::string>{value + " help"}; }),
        TextConsole{.node_id = "chat", .history = false, .multiline = true},
    }}}.create();
    auto entity = find_node(root, "console");
    auto* console = entity.get<TextConsole>();
    auto chat = find_node(root, "chat");
    int events = 0;
    root.listen<ConsoleSubmitted>([&](const iroha::Event<ConsoleSubmitted>& event) {
        check(event.receiver == root && (event.emitter == entity || event.emitter == chat),
            "Console submission did not propagate");
        ++events;
    });
    int refreshes = 0;
    root.listen<NodeChanged>([&](const iroha::Event<NodeChanged>&) { ++refreshes; });
    console->print(iroha::TextLiteral{"hello"});
    console->warn(iroha::TextLiteral{"warning"});
    console->error(iroha::TextLiteral{"error"});
    console->important(iroha::TextLiteral{"important"});
    console->note(iroha::TextLiteral{"note"});
    console->markdown(iroha::TextLiteral{"**bold**"});
    check(console->entries.size() == 6 && console->entries[1].style == ConsoleStyle::warning
        && console->entries[2].style == ConsoleStyle::error && console->entries[3].style == ConsoleStyle::important
        && console->entries[4].style == ConsoleStyle::note && console->entries[5].style == ConsoleStyle::markdown
        && refreshes == 6, "Console did not retain styled output or signal refreshes");
    console->submit("one");
    console->submit("one");
    console->submit("two");
    console->submit("one");
    console->submit("");
    present_node(entity, [&] { console->submit("feedback"); });
    check(events == 4 && submissions == std::vector<std::string>{"one", "one", "two", "one"}
        && console->input_history == std::vector<std::string>{"one", "two", "one"},
        "Console did not deduplicate consecutive history entries while preserving submissions");
    chat.get<TextConsole>()->submit("two\nlines");
    check(events == 5 && chat.get<TextConsole>()->input_history.empty(), "History-disabled console recorded input");
    check(console->complete("show") == std::vector<std::string>{"show help"}, "Completion failed");
    console->clear();
    check(console->entries.empty() && console->input_history.size() == 3 && refreshes == 7,
        "Console clear did not preserve history and signal refresh");
    root.destroy_tree();
}

void verify_box() {
    auto root = Node{Column{.children = {
        Box{.node_id = "box", .border_color = 0xFF123456, .border_width = 2,
            .border_radius = 8, .background_color = 0x80445566,
            .child = Slot{.node_id = "slot", .child = Button{.node_id = "button", .text = iroha::TextLiteral{"Click"}}}},
    }}}.create();
    const auto box = find_node(root, "box");
    const auto slot = find_node(box, "slot");
    const auto button = find_node(root, "button");
    check(box.component<iroha::WrapperOf>() && slot.component<iroha::WrapperOf>()
        && !box.get<iroha::Children>() && !slot.get<iroha::Children>()
        && box.children().front() == slot && slot.children().front() == button,
        "Box and Slot did not use the single-child hierarchy");
    check(box.get<Box>()->child()->entity() == slot && box.get<Box>()->border_color == 0xFF123456
        && box.get<Box>()->background_color == 0x80445566, "Box lost child or ARGB properties");
    int clicks = 0;
    root.listen<Clicked>([&](const iroha::Event<Clicked>& event) {
        check(event.emitter == button, "Wrong wrapped event emitter");
        ++clicks;
    });
    activate_node<Button>(button);
    check(clicks == 1, "Box did not propagate child events");
    root.destroy_tree();
    check(!box.is_alive() && !slot.is_alive() && !button.is_alive(), "Destroying Box tree retained descendants");
}

void verify_tabs() {
    const auto title = Composite<TestState>{.build = [](auto) -> Component {
        return SimpleText{.node_id = "header-label", .text = iroha::TextLiteral{"Custom"}};
    }};
    const auto tabs = Node{TabsContainer{.node_id = "tabs", .children = {
        Tab{.node_id = "first", .name = iroha::TextLiteral{"First"}, .child = SimpleText{.node_id = "first-content", .text = iroha::TextLiteral{"One"}}},
        Tab{.node_id = "second", .name = iroha::TextLiteral{"Fallback"}, .title = title(),
            .child = SimpleText{.node_id = "second-content", .text = iroha::TextLiteral{"Two"}}},
    }}}.create();
    const auto first = find_node(tabs, "first");
    const auto second = find_node(tabs, "second");
    const auto header = second.get<TabTitle>()->entity;
    const auto header_label = find_node(header, "header-label");
    check(tabs.component<iroha::ParentOf>() && tabs.children().size() == 2
        && first.component<iroha::WrapperOf>() && second.component<iroha::WrapperOf>()
        && first.children().size() == 1 && second.children().size() == 1, "Tabs did not realize the intended hierarchy");
    check(first.get<Name>()->value.source() == "First" && !first.get<TabTitle>() && second.get<Name>()->value.source() == "Fallback"
        && header_label && tab_title_entity(second) == header, "Tab title or fallback Name was not materialized");
    int events = 0;
    tabs.listen<TabSelected>([&](const iroha::Event<TabSelected>& event) {
        check(event.data->index == 1 && event.data->tab == second && tabs.get<TabsContainer>()->selected == 1,
            "Tab selection event did not describe committed state");
        ++events;
    });
    check(select_tab(tabs, 1) && !select_tab(tabs, 1) && !select_tab(tabs, 2) && events == 1,
        "Invalid or repeated tab selection changed state");
    int changes = 0;
    tabs.listen<NodeChanged>([&](const iroha::Event<NodeChanged>&) { ++changes; });
    header_label.update<SimpleText>([](SimpleText& text) { text.set_text(iroha::TextLiteral{"Updated"}); });
    second.set(Name{iroha::TextLiteral{"Renamed"}});
    check(changes >= 2 && second.get<Name>()->value.source() == "Renamed", "Header updates did not invalidate the tabs");
    tabs.destroy_tree();
    check(!header.is_alive() && !header_label.is_alive(), "Owned tab title tree survived destruction");
}

void verify_dialog_lifetime() {
    const auto dialog = Dialog::popup(iroha::TextLiteral{"Notice"}, SimpleText{});
    const auto child = dialog.children().front();
    bool closed = false;
    dialog.listen<DialogClosed>([&](const iroha::Event<DialogClosed>& event) {
        closed = event.emitter == dialog && dialog.is_alive() && child.is_alive();
    });
    dialog.get<Dialog>()->hide();
    check(!closed && dialog.is_alive(), "Hiding a one-shot dialog dismissed it");
    dialog.get<Dialog>()->close();
    check(closed && !dialog.is_alive() && !child.is_alive(),
        "DialogClosed did not precede one-shot subtree destruction");
}

void verify_navigation_slot() {
    const auto history = iroha::Entity::create();
    const auto item = iroha::Entity::create();
    (void)iroha::History::attach(history);
    iroha::push_history(history, {"home"});
    const auto mapped = Component{NavigationSlot{.history = history, .routes = {
        {"home", SimpleText{.node_id = "home"}}, {"details", SimpleText{.node_id = "details"}}
    }}}.create();
    const auto dynamic = Component{NavigationSlot{.history = history,
        .resolve = [](const iroha::HistoryEntry& entry) -> std::optional<Component> {
            if (entry.entity) return SimpleText{.node_id = "item", .text = iroha::TextLiteral{std::to_string(entry.entity.value())}};
            return std::nullopt;
        }}}.create();
    const auto initial = find_node(mapped, "home");
    check(initial && !find_node(dynamic, "item"), "Navigation did not mount initial history");
    iroha::push_history(history, {"details", item});
    const auto details = find_node(mapped, "details");
    const auto item_node = find_node(dynamic, "item");
    check(details && item_node && !initial.is_alive(), "Navigation did not replace previous subtree");
    check(item_node.get<SimpleText>()->text.source() == std::to_string(item.value()), "Resolver lost entity binding");
    iroha::push_history(history, {"details", item});
    check(find_node(mapped, "details") == details, "Identical current route remounted");
    iroha::replace_history(history, {"unknown"});
    check(!details.is_alive() && !item_node.is_alive(), "Unknown route retained previous subtree");
    iroha::pop_history(history);
    check(find_node(mapped, "details") && find_node(dynamic, "item"), "Pop did not restore route");
    iroha::pop_history(history);
    iroha::pop_history(history);
    check(!find_node(mapped, "home") && !find_node(dynamic, "item"), "Empty history retained a route");
    mapped.destroy_tree();
    dynamic.destroy_tree();
    check(history.get<iroha::Observers>()->entries.empty(), "Navigation retained history observers after unmount");
    iroha::push_history(history, {"home"});
    history.destroy();
    item.destroy();
}

void verify_layout_sizing() {
    auto root = Node{Column{.children = {
        SimpleText{.node_id = "shrink", .text = iroha::TextLiteral{"A"}}.shrink(),
        SimpleText{.node_id = "grow", .text = iroha::TextLiteral{"B"}}.grow(),
        SimpleText{.node_id = "fixed", .text = iroha::TextLiteral{"C"}}.fixed(120.f),
        SimpleText{.node_id = "weight", .text = iroha::TextLiteral{"D"}}.grow(2.f),
    }}}.create();
    const auto expect = [&](std::string_view id, SizingMode mode, float value) {
        const auto* sizing = find_node(root, id).get<LayoutSizing>();
        check(sizing && sizing->mode == mode && sizing->value == value,
            "LayoutSizing payload missing or incorrect after fluent sizing helper");
    };
    expect("shrink", SizingMode::min, 0.f);
    expect("grow", SizingMode::max, 0.f);
    expect("fixed", SizingMode::dp, 120.f);
    expect("weight", SizingMode::weight, 2.f);
    int refreshes = 0;
    root.listen<NodeChanged>([&](const iroha::Event<NodeChanged>&) { ++refreshes; });
    auto fixed = find_node(root, "fixed");
    iroha::set<LayoutSizing>(fixed, LayoutSizing{.mode = SizingMode::min});
    check(fixed.get<LayoutSizing>()->mode == SizingMode::min && refreshes == 1,
        "Updating the LayoutSizing payload did not signal a layout refresh");
    root.destroy_tree();
}

void verify_node_presentation() {
    auto root = Node{Column{.children = {
        SimpleText{.node_id = "hidden", .visible = false, .text = iroha::TextLiteral{"Hidden"}},
        Button{.node_id = "default", .text = iroha::TextLiteral{"Visible"}},
    }}}.create();
    auto hidden = find_node(root, "hidden");
    auto visible = find_node(root, "default");
    check(hidden.get<NodePresentation>() && !hidden.get<NodePresentation>()->visible,
        "Hidden node did not materialize a NodePresentation payload");
    check(!visible.get<NodePresentation>(),
        "Visible node without .visible should omit the NodePresentation payload");
    int refreshes = 0;
    root.listen<NodeChanged>([&](const iroha::Event<NodeChanged>&) { ++refreshes; });
    auto* shown = visible.get<Button>();
    shown->show();
    check(!visible.get<NodePresentation>() && refreshes == 0,
        "show() created a NodePresentation payload or refreshed when absent");
    shown->hide();
    check(visible.get<NodePresentation>() && !visible.get<NodePresentation>()->visible && refreshes == 1,
        "hide() did not add a hidden NodePresentation payload or signal a refresh");
    shown->hide();
    check(refreshes == 1, "Repeated hide() signaled another refresh");
    shown->show();
    check(visible.get<NodePresentation>()->visible && refreshes == 2,
        "show() did not make an existing NodePresentation payload visible");
    auto* hidden_node = hidden.get<SimpleText>();
    hidden_node->show();
    check(hidden.get<NodePresentation>()->visible && refreshes == 3,
        "show() did not update an existing hidden payload");
    hidden_node->hide();
    check(!hidden.get<NodePresentation>()->visible && refreshes == 4,
        "hide() did not update an existing visible payload");
    iroha::set<NodePresentation>(hidden, NodePresentation{.visible = false});
    check(refreshes == 4, "Equal NodePresentation replacement signaled a refresh");
    root.destroy_tree();

    auto recipe_hidden = Node{SimpleText{.node_id = "recipe-hidden", .text = iroha::TextLiteral{"Hidden"}}.hide()}.create();
    check(recipe_hidden.get<NodePresentation>() && !recipe_hidden.get<NodePresentation>()->visible,
        "Recipe hide() did not materialize a hidden NodePresentation payload");
    auto recipe_visible = Node{SimpleText{.text = iroha::TextLiteral{"Visible"}}.show()}.create();
    check(!recipe_visible.get<NodePresentation>(),
        "Recipe show() created a NodePresentation payload when absent");
    auto recipe_restored = Node{SimpleText{.text = iroha::TextLiteral{"Restored"}}.hide().show()}.create();
    check(recipe_restored.get<NodePresentation>() && recipe_restored.get<NodePresentation>()->visible,
        "Recipe show() did not restore an existing visibility setting");
    recipe_hidden.destroy_tree();
    recipe_visible.destroy_tree();
    recipe_restored.destroy_tree();
}

}

int main() {
    try {
        verify_shared_state();
        verify_projected_state();
        verify_initial_slot_child();
        verify_entity_nodes();
        verify_slot_unmount_during_delivery();
        verify_interaction_events();
        verify_node_ids();
        verify_rich_text();
        verify_text_console();
        verify_box();
        verify_tabs();
        verify_navigation_slot();
        verify_dialog_lifetime();
        verify_layout_sizing();
        verify_node_presentation();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
