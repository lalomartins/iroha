module;

// GCC 15 needs these headers visible when instantiating imported templates.
#include <any>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

export module clockwork.ui.gallery;

import clockwork.ui;

export namespace clockwork::ui::gallery {
struct GalleryState {
    float progress = 0.5f;
    bool toggle = true;

    bool operator==(const GalleryState&) const = default;
};

using ProgressM = StateMember<&GalleryState::progress>;
using ToggleM = StateMember<&GalleryState::toggle>;

const auto Gallery = Composite<GalleryState>{
    .build = [](auto context) -> Component {
        const auto example_widgets = []() -> std::vector<Component> {
            return {
                Text{.text = "First component"},
                Text{.text = "Second component"},
                Text{.text = "Third component"},
            };
        };
        const auto set_toggle = [context](bool value) {
            context.update([value](GalleryState& current) {
                current.toggle = value;
            });
        };

        return Column{.children = {
            Row{.children = {
                Text{.text = "Column"},
                Column{.children = example_widgets()},
            }},
            Row{.children = {
                Text{.text = "Row"},
                Row{.children = example_widgets()},
            }},
            Row{.children = {
                Text{.text = "Stack"},
                Stack{.children = example_widgets()},
            }},
            Row{.children = {
                Text{.text = "Button"},
                Button{
                    .text = "Click me!",
                    .on_click = [] { std::puts("Button clicked!"); },
                },
            }},
            Row{.children = {
                Text{.text = "Text"},
                Column{.children = {
                    Text{.text = "This is a text component."},
                    Text{.text = "This is another text component.", .style = SimpleTextStyle::strong},
                    Text{.text = "This is yet another text component.", .style = SimpleTextStyle::emphasized},
                    Text{.text = "This is a title text component.", .style = SimpleTextStyle::title},
                    Text{.text = "This is a header1 text component.", .style = SimpleTextStyle::header1},
                    Text{.text = "This is a header2 text component.", .style = SimpleTextStyle::header2},
                    Text{.text = "This is a header3 text component.", .style = SimpleTextStyle::header3},
                    Text{.text = "This is a caption text component.", .style = SimpleTextStyle::caption},
                    Text{.text = "This is a fine print text component.", .style = SimpleTextStyle::fineprint},
                }},
            }},
            Row{.children = {
                Text{.text = "Boolean controls"},
                Column{.children = {
                    Row{.children = {
                        Text{.text = "Toggle"},
                        Toggle{.on_change = set_toggle}.watch(
                            ToggleM{}, [](Toggle& target, bool value) { target.set(value); }),
                    }},
                    Row{.children = {
                        Text{.text = "Checkbox"},
                        Checkbox{.on_change = set_toggle}.watch(
                            ToggleM{}, [](Checkbox& target, bool value) { target.set(value); }),
                    }},
                    RadioGroup<int>{
                        .value = 1,
                        .children = {
                            Row{.children = {
                                Text{.text = "Radio"},
                                Radio{.value = 1, .text = "On"},
                                Radio{.value = 0, .text = "Off"},
                                Radio{.value = -1, .text = "Maybe"},
                            }},
                        },
                        .on_change = [set_toggle](int value) {
                            if (value == 0 || value == 1) {
                                set_toggle(value == 1);
                            }
                        },
                    }.watch(ToggleM{}, [](RadioGroup<int>& target, bool value) {
                        target.set(value ? 1 : 0);
                    }),
                }},
            }},
            Row{.children = {
                Text{.text = "Progress"},
                ProgressBar{}.watch(
                    ProgressM{}, [](ProgressBar& target, float value) { target.set(value); }),
            }},
            Row{.children = {
                Text{.text = "Slider"},
                Slider{.on_change = [context](float value) {
                    context.update([value](GalleryState& current) {
                        current.progress = value;
                    });
                }}.watch(ProgressM{}, [](Slider& target, float value) { target.set(value); }),
            }},
        }};
    }
};
}
