#include <any>
#include <deque>
#include <functional>
#include <iostream>
#include <memory>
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

}

int main() {
    try {
        verify_shared_state();
        verify_projected_state();
        verify_initial_slot_child();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
