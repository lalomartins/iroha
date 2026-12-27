module;

// Some compilers need these headers visible when instantiating imported templates.
#include <any>
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

export module clockwork.ui.gallery;

import clockwork.ui;
import clockwork.ui.demo.counter;

export namespace clockwork::ui::gallery {
struct GalleryState {
    float progress = 0.5f;
    bool toggle = true;
    int links_clicked = 0;
    std::string markdown =
        "# Journal\n\n"
        "Write **Markdown** here and the preview updates live.\n\n"
        "| Item | Quantity |\n"
        "| --- | ---: |\n"
        "| Rope | 2 |\n"
        "| Lamp oil | 1 |\n\n"
        "- Explore the old road\n"
        "- Ask about the [ferry schedule](https://example.com/ferry)\n";

    bool operator==(const GalleryState&) const = default;
};

using ProgressM = StateMember<&GalleryState::progress>;
using ToggleM = StateMember<&GalleryState::toggle>;
using LinksClickedM = StateMember<&GalleryState::links_clicked>;
using MarkdownM = StateMember<&GalleryState::markdown>;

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

        const iroha::Entity gallery = context.entity();
        gallery.listen<Clicked>([gallery](const iroha::Event<Clicked>& event) {
            if (event.emitter == find_node(gallery, "demo-button")) {
                if (auto* console = find_node(gallery, "console").get<TextConsole>()) {
                    console->print("Button clicked!");
                }
            }
        });
        gallery.listen<LinkClicked>([gallery, context](const iroha::Event<LinkClicked>& event) {
            if (event.emitter == find_node(gallery, "rich-text")) {
                context.update([](GalleryState& current) {
                    ++current.links_clicked;
                });
            }
        });

        auto console = TextConsole{
            .node_id = "console",
            .prompt = "> ",
            .placeholder = "Type a message or use the controls",
            .history = true,
            .multiline = false,
        }.on_submit([context](std::string text) {
            const iroha::Entity entity = find_node(context.entity(), "console");
            if (auto* target = entity.get<TextConsole>()) {
                target->note(std::move(text));
            }
        }).watch(WholeState<GalleryState>{}, [](TextConsole& target, const StateUpdate<GalleryState>& state) {
            if (!state.previous) return;
            if (state.previous->progress != state.current->progress) {
                char value[32];
                std::snprintf(value, sizeof(value), "%.3g", state.current->progress);
                target.print(std::string{"Set progress to "} + value);
            }
            if (state.previous->toggle != state.current->toggle) {
                target.print(state.current->toggle ? "Set toggle to true" : "Set toggle to false");
            }
        });
        console.print("Gallery console ready.");

        return TabsContainer{.children = {Tab{.name = "Common controls", .child = Column{.children = {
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
                Text{.text = "Box"},
                Box{
                    .node_id = "box-demo",
                    .border_color = 0xFF60A5FA,
                    .border_width = 2,
                    .border_radius = 10,
                    .background_color = 0x303B82F6,
                    .child = Text{.text = "Rounded Box"},
                },
            }},
            Row{.children = {
                Text{.text = "Button"},
                Button{
                    .node_id = "demo-button",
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
                        Toggle{}.bind_two_way(ToggleM{}, context),
                    }},
                    Row{.children = {
                        Text{.text = "Checkbox"},
                        Checkbox{}.bind_two_way(ToggleM{}, context),
                    }},
                    RadioGroup<int>{
                        .value = 1,
                        .children = {
                            Row{.children = {
                                Text{.text = "Radio"},
                                Radio<int>{.value = 1, .text = "On"},
                                Radio<int>{.value = 0, .text = "Off"},
                                Radio<int>{.value = -1, .text = "Maybe"},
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
                ProgressBar{}.bind(ProgressM{}),
            }},
            Row{.children = {
                Text{.text = "Slider"},
                Slider{}.bind_two_way(ProgressM{}, context),
            }},
            Row{.children = {
                Text{.text = "Input"},
                Column{.children = {
                    Input<>{.value = "Text input."},
                    Input<int>{.value = 5, .min = 0, .max = 10},
                    Input<float>{.value = 0.5f, .min = 0.0f, .max = 1.0f},
                    Input<>{.value = "Longer text.\n\nThis is a multi-line input.\n\nIt should wrap and scroll.", .lines = 5},
                }},
            }},
        }}}, Tab{.name = "Console", .child = console},
        Tab{.node_id = "rich-text-tab", .name = "Rich Text", .child = Column{.children = {
            Row{.children = {
                Text{.text = "RichText"},
                RichText{.node_id = "rich-text"}.watch(MarkdownM{}, [](RichTextContent& content, const std::string& source) {
                    content.markdown_source = source;
                }),
            }},
            Row{.children = {
                Text{.text = "Markdown source"},
                Input<>{.node_id = "rich-text-source", .lines = 10}.bind_two_way(MarkdownM{}, context),
            }},
            Row{.children = {
                Text{.node_id = "links-clicked"}.watch(LinksClickedM{}, [](Text& target, int count) {
                    target.set_text("Links clicked " + std::to_string(count) + " times");
                }),
            }},
        }}},
        Tab{.node_id = "event-handling-tab", .name = "Event Handling", .child = Column{.children = {
            demo::CounterDemo(),
        }}}}};
    }
};
}
