module;

// GCC 15 needs these headers visible when instantiating imported templates.
#include <any>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

export module clockwork.ui.demo.counter;

import clockwork.ui;

export namespace clockwork::ui::demo {
struct CounterState {
    int count = 0;

    bool operator==(const CounterState&) const = default;
};

using Count = StateMember<&CounterState::count>;

Composite<CounterState> CounterDemo() {
    return {
        .build = [](CompositeContext<CounterState> context) -> Component {
            Text label{};
            label.subscriptions.add(
                Count{},
                [](Text& target, int count) {
                    target.set_text(
                        "Button clicked " + std::to_string(count) + " times");
                });

            Button increment{
                .text = "Increment",
                .on_click = [context] {
                    context.update([](const CounterState& current) {
                        return CounterState{.count = current.count + 1};
                    });
                },
            };

            Slot reset_slot{};
            reset_slot.subscriptions.add(
                Count{},
                [context](Slot& target, int count) {
                    if (count == 0) {
                        target.clear();
                    } else if (target.empty()) {
                        target.set_child(Button{
                            .text = "Reset",
                            .on_click = [context] {
                                context.emit(CounterState{});
                            },
                        });
                    }
                });

            return Sequence{.children = {
                std::move(label),
                std::move(increment),
                std::move(reset_slot),
            }};
        },
    };
}
}
