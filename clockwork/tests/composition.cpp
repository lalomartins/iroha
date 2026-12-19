#include <any>
#include <deque>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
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
            Text{}.watch(WholeState<TestState>{}, [](Text& target, const StateUpdate<TestState>& update) {
                target.set_text(std::to_string(update.current->unrelated));
            }),
            Button{.on_click = [context] { context.update([](auto& state) { ++state.unrelated; }); }},
        }};
    },
};

template <typename T>
const Composite<T> projected_counter{
    .build = [](auto context) -> Component {
        return Row{.children = {
            Text{}.watch(WholeState<T>{}, [](Text& target, const StateUpdate<T>& update) {
                target.set_text(std::to_string(update.current->count));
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
    return mount.root.get_if<Row>()->children[0].get_if<Text>()->text;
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
    auto text = Text{}.watch(Count{}, [](Text& target, int count) {
        target.set_text(std::to_string(count));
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
    check(first_child->get_if<Text>()->text == "7", "slot delivers initial state to its child");

    source->update([](auto& value) { value.unrelated = 8; });
    check(first_child == first->root.get_if<Slot>()->child() && first_child->get_if<Text>()->text == "8",
          "slot keeps its initial child mounted through state updates");
    check(second_child->get_if<Text>()->text == "7", "other slot mounts stay independent");

    auto changed = slot;
    changed.clear();
    check(changed.empty(), "initial slot child can be cleared");
    changed.set_child(Text{.text = "replacement"});
    check(changed.child()->get_if<Text>()->text == "replacement", "slot accepts a replacement");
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
                Text{}.watch(game, Score{}, [](Text& text, int value) {
                    text.set_text(std::to_string(value));
                }),
                Input<int>{}.bind_two_way(game, Score{}),
                Text{}.watch(Count{}, [](Text& text, int value) {
                    text.set_text(std::to_string(value));
                }),
                Slot{.child = Button{.text = "Initial"}}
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
    check(iroha::find_component<Widget<Text>>(label) && iroha::get<Text>(label)->text == "10"
        && iroha::get<Text>(own_label)->text == "7", "Initial external and local watches did not run");
    check(iroha::get<Input<int>>(input)->value == 10, "External binding did not read game state");
    change_widget<Input<int>>(input, 12);
    check(iroha::get<GameState>(game)->score == 12 && iroha::get<Text>(label)->text == "12",
          "External binding did not write the actual game entity");
    present_widget(input, [&] { change_widget<Input<int>>(input, 99); });
    check(iroha::get<GameState>(game)->score == 12, "Presentation feedback was not blocked");
    iroha::update<TestState>(entity, [](auto& value) { value.unrelated = 13; });
    check(iroha::get<Text>(own_label)->text == "13" && iroha::get<Text>(label)->text == "12",
          "Local state and external state were mixed");

    auto original = iroha::get<iroha::Children>(slot)->entities.front();
    iroha::get<Slot>(slot)->set_child(Text{.text = "Replacement"});
    auto replacement = iroha::get<iroha::Children>(slot)->entities.front();
    check(!iroha::is_alive(original) && iroha::get<Text>(replacement)->text == "Replacement",
          "Replacing a Slot did not replace the real subtree");
    iroha::get<Slot>(slot)->clear();
    check(!iroha::is_alive(replacement) && iroha::get<iroha::Children>(slot)->entities.empty(),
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
            return Slot{.child = Text{}.watch(Count{}, [](Text& text, int value) {
                text.set_text(std::to_string(value));
            })}.watch(Count{}, [](Slot& slot, int value) {
                if (value == 0) slot.clear();
            });
        }
    };
    auto mount = screen().mount();
    const auto slot = mount->root.entity();
    auto child = iroha::get<iroha::Children>(slot)->entities.front();
    iroha::update<TestState>(mount->entity, [](auto& value) { value.unrelated = 0; });
    check(!iroha::is_alive(child) && iroha::get<Slot>(slot)->empty(),
        "A removed child survived its source event");
    iroha::update<TestState>(mount->entity, [](auto& value) { value.unrelated = 2; });
}

}

int main() {
    try {
        verify_shared_state();
        verify_projected_state();
        verify_initial_slot_child();
        verify_entity_nodes();
        verify_slot_unmount_during_delivery();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
