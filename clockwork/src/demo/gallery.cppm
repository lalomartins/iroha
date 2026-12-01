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
struct GalleryState { bool operator==(const GalleryState&) const = default; };

Composite<GalleryState> Gallery() {
    const auto example_widgets = []() -> std::vector<Component> {
        return {
            Text{.text = "First component"},
            Text{.text = "Second component"},
            Text{.text = "Third component"},
        };
    };

    return {
        .build = [example_widgets](CompositeContext<GalleryState>) -> Component {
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
            }};
        },
    };
}
}
