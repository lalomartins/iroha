module;

// Some compilers need these headers visible when instantiating imported templates.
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

const auto CounterDemo = Composite<CounterState>{
    .node_id = "counter",
    .build = [](auto context) -> Node {
        return Sequence{.node_id = "counter-controls", .children = {
            SimpleText{.node_id = "count-label"}
            .watch(
                Count{},
                [](SimpleText& target, int count) {
                    target.set_text(iroha::Text::catalog("clockwork.counter.clicks")(iroha::arg("count", count))
                        .fallback("Button clicked {$count :number} times"));
                }),
            Button{
                .node_id = "increment",
                .text = iroha::Text::catalog("clockwork.counter.increment").fallback("Increment"),
                .on_click = [context] {
                    context.update([](CounterState& current) {
                        ++current.count;
                    });
                },
            },
            Slot{.node_id = "reset-slot"}
            .watch(
                Count{},
                [context](Slot& target, int count) {
                    if (count == 0) {
                        target.clear();
                    } else if (target.empty()) {
                        target.set_child(Button{
                            .node_id = "reset",
                            .text = iroha::TextLiteral{"Reset"},
                            .on_click = [context] {
                                context.emit(CounterState{});
                            },
                        });
                    }
                }),
        }};
    }
};
}
