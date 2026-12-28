module;

// Some compilers need these headers visible when instantiating imported templates.
#include <any>
#include <cstdio>
#include <format>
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
        const auto example_nodes = []() -> std::vector<Component> {
            return {
                SimpleText{.text = iroha::TextLiteral{"First component"}},
                SimpleText{.text = iroha::TextLiteral{"Second component"}},
                SimpleText{.text = iroha::TextLiteral{"Third component"}},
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
                    console->print(iroha::TextLiteral{"Button clicked!"});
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
            .prompt = iroha::TextLiteral{"> "},
            .placeholder = iroha::TextLiteral{"Type a message or use the controls"},
            .history = true,
            .multiline = false,
        }.on_submit([context](std::string text) {
            const iroha::Entity entity = find_node(context.entity(), "console");
            if (auto* target = entity.get<TextConsole>()) {
                target->note(iroha::TextLiteral{std::move(text)});
            }
        }).watch(WholeState<GalleryState>{}, [](TextConsole& target, const StateUpdate<GalleryState>& state) {
            if (!state.previous) return;
            if (state.previous->progress != state.current->progress) {
                char value[32];
                std::snprintf(value, sizeof(value), "%.3g", state.current->progress);
                target.print(iroha::TextLiteral{std::string{"Set progress to "} + value});
            }
            if (state.previous->toggle != state.current->toggle) {
                target.print(iroha::TextLiteral{state.current->toggle ? "Set toggle to true" : "Set toggle to false"});
            }
        });
        console.print(iroha::TextLiteral{"Gallery console ready."});

        return TabsContainer{.children = {Tab{.name = iroha::TextLiteral{"Common controls"}, .child = Table{
            .headers = {iroha::TextLiteral{"Control"}, iroha::TextLiteral{"Example"}},
            .children = {
                SimpleText{.text = iroha::TextLiteral{"Column"}}.shrink(),
                Column{.children = example_nodes()},
                SimpleText{.text = iroha::TextLiteral{"Row"}}.shrink(),
                Row{.children = example_nodes()},
                SimpleText{.text = iroha::TextLiteral{"Stack"}}.shrink(),
                Stack{.children = example_nodes()},
                SimpleText{.text = iroha::TextLiteral{"Box"}}.shrink(),
                Box{
                    .node_id = "box-demo",
                    .border_color = 0xFF60A5FA,
                    .border_width = 2,
                    .border_radius = 10,
                    .background_color = 0x303B82F6,
                    .child = SimpleText{.text = iroha::TextLiteral{"Rounded Box"}},
                },
                SimpleText{.text = iroha::TextLiteral{"Button"}}.shrink(),
                Button{
                    .node_id = "demo-button",
                    .text = iroha::TextLiteral{"Click me!"},
                    .on_click = [] { std::puts("Button clicked!"); },
                },
                SimpleText{.text = iroha::TextLiteral{"SimpleText"}}.shrink(),
                Column{.children = {
                    SimpleText{.text = iroha::TextLiteral{"This is a text component."}},
                    SimpleText{.text = iroha::TextLiteral{"This is another text component."}, .style = SimpleTextStyle::strong},
                    SimpleText{.text = iroha::TextLiteral{"This is yet another text component."}, .style = SimpleTextStyle::emphasized},
                    SimpleText{.text = iroha::TextLiteral{"This is a title text component."}, .style = SimpleTextStyle::title},
                    SimpleText{.text = iroha::TextLiteral{"This is a header1 text component."}, .style = SimpleTextStyle::header1},
                    SimpleText{.text = iroha::TextLiteral{"This is a header2 text component."}, .style = SimpleTextStyle::header2},
                    SimpleText{.text = iroha::TextLiteral{"This is a header3 text component."}, .style = SimpleTextStyle::header3},
                    SimpleText{.text = iroha::TextLiteral{"This is a caption text component."}, .style = SimpleTextStyle::caption},
                    SimpleText{.text = iroha::TextLiteral{"This is a fine print text component."}, .style = SimpleTextStyle::fineprint},
                }},
                SimpleText{.text = iroha::TextLiteral{"Boolean controls"}}.shrink(),
                Column{.children = {
                    Row{.children = {
                        SimpleText{.text = iroha::TextLiteral{"Toggle"}},
                        Toggle{}.bind_two_way(ToggleM{}, context),
                    }},
                    Row{.children = {
                        SimpleText{.text = iroha::TextLiteral{"Checkbox"}},
                        Checkbox{}.bind_two_way(ToggleM{}, context),
                    }},
                    RadioGroup<int>{
                        .value = 1,
                        .children = {
                            Row{.children = {
                                SimpleText{.text = iroha::TextLiteral{"Radio"}},
                                Radio<int>{.value = 1, .text = iroha::TextLiteral{"On"}},
                                Radio<int>{.value = 0, .text = iroha::TextLiteral{"Off"}},
                                Radio<int>{.value = -1, .text = iroha::TextLiteral{"Maybe"}},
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
                SimpleText{.text = iroha::TextLiteral{"Progress"}}.shrink(),
                ProgressBar{}.bind(ProgressM{}),
                SimpleText{.text = iroha::TextLiteral{"Slider"}}.shrink(),
                Slider{}.bind_two_way(ProgressM{}, context),
                SimpleText{.text = iroha::TextLiteral{"Input"}}.shrink(),
                Column{.children = {
                    Input<>{.value = "Text input."},
                    Input<int>{.value = 5, .min = 0, .max = 10},
                    Input<float>{.value = 0.5f, .min = 0.0f, .max = 1.0f},
                    Input<>{.value = "Longer text.\n\nThis is a multi-line input.\n\nIt should wrap and scroll.", .lines = 5},
                }},
            },
        }},
        Tab{.name = iroha::TextLiteral{"Console"}, .child = console},
        Tab{.node_id = "rich-text-tab", .name = iroha::TextLiteral{"Rich Text"}, .child = Column{.children = {
            Row{.children = {
                SimpleText{.text = iroha::TextLiteral{"RichText"}}.shrink(),
                RichText{.node_id = "rich-text"}.watch(MarkdownM{}, [](RichTextContent& content, const std::string& source) {
                    content.markdown_source = iroha::TextLiteral{source};
                }),
            }},
            Row{.children = {
                SimpleText{.text = iroha::TextLiteral{"Markdown source"}}.shrink(),
                Input<>{.node_id = "rich-text-source", .lines = 10}.bind_two_way(MarkdownM{}, context),
            }},
            SimpleText{.node_id = "links-clicked"}.watch(LinksClickedM{}, [](SimpleText& target, int count) {
                target.set_text(iroha::TextLiteral{std::format("Links clicked {} times", count)});
            }).shrink(),
        }}},
        Tab{.node_id = "event-handling-tab", .name = iroha::TextLiteral{"Event Handling"}, .child = Column{.children = {
            demo::CounterDemo(),
        }}}}};
    }
};
}
