#include <any>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include <QApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSlider>
#include <QTableWidget>
#include <QTextBrowser>
#include <QWidget>

import clockwork.ui;
import clockwork.qt;

namespace {

using namespace clockwork::ui;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void verify_native_interactions() {
    auto root = Node{Row{.children = {
        Button{.text = "Action"},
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

void press(QWidget& widget, int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    QKeyEvent event(QEvent::KeyPress, key, modifiers);
    QApplication::sendEvent(&widget, &event);
}

void verify_native_console() {
    std::vector<std::string> submitted;
    auto entity = Node{TextConsole{.prompt = "> ", .placeholder = "Command"}
        .on_submit([&](std::string value) { submitted.push_back(std::move(value)); })
        .completion([](const std::string& value) {
            return std::vector<std::string>{value + " one", value + " two"};
        })}.create();
    auto* console = entity.get<TextConsole>();
    console->print("<b>literal</b>");
    console->markdown("**bold**");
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
        console->warn("warning");
        console->error("error");
        console->note("note");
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
        for (int i = 0; i < 50; ++i) console->print("line " + std::to_string(i));
        check(output->verticalScrollBar()->maximum() > 0
            && output->verticalScrollBar()->value() == output->verticalScrollBar()->maximum(),
            "Console did not follow appended output");
        output->verticalScrollBar()->setValue(0);
        console->print("another line");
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
        auto entity = Node{TextConsole{.prompt = "> ", .multiline = multiline, .show_input = false}}.create();
        auto* console = entity.get<TextConsole>();
        {
            QWidget window;
            clockwork::qt::Host host(window);
            host.set_root(entity);
            auto* output = window.findChild<QTextBrowser*>();
            check(output && !window.findChild<QLineEdit*>() && !window.findChild<QPlainTextEdit*>()
                && !window.findChild<QPushButton*>() && !window.findChild<QLabel*>(),
                "Output-only console retained input controls");
            console->print("Log message");
            check(output->toPlainText() == "Log message", "Output-only console did not append a log");
            console->clear();
            check(output->toPlainText().isEmpty(), "Output-only console did not clear its log");
        }
        entity.destroy_tree();
    }
}

void verify_table() {
    int clicks = 0;
    auto root = Node{Table{.headers = {"Name", "Description", "Quantity", "Action"}, .children = {
        Text{.node_id = "cell", .text = "Apple"},
        Text{.text = "A small ripe apple with red and green skin."},
        Row{.children = {Input<int>{.value = 3, .min = 1, .max = 12}, Text{.text = "/12"}}},
        Button{.text = "Use", .on_click = [&] { ++clicks; }},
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
        find_node(root, "cell").update<Text>([](Text& text) { text.set_text("Pear"); });
        check(label->text() == "Pear", "Table cell did not refresh");
    }
    root.destroy_tree();
}

}

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    try {
        verify_native_interactions();
        verify_native_console();
        verify_output_only_console();
        verify_table();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
