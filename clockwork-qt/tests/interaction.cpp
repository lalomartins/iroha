#include <any>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include <QApplication>
#include <QDialog>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSlider>
#include <QTabBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTextTable>
#include <QUrl>
#include <QWidget>

import clockwork.ui;
import clockwork.ui.gallery;
import clockwork.qt;

namespace {

using namespace clockwork::ui;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void verify_dialogs() {
    QWidget window;
    clockwork::qt::Host host(window);
    const auto dialog = Node{Dialog{.title = iroha::TextLiteral{"Reusable"},
        .child = SimpleText{.text = iroha::TextLiteral{"Body"}}}}.create();
    const auto child = dialog.children().front();
    int closes = 0;
    dialog.listen<DialogClosed>([&](const iroha::Event<DialogClosed>&) { ++closes; });
    dialog.get<Dialog>()->show();
    QDialog* native = nullptr;
    for (auto* candidate : QApplication::topLevelWidgets()) {
        if (candidate->windowTitle() == "Reusable") native = qobject_cast<QDialog*>(candidate);
    }
    check(native && native->isVisible() && !native->isModal() && native->findChild<QLabel*>(),
        "Reusable dialog did not show its content");
    dialog.get<Dialog>()->hide();
    check(!native->isVisible() && closes == 0, "Hiding a dialog dismissed it");
    dialog.get<Dialog>()->show();
    native->close();
    check(closes == 1 && dialog.is_alive() && child.is_alive(), "Native close did not preserve reusable dialog");
    dialog.destroy_tree();

    const auto modal = Dialog::modal(iroha::TextLiteral{"One shot"}, SimpleText{});
    const auto modal_child = modal.children().front();
    bool notified = false;
    modal.listen<DialogClosed>([&](const iroha::Event<DialogClosed>& event) {
        notified = event.emitter == modal && modal.is_alive();
    });
    native = nullptr;
    for (auto* candidate : QApplication::topLevelWidgets()) {
        if (candidate->windowTitle() == "One shot") native = qobject_cast<QDialog*>(candidate);
    }
    check(native && native->isModal() && native->isVisible(), "Modal factory did not show a modal popup");
    native->reject();
    check(notified && !modal.is_alive() && !modal_child.is_alive(), "One-shot dismissal did not destroy its subtree");
}

void verify_native_interactions() {
    auto root = Node{Row{.children = {
        Button{.text = iroha::TextLiteral{"Action"}},
        Slider{.value = 0.25f}
    }}}.create();
    auto children = iroha::get<iroha::Children>(root)->entities;
    auto button = children[0];
    auto slider = children[1];
    int clicks = 0;
    int changes = 0;
    float proposed = 0.0f;

    iroha::listen<Clicked>(root, [&](const iroha::Event<Clicked>& event) {
        check(event.emitter == button && event.receiver == root, "Wrong native click route");
        ++clicks;
    });
    iroha::listen<InputChanged<float>>(root, [&](const iroha::Event<InputChanged<float>>& event) {
        check(event.emitter == slider && event.receiver == root, "Wrong native slider route");
        proposed = event.data->value;
        ++changes;
    });

    {
        QWidget window;
        clockwork::qt::Host host(window);
        host.set_root(root);
        auto* native_button = window.findChild<QPushButton*>();
        auto* native_slider = window.findChild<QSlider*>();
        check(native_button && native_slider, "Native controls missing");

        native_button->click();
        check(clicks == 1, "Native button without DSL callback did not emit");

        native_slider->setValue(750);
        check(changes == 1 && proposed == 0.75f && native_slider->value() == 250,
              "Unhandled slider input did not emit and restore its controlled value");

        iroha::listen<InputChanged<float>>(root, [slider](const iroha::Event<InputChanged<float>>& event) {
            iroha::update<Slider>(slider, [value = event.data->value](Slider& state) { state.set(value); });
        });
        native_slider->setValue(500);
        check(changes == 2 && proposed == 0.5f && native_slider->value() == 500,
              "Native input listener did not update the slider or caused feedback");
    }

    iroha::destroy_tree(root);
}

void verify_input_events() {
    auto root = Node{Column{.children = {
        SimpleText{.node_id = "label", .text = iroha::TextLiteral{"Label"}},
        Input<>{.node_id = "input"},
        Column{.node_id = "hidden", .visible = false, .children = {SimpleText{.text = iroha::TextLiteral{"Hidden"}}}},
    }}}.create();
    const auto label = find_node(root, "label");
    const auto input = find_node(root, "input");
    std::vector<iroha::Event<InputEvent>> events;
    root.listen<InputEvent>([&](const iroha::Event<InputEvent>& event) { events.push_back(event); });
    {
        QWidget window;
        clockwork::qt::Host host(window);
        host.set_root(root);
        window.resize(420, 250);
        window.show();
        QApplication::processEvents();
        auto* native_label = window.findChild<QLabel*>();
        auto* editor = window.findChild<QLineEdit*>();
        check(native_label && editor, "Missing input test controls");
        const QPointF local{4, 8};
        const auto global = native_label->mapToGlobal(local);
        const auto position = window.mapFromGlobal(global);
        QMouseEvent press_event(QEvent::MouseButtonPress, local, global, Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
        QApplication::sendEvent(native_label, &press_event);
        check(events.size() == 1 && events.back().emitter == label && events.back().receiver == root,
            "Pointer event was duplicated or routed to the wrong node");
        const auto& pointer = *events.back().data;
        check(pointer.device_type == InputDeviceType::pointer && pointer.action == InputAction::on
            && pointer.x == position.x() && pointer.y == position.y() && pointer.z == 0
            && pointer.button == static_cast<std::uint32_t>(PointerButton::left)
            && pointer.buttons == static_cast<std::uint32_t>(PointerButton::left)
            && pointer.modifiers == static_cast<std::uint32_t>(KeyboardModifier::shift), "Wrong pointer data");
        QMouseEvent release_event(QEvent::MouseButtonRelease, local, global, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(native_label, &release_event);
        check(events.size() == 2 && events.back().data->action == InputAction::off
            && events.back().data->buttons == 0 && events.back().data->button == static_cast<std::uint32_t>(PointerButton::left),
            "Pointer release lost the changed button");
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_QuoteLeft, Qt::NoModifier, 41, 0, 0, "`");
        QApplication::sendEvent(editor, &release);
        check(events.size() == 3 && events.back().emitter == input && events.back().data->text_input
            && events.back().data->device_type == InputDeviceType::keyboard && events.back().data->action == InputAction::off
            && events.back().data->keysym == "`" && events.back().data->keycode == 41, "Wrong keyboard data or duplicate event");
        QKeyEvent repeated(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, "a", true);
        QApplication::sendEvent(editor, &repeated);
        check(events.size() == 4 && events.back().data->action == InputAction::on && events.back().data->repeat,
            "Keyboard repeat event lost its action or repeat flag");
        label.listen<InputEvent>([](const iroha::Event<InputEvent>& event) { event.stop_propagation(); });
        QMouseEvent move_event(QEvent::MouseMove, local, global, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(native_label, &move_event);
        check(events.size() == 4, "Native input propagation was not stopped");
        const auto hidden = find_node(root, "hidden");
        auto labels = window.findChildren<QLabel*>();
        auto* hidden_label = labels.back();
        check(hidden_label->text() == "Hidden" && !hidden_label->isVisible(), "Hidden sequence was shown");
        hidden.get<Column>()->show();
        QApplication::processEvents();
        check(hidden_label->isVisible(), "NodePresentation did not make the node visible");
    }
    root.destroy_tree();
}

void verify_node_presentation() {
    auto root = Node{Column{.children = {
        SimpleText{.node_id = "hidden-text", .visible = false, .text = iroha::TextLiteral{"Hidden text"}},
        Button{.node_id = "hidden-button", .visible = false, .text = iroha::TextLiteral{"Hidden button"}},
        SimpleText{.node_id = "default-text", .text = iroha::TextLiteral{"Default visible"}},
    }}}.create();
    {
        QWidget window;
        clockwork::qt::Host host(window);
        host.set_root(root);
        window.resize(320, 180);
        window.show();
        QApplication::processEvents();
        QLabel* hidden_label = nullptr;
        QLabel* default_label = nullptr;
        for (auto* label : window.findChildren<QLabel*>()) {
            if (label->text() == QStringLiteral("Hidden text")) hidden_label = label;
            if (label->text() == QStringLiteral("Default visible")) default_label = label;
        }
        auto* hidden_button = window.findChild<QPushButton*>();
        check(hidden_label && hidden_button && default_label, "Node presentation test widgets missing");
        check(!hidden_label->isVisible() && !hidden_button->isVisible() && default_label->isVisible(),
            "NodePresentation did not hide arbitrary nodes or default to visible");
        const auto hidden_text = find_node(root, "hidden-text");
        hidden_text.get<SimpleText>()->show();
        QApplication::processEvents();
        check(hidden_label->isVisible(), "SimpleText node did not become visible on show()");
        hidden_text.get<SimpleText>()->hide();
        QApplication::processEvents();
        check(!hidden_label->isVisible(), "SimpleText node did not become hidden on hide()");
        const auto hidden_button_entity = find_node(root, "hidden-button");
        hidden_button_entity.get<Button>()->show();
        QApplication::processEvents();
        check(hidden_button->isVisible(), "Button node did not become visible on show()");
        const auto default_entity = find_node(root, "default-text");
        default_entity.get<SimpleText>()->show();
        QApplication::processEvents();
        check(default_label->isVisible() && !default_entity.get<NodePresentation>(),
            "show() on an absent payload changed visibility or created a payload");
        default_entity.get<SimpleText>()->hide();
        QApplication::processEvents();
        check(!default_label->isVisible() && default_entity.get<NodePresentation>()
            && !default_entity.get<NodePresentation>()->visible,
            "hide() did not add a hidden payload");
        default_entity.get<SimpleText>()->show();
        QApplication::processEvents();
        check(default_label->isVisible() && default_entity.get<NodePresentation>()->visible,
            "show() did not restore visibility");
    }
    root.destroy_tree();
}

void press(QWidget& widget, int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    QKeyEvent event(QEvent::KeyPress, key, modifiers);
    QApplication::sendEvent(&widget, &event);
}

void verify_native_console() {
    std::vector<std::string> submitted;
    auto entity = Node{TextConsole{.prompt = iroha::TextLiteral{"> "}, .placeholder = iroha::TextLiteral{"Command"}}
        .on_submit([&](std::string value) { submitted.push_back(std::move(value)); })
        .completion([](const std::string& value) {
            return std::vector<std::string>{value + " one", value + " two"};
        })}.create();
    auto* console = entity.get<TextConsole>();
    std::vector<std::string> links;
    entity.listen<LinkClicked>([&](const iroha::Event<LinkClicked>& event) {
        check(event.emitter == entity, "Wrong console link emitter");
        links.push_back(event.data->url);
    });
    console->print(iroha::TextLiteral{"<b>literal</b>"});
    console->markdown(iroha::TextLiteral{"**bold**"});
    {
        QWidget window;
        clockwork::qt::Host host(window);
        host.set_root(entity);
        window.resize(450, 260);
        window.show();
        QApplication::processEvents();
        auto* output = window.findChild<QTextBrowser*>();
        auto* editor = window.findChild<QLineEdit*>();
        check(output && editor, "Native console controls missing");
        check(output->toPlainText().contains("<b>literal</b>") && output->toPlainText().contains("bold")
            && !output->toPlainText().contains("**bold**"), "Console did not distinguish plain and Markdown output");
        auto bold = output->document()->find("bold");
        check(!bold.isNull() && bold.charFormat().fontWeight() >= QFont::Bold, "Markdown formatting was lost");
        console->markdown(iroha::TextLiteral{"[Docs](https://example.com/docs)"});
        output->anchorClicked(QUrl("https://example.com/docs"));
        check(links == std::vector<std::string>{"https://example.com/docs"},
            "Console Markdown link did not emit LinkClicked");
        console->warn(iroha::TextLiteral{"warning"});
        console->error(iroha::TextLiteral{"error"});
        console->note(iroha::TextLiteral{"note"});
        check(output->toPlainText().contains("warning\nerror\nnote"), "Appended output not rendered");
        check(output->document()->find("warning").charFormat().foreground() !=
            output->document()->find("error").charFormat().foreground(), "Console warning and error styles were lost");
        editor->setText("first");
        press(*editor, Qt::Key_Return);
        editor->setText("second");
        press(*editor, Qt::Key_Return);
        editor->setText("second");
        press(*editor, Qt::Key_Return);
        check(editor->text().isEmpty() && submitted == std::vector<std::string>{"first", "second", "second"},
            "Console single-line submit failed");
        editor->setText("draft");
        press(*editor, Qt::Key_Up);
        check(editor->text() == "second", "History did not retrieve latest input");
        press(*editor, Qt::Key_Up);
        check(editor->text() == "first", "History did not retrieve older input");
        press(*editor, Qt::Key_Down);
        press(*editor, Qt::Key_Down);
        check(editor->text() == "draft", "History did not restore the draft");
        editor->setText("complete");
        press(*editor, Qt::Key_Tab);
        check(editor->text() == "complete one", "Tab completion failed");
        press(*editor, Qt::Key_Tab);
        check(editor->text() == "complete two", "Tab completion did not cycle");
        console->clear();
        check(output->toPlainText().isEmpty() && editor->text() == "complete two", "Clear changed input or left output");
        for (int i = 0; i < 50; ++i) console->print(iroha::TextLiteral{"line " + std::to_string(i)});
        check(output->verticalScrollBar()->maximum() > 0
            && output->verticalScrollBar()->value() == output->verticalScrollBar()->maximum(),
            "Console did not follow appended output");
        output->verticalScrollBar()->setValue(0);
        console->print(iroha::TextLiteral{"another line"});
        check(output->verticalScrollBar()->value() == 0, "Console interrupted scrollback");
    }
    entity.destroy_tree();

    auto chat = Node{TextConsole{.history = false, .multiline = true}
        .on_submit([&](std::string value) { submitted.push_back(std::move(value)); })}.create();
    {
        QWidget window;
        clockwork::qt::Host host(window);
        host.set_root(chat);
        auto* editor = window.findChild<QPlainTextEdit*>();
        auto* send = window.findChild<QPushButton*>();
        check(editor && send, "Native multiline console controls missing");
        editor->setPlainText("hello");
        editor->moveCursor(QTextCursor::End);
        press(*editor, Qt::Key_Return);
        editor->insertPlainText("world");
        check(editor->toPlainText() == "hello\nworld" && submitted.size() == 3,
            "Multiline Return unexpectedly submitted");
        press(*editor, Qt::Key_Return, Qt::ControlModifier);
        check(submitted.back() == "hello\nworld" && editor->toPlainText().isEmpty(), "Multiline submit failed");
        editor->setPlainText("send button");
        send->click();
        check(submitted.back() == "send button" && chat.get<TextConsole>()->input_history.empty(),
            "Send button or disabled history failed");
    }
    chat.destroy_tree();
}

void verify_output_only_console() {
    for (bool multiline : {false, true}) {
        auto entity = Node{TextConsole{.prompt = iroha::TextLiteral{"> "}, .multiline = multiline, .show_input = false}}.create();
        auto* console = entity.get<TextConsole>();
        {
            QWidget window;
            clockwork::qt::Host host(window);
            host.set_root(entity);
            auto* output = window.findChild<QTextBrowser*>();
            check(output && !window.findChild<QLineEdit*>() && !window.findChild<QPlainTextEdit*>()
                && !window.findChild<QPushButton*>() && !window.findChild<QLabel*>(),
                "Output-only console retained input controls");
            console->print(iroha::TextLiteral{"Log message"});
            check(output->toPlainText() == "Log message", "Output-only console did not append a log");
            console->clear();
            check(output->toPlainText().isEmpty(), "Output-only console did not clear its log");
        }
        entity.destroy_tree();
    }
}

void verify_table() {
    int clicks = 0;
    auto root = Node{Table{.headers = {iroha::TextLiteral{"Name"}, iroha::TextLiteral{"Description"}, iroha::TextLiteral{"Quantity"}, iroha::TextLiteral{"Action"}}, .children = {
        SimpleText{.node_id = "cell", .text = iroha::TextLiteral{"Apple"}},
        SimpleText{.text = iroha::TextLiteral{"A small ripe apple with red and green skin."}},
        Row{.children = {Input<int>{.value = 3, .min = 1, .max = 12}, SimpleText{.text = iroha::TextLiteral{"/12"}}}},
        Button{.text = iroha::TextLiteral{"Use"}, .on_click = [&] { ++clicks; }},
    }}}.create();
    {
        QWidget window;
        clockwork::qt::Host host(window);
        host.set_root(root);
        window.resize(640, 240);
        window.show();
        QApplication::processEvents();
        auto* table = window.findChild<QTableWidget*>();
        check(table && table->rowCount() == 1 && table->columnCount() == 4, "Table dimensions incorrect");
        check(table->horizontalHeaderItem(0)->text() == "Name", "Table header missing");
        auto* label = qobject_cast<QLabel*>(table->cellWidget(0, 0));
        auto* button = qobject_cast<QPushButton*>(table->cellWidget(0, 3));
        auto* total = table->cellWidget(0, 2)->findChild<QLabel*>();
        check(total && total->width() >= total->fontMetrics().horizontalAdvance(total->text()), "Compound table cell clipped its label");
        check(label && button && label->text() == "Apple", "Table cells missing");
        button->click();
        check(clicks == 1, "Table cell button did not activate");
        find_node(root, "cell").update<SimpleText>([](SimpleText& text) { text.set_text(iroha::TextLiteral{"Pear"}); });
        check(label->text() == "Pear", "Table cell did not refresh");
    }
    root.destroy_tree();
}

void verify_layout_sizing() {
    auto root = Node{Column{.children = {
        Row{.node_id = "sizing-row", .children = {
            SimpleText{.node_id = "fixed-cell", .text = iroha::TextLiteral{"Fixed"}}.fixed(120.f),
            SimpleText{.node_id = "min-cell", .text = iroha::TextLiteral{"Min"}}.shrink(),
            SimpleText{.node_id = "grow-cell", .text = iroha::TextLiteral{"Grow"}}.grow(),
            SimpleText{.node_id = "weight-cell", .text = iroha::TextLiteral{"Weight"}}.grow(2.f),
        }},
        Table{.headers = {iroha::TextLiteral{"Label"}, iroha::TextLiteral{"Fixed"}, iroha::TextLiteral{"Value"}}, .children = {
            SimpleText{.node_id = "table-shrink", .text = iroha::TextLiteral{"Name"}}.shrink(),
            SimpleText{.node_id = "table-fixed", .text = iroha::TextLiteral{"Placeholder"}}.fixed(90.f),
            Input<>{.value = "Ferry"},
        }},
    }}}.create();
    {
        QWidget window;
        clockwork::qt::Host host(window);
        host.set_root(root);
        window.resize(660, 320);
        window.show();
        QApplication::processEvents();
        const auto find_label = [&](const char* text) -> QLabel* {
            for (auto* widget : window.findChildren<QLabel*>()) {
                if (widget->text() == QString::fromUtf8(text)) return widget;
            }
            return nullptr;
        };
        auto* fixed_widget = find_label("Fixed");
        auto* grow_widget = find_label("Grow");
        auto* weight_widget = find_label("Weight");
        check(fixed_widget && grow_widget && weight_widget, "Layout sizing labels missing");
        check(fixed_widget->width() == 120, "Fixed sizing did not set the widget extent");
        check(weight_widget->width() > grow_widget->width(), "Weight sizing did not allocate proportionally");
        auto* table = window.findChild<QTableWidget*>();
        check(table && table->columnCount() == 3
            && table->horizontalHeader()->sectionResizeMode(0) == QHeaderView::Fixed
            && table->horizontalHeader()->sectionResizeMode(1) == QHeaderView::Fixed
            && table->horizontalHeader()->sectionResizeMode(2) == QHeaderView::Stretch
            && table->columnWidth(1) == 90,
            "Table did not apply child column sizing");
        auto fixed_entity = find_node(root, "fixed-cell");
        fixed_entity.set(LayoutSizing{.mode = SizingMode::dp, .value = 80.f});
        QApplication::processEvents();
        check(fixed_widget->width() == 80, "Updating LayoutSizing did not resize the widget");
    }
    root.destroy_tree();
}

void verify_box() {
    int clicks = 0;
    auto root = Node{Box{.border_color = 0xFF123456, .border_width = 4, .border_radius = 12,
        .background_color = 0x80445566,
        .child = Button{.node_id = "child", .text = iroha::TextLiteral{"Wrapped"}, .on_click = [&] { ++clicks; }}}}.create();
    {
        QWidget window;
        clockwork::qt::Host host(window);
        host.set_root(root);
        window.resize(320, 180);
        window.show();
        QApplication::processEvents();
        auto* box = window.findChild<QWidget*>(QStringLiteral("clockwork_box_%1").arg(root.value()));
        auto* button = window.findChild<QPushButton*>();
        check(box && button && button->text() == "Wrapped", "Native Box did not render its child");
        check(box->styleSheet().contains("rgba(18, 52, 86, 255)")
            && box->styleSheet().contains("rgba(68, 85, 102, 128)")
            && box->styleSheet().contains("4px solid") && box->styleSheet().contains("12px"),
            "Native Box did not apply ARGB colors, width and radius");
        button->click();
        check(clicks == 1, "Wrapped native button did not activate");
        root.update<Box>([](Box& next) { next.border_width = 2; next.background_color = 0xFFABCDEF; });
        check(box->styleSheet().contains("2px solid") && box->styleSheet().contains("rgba(171, 205, 239, 255)"),
            "Native Box style did not refresh");
    }
    root.destroy_tree();
}

void verify_rich_text() {
    auto static_entity = Node{RichText{.node_id = "static-rich-text", .markdown_source = iroha::TextLiteral{"# Static heading"}}}.create();
    {
        QWidget window;
        clockwork::qt::Host host(window);
        host.set_root(static_entity);
        window.resize(420, 240);
        window.show();
        QApplication::processEvents();
        auto* browser = window.findChild<QTextBrowser*>();
        check(browser && browser->toPlainText().contains("Static heading")
            && !browser->toPlainText().contains("# Static heading"),
            "RichText .markdown_source did not render initial Markdown content");
    }
    static_entity.destroy_tree();
    auto entity = Node{RichText{.node_id = "rich-text"}}.create();
    entity.set(RichTextContent{.markdown_source =
        iroha::TextLiteral{"# Heading\n\n"
        "A **bold** statement with <em>raw HTML</em>.\n\n"
        "| Item | Count |\n"
        "| --- | ---: |\n"
        "| Rope | 2 |\n\n"
        "[Ferry](https://example.com/ferry)\n\n"
        "![Local image](missing.png)\n"}});
    std::vector<std::string> links;
    entity.listen<LinkClicked>([&](const iroha::Event<LinkClicked>& event) {
        check(event.emitter == entity && event.receiver == entity, "Wrong RichText link event route");
        links.push_back(event.data->url);
    });
    {
        QWidget window;
        clockwork::qt::Host host(window);
        host.set_root(entity);
        window.resize(520, 360);
        window.show();
        QApplication::processEvents();
        auto* browser = window.findChild<QTextBrowser*>();
        check(browser, "Native RichText browser missing");
        check(!browser->openLinks() && !browser->openExternalLinks(), "RichText links must not navigate");
        const auto text = browser->toPlainText();
        check(text.contains("Heading") && text.contains("bold") && !text.contains("# Heading")
            && !text.contains("**bold**") && !text.contains("| Item"),
            "RichText did not render Markdown");
        auto* document = browser->document();
        check(text.contains("<em>raw HTML</em>") && !document->find("raw HTML").charFormat().fontItalic(),
            "RichText interpreted raw HTML instead of leaving it as text");
        check(text.contains("Local image") && !text.contains("missing.png"),
            "RichText did not replace image syntax with alt text");
        const auto heading = document->find("Heading");
        check(!heading.isNull() && heading.charFormat().fontWeight() >= QFont::Bold,
            "RichText heading formatting was lost");
        bool has_table = false;
        for (auto* frame : document->rootFrame()->childFrames()) {
            if (dynamic_cast<QTextTable*>(frame)) has_table = true;
        }
        check(has_table, "RichText table was not rendered");
        for (auto block = document->begin(); block.isValid(); block = block.next()) {
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                if (it.fragment().isValid()) {
                    check(!it.fragment().charFormat().isImageFormat(), "RichText loaded image syntax");
                }
            }
        }
        browser->anchorClicked(QUrl("https://example.com/ferry"));
        check(links == std::vector<std::string>{"https://example.com/ferry"},
            "RichText link click did not emit LinkClicked with its URL");
        entity.set(RichTextContent{.markdown_source = iroha::TextLiteral{"## Updated\n\nLive *editing*."}});
        const auto updated = browser->toPlainText();
        check(updated.contains("Updated") && updated.contains("Live editing.")
            && !updated.contains("Heading"), "RichText did not refresh when content changed");
    }
    entity.destroy_tree();
}

void verify_gallery_rich_text() {
    auto gallery = clockwork::ui::gallery::Gallery.factory()();
    {
        QWidget window;
        clockwork::qt::Host host(window);
        host.set_root(gallery);
        window.resize(900, 700);
        window.show();
        QApplication::processEvents();
        auto* tabs = window.findChild<QTabWidget*>();
        check(tabs && tabs->count() == 4, "Gallery tabs missing");
        const auto find_tab = [tabs](const QString& name) {
            for (int index = 0; index < tabs->count(); ++index) {
                if (tabs->tabText(index) == name) return index;
            }
            return -1;
        };
        const int common_tab = find_tab(QStringLiteral("Common controls"));
        const int console_tab = find_tab(QStringLiteral("Console"));
        const int rich_tab = find_tab(QStringLiteral("Rich Text"));
        const int event_tab = find_tab(QStringLiteral("Event Handling"));
        check(common_tab >= 0 && console_tab >= 0 && rich_tab >= 0 && event_tab >= 0,
            "Gallery tab missing");
        auto* common_table = tabs->widget(common_tab)->findChild<QTableWidget*>();
        check(common_table && common_table->columnCount() == 2
            && common_table->horizontalHeader()->sectionResizeMode(0) == QHeaderView::Fixed
            && common_table->horizontalHeader()->sectionResizeMode(1) == QHeaderView::Stretch,
            "Gallery Common controls table did not set its label column to min");
        const auto rich_tab_entity = find_node(gallery, "rich-text-tab");
        const auto rich_children = rich_tab_entity.children().front().children();
        check(rich_children.size() == 3, "Gallery Rich Text rows missing");
        const auto counter_row = rich_children[2];
        check(counter_row.get<LayoutSizing>() && counter_row.get<LayoutSizing>()->mode == SizingMode::min,
            "Gallery Rich Text counter row did not use min sizing");
        for (auto* label : tabs->widget(common_tab)->findChildren<QLabel*>()) {
            check(!label->text().startsWith(QStringLiteral("Button clicked")),
                "Gallery counter remained on the Common controls tab");
        }
        tabs->setCurrentIndex(event_tab);
        QApplication::processEvents();
        auto* event_page = tabs->widget(event_tab);
        QPushButton* increment = nullptr;
        for (auto* button : event_page->findChildren<QPushButton*>()) {
            if (button->text() == QStringLiteral("Increment")) increment = button;
        }
        check(increment, "Gallery Event Handling tab missing the counter");
        QLabel* counter_label = nullptr;
        for (auto* label : event_page->findChildren<QLabel*>()) {
            if (label->text() == QStringLiteral("Button clicked 0 times")) counter_label = label;
        }
        check(counter_label, "Gallery Event Handling tab missing the counter label");
        increment->click();
        check(counter_label->text() == QStringLiteral("Button clicked 1 times"),
            "Gallery counter did not update on the Event Handling tab");
        tabs->setCurrentIndex(rich_tab);
        QApplication::processEvents();
        auto* page = tabs->widget(rich_tab);
        auto* browser = page->findChild<QTextBrowser*>();
        auto* editor = page->findChild<QPlainTextEdit*>();
        check(browser && editor, "Gallery Rich Text controls missing");
        check(browser->toPlainText().contains("Journal") && editor->toPlainText().contains("# Journal"),
            "Gallery Rich Text initial content missing");
        QLabel* links_label = nullptr;
        for (auto* label : page->findChildren<QLabel*>()) {
            if (label->text() == QStringLiteral("Links clicked 0 times")) links_label = label;
        }
        check(links_label, "Gallery links-clicked row missing");
        browser->anchorClicked(QUrl("https://example.com/ferry"));
        QApplication::processEvents();
        check(links_label->text() == QStringLiteral("Links clicked 1 times"),
            "Gallery LinkClicked did not update the links-clicked row");
        editor->setPlainText("# Updated\n\n| A | B |\n| --- | --- |\n| 1 | 2 |");
        QApplication::processEvents();
        check(browser->toPlainText().contains("Updated") && !browser->toPlainText().contains("# Updated")
            && browser->toPlainText().contains("A") && !browser->toPlainText().contains("| A |"),
            "Gallery Rich Text editor did not update the preview live");
    }
    iroha::destroy_tree(gallery);
}

void verify_tabs() {
    auto root = Node{TabsContainer{.children = {
        Tab{.node_id = "common", .name = iroha::TextLiteral{"Common controls"}, .child = SimpleText{.text = iroha::TextLiteral{"Controls"}}},
        Tab{.node_id = "console-tab", .name = iroha::TextLiteral{"Console"}, .title = SimpleText{.text = iroha::TextLiteral{"Custom title"}},
            .child = TextConsole{.node_id = "console"}},
    }}}.create();
    const auto common = find_node(root, "common");
    const auto console_tab = find_node(root, "console-tab");
    const auto console = find_node(root, "console");
    const auto title = console_tab.get<TabTitle>()->entity;
    int selections = 0;
    root.listen<TabSelected>([&](const iroha::Event<TabSelected>&) { ++selections; });
    {
        QWidget window;
        clockwork::qt::Host host(window);
        host.set_root(root);
        window.resize(480, 320);
        window.show();
        QApplication::processEvents();
        auto* native = window.findChild<QTabWidget*>();
        check(native && native->count() == 2 && native->currentIndex() == 0
            && native->tabText(0) == "Common controls", "Native tabs did not render fallback labels or initial selection");
        auto* header = qobject_cast<QLabel*>(native->tabBar()->tabButton(1, QTabBar::LeftSide));
        check(header && header->text() == "Custom title", "Native custom tab title missing");
        auto* output = native->widget(1)->findChild<QTextBrowser*>();
        console.get<TextConsole>()->print(iroha::TextLiteral{"While hidden"});
        native->setCurrentIndex(1);
        check(root.get<TabsContainer>()->selected == 1 && selections == 1 && output
            && output->toPlainText().contains("While hidden"), "Tab interaction or hidden content refresh failed");
        check(select_tab(root, 0) && native->currentIndex() == 0 && selections == 2,
            "Model selection did not update the native tabs");
        common.set(Name{iroha::TextLiteral{"Renamed"}});
        title.update<SimpleText>([](SimpleText& text) { text.set_text(iroha::TextLiteral{"Changed title"}); });
        check(native->tabText(0) == "Renamed" && header->text() == "Changed title", "Tab label refresh failed");
        console_tab.set(TabTitle{});
        check(native->tabText(1) == "Console" && !native->tabBar()->tabButton(1, QTabBar::LeftSide),
            "Clearing custom title did not fall back to Name");
    }
    root.destroy_tree();
}

}

void verify_localized_hosts() {
    using namespace iroha;
    using namespace clockwork::ui;
    auto catalogs = std::make_shared<Catalogs>();
    catalogs->add_catalog_yaml("locale: en\nmessages: {title: Inventory}\n");
    catalogs->add_catalog_yaml("locale: fr\nmessages: {title: Inventaire}\n");
    auto world = World::create();
    world.add(LocaleConfig{{"en"}, catalogs});
    const auto root = Node{SimpleText{.text = "title"_t}}.create();
    root.set_world(world);
    {
        QWidget english, french;
        clockwork::qt::Host first{english};
        clockwork::qt::Host second{french, LocaleConfig{{"de-DE", "fr", "en"}, catalogs}};
        first.set_root(root);
        second.set_root(root);
        check(english.findChild<QLabel*>()->text() == "Inventory"
            && french.findChild<QLabel*>()->text() == "Inventaire", "Hosts did not resolve the same node independently");
        check(root.get<SimpleText>()->text == "title"_t, "Realization resolved text in place");
    }
    root.destroy();
    world.destroy();
}

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    try {
        verify_native_interactions();
        verify_dialogs();
        verify_input_events();
        verify_node_presentation();
        verify_native_console();
        verify_output_only_console();
        verify_table();
        verify_layout_sizing();
        verify_box();
        verify_rich_text();
        verify_gallery_rich_text();
        verify_tabs();
        verify_localized_hosts();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
