module;

#include <any>
#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <stdexcept>
#include <string>
#include <vector>

#include <QBoxLayout>
#include <QCheckBox>
#include <QColor>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFont>
#include <QFrame>
#include <QHeaderView>
#include <QLabel>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedLayout>
#include <QStyle>
#include <QStyleOption>
#include <QTableWidget>
#include <QString>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QToolButton>
#include <QWidget>

module clockwork.qt;

import clockwork.ui;

namespace clockwork::qt {
namespace {

using namespace clockwork::ui;

struct Rendered {
    std::unique_ptr<QWidget> widget;
    std::function<void()> refresh = [] {};
};

Rendered render(const Component& component, const RadioGroupView& group = {}, int fallback_depth = 0);

std::vector<iroha::Entity> children_of(iroha::Entity entity) {
    if (auto* children = iroha::get<iroha::Children>(entity)) return children->entities;
    return {};
}

Rendered render_icon_button(iroha::Entity entity) {
    auto widget = std::make_unique<QToolButton>();
    auto callback = std::make_shared<std::function<void()>>();
    QObject::connect(widget.get(), &QToolButton::clicked, widget.get(), [callback] {
        const auto invoke = *callback;
        if (invoke) {
            invoke();
        }
    });
    auto refresh = [widget = widget.get(), entity, callback] {
        const auto& button = *iroha::get<IconButton>(entity);
        QStyleOption option;
        option.initFrom(widget);
        const auto pixmap = button.icon == Icons::back ? QStyle::SP_ArrowBack : QStyle::SP_ArrowForward;
        widget->setIcon(widget->style()->standardIcon(pixmap, &option, widget));
        const auto label = QString::fromStdString(button.label);
        widget->setAccessibleName(label);
        widget->setToolTip(label);
        widget->setEnabled(button.enabled);
        *callback = [entity] { activate_widget<IconButton>(entity); };
    };
    refresh();
    return {std::move(widget), std::move(refresh)};
}

Rendered render_box(const std::vector<iroha::Entity>& children,
                    QBoxLayout::Direction direction, const RadioGroupView& group) {
    auto container = std::make_unique<QWidget>();
    auto* layout = new QBoxLayout(direction, container.get());
    layout->setContentsMargins(0, 0, 0, 0);
    std::vector<std::function<void()>> refresh;
    for (const auto& child : children) {
        auto rendered = render(Node::from_entity(child), group);
        layout->addWidget(rendered.widget.release(), 1);
        refresh.push_back(std::move(rendered.refresh));
    }
    return {std::move(container), [refresh = std::move(refresh)] {
        for (const auto& child : refresh) {
            child();
        }
    }};
}

Rendered render_stack(iroha::Entity entity, const RadioGroupView& group) {
    auto container = std::make_unique<QWidget>();
    auto* layout = new QStackedLayout(container.get());
    layout->setStackingMode(QStackedLayout::StackAll);
    std::vector<std::function<void()>> refresh;
    for (auto child : children_of(entity)) {
        auto rendered = render(Node::from_entity(child), group);
        // Give each layer a surface so overlapping text stays legible.
        rendered.widget->setAutoFillBackground(true);
        layout->addWidget(rendered.widget.release());
        refresh.push_back(std::move(rendered.refresh));
    }
    if (layout->count() != 0) {
        layout->setCurrentIndex(layout->count() - 1);
        for (int i = 0; i < layout->count(); ++i) {
            layout->widget(i)->raise();
        }
    }
    return {std::move(container), [refresh = std::move(refresh)] {
        for (const auto& child : refresh) {
            child();
        }
    }};
}

Rendered render_table(const Table& table, const RadioGroupView& group) {
    const auto columns = table.headers.size();
    if (columns == 0 ? !table.children.empty() : table.children.size() % columns != 0) {
        throw std::invalid_argument("Clockwork table requires a cell for every column in each row");
    }
    auto widget = std::make_unique<QTableWidget>();
    widget->setColumnCount(static_cast<int>(columns));
    widget->setRowCount(columns ? static_cast<int>(table.children.size() / columns) : 0);
    QStringList headers;
    for (const auto& header : table.headers) headers.append(QString::fromStdString(header));
    widget->setHorizontalHeaderLabels(headers);
    widget->verticalHeader()->hide();
    widget->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    widget->setSelectionMode(QAbstractItemView::NoSelection);
    widget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    std::vector<int> widths;
    for (const auto& header : headers) widths.push_back(widget->fontMetrics().horizontalAdvance(header) + 20);
    std::vector<std::function<void()>> refresh;
    for (std::size_t index = 0; index < table.children.size(); ++index) {
        auto cell = render(table.children[index], group);
        auto width = cell.widget->sizeHint().width();
        if (auto* label = qobject_cast<QLabel*>(cell.widget.get())) {
            width = std::max(width, std::min(420, label->fontMetrics().horizontalAdvance(label->text()) + 12));
        } else if (cell.widget->layout()) {
            // Composite cells need room for their controls and adjacent labels.
            width = std::max(width, cell.widget->minimumSizeHint().width()) + 24;
        }
        widths[index % columns] = std::max(widths[index % columns], width);
        widget->setCellWidget(static_cast<int>(index / columns), static_cast<int>(index % columns), cell.widget.release());
        refresh.push_back(std::move(cell.refresh));
    }
    for (std::size_t column = 0; column < widths.size(); ++column) {
        widget->setColumnWidth(static_cast<int>(column), widths[column]);
    }
    if (!widths.empty()) {
        const auto widest = std::max_element(widths.begin(), widths.end()) - widths.begin();
        widget->horizontalHeader()->setSectionResizeMode(static_cast<int>(widest), QHeaderView::Stretch);
    }
    widget->resizeRowsToContents();
    return {std::move(widget), [refresh = std::move(refresh)] {
        for (const auto& cell : refresh) cell();
    }};
}

void update_text(QLabel& label, const Text& text, QFont font) {
    label.setText(QString::fromStdString(text.text));

    double scale = 1;
    switch (text.style) {
    case SimpleTextStyle::normal: break;
    case SimpleTextStyle::strong: font.setBold(true); break;
    case SimpleTextStyle::emphasized: font.setItalic(true); break;
    case SimpleTextStyle::title: font.setBold(true); scale = 1.8; break;
    case SimpleTextStyle::header1: font.setBold(true); scale = 1.5; break;
    case SimpleTextStyle::header2: font.setBold(true); scale = 1.3; break;
    case SimpleTextStyle::header3: font.setBold(true); scale = 1.15; break;
    case SimpleTextStyle::caption: scale = 0.9; break;
    case SimpleTextStyle::fineprint: scale = 0.8; break;
    }
    if (scale != 1) {
        if (font.pointSizeF() > 0) {
            font.setPointSizeF(font.pointSizeF() * scale);
        } else {
            font.setPixelSize(qMax(1, qRound(font.pixelSize() * scale)));
        }
    }
    label.setFont(font);

}

Rendered render_slot(iroha::Entity entity, const RadioGroupView& group) {
    auto container = std::make_unique<QWidget>();
    auto* layout = new QVBoxLayout(container.get());
    layout->setContentsMargins(0, 0, 0, 0);

    if (children_of(entity).empty()) {
        container->hide();
    }

    auto refresh = [layout, entity, group, mounted = iroha::Entity{},
                    child_refresh = std::function<void()>{}]() mutable {
        auto children = children_of(entity);
        auto child_entity = children.empty() ? iroha::Entity{} : children.front();
        if (child_entity == mounted) {
            if (child_refresh) {
                child_refresh();
            }
            return;
        }

        Rendered next;
        if (child_entity) {
            next = render(Node::from_entity(child_entity), group);
        }
        child_refresh = {};
        if (auto* previous = layout->itemAt(0)) {
            auto* widget = previous->widget();
            layout->removeWidget(widget);
            widget->hide();
            widget->deleteLater();
        }
        mounted = child_entity;
        if (next.widget) {
            layout->addWidget(next.widget.release());
            child_refresh = std::move(next.refresh);
        }
        auto* container = layout->parentWidget();
        if (container->parentWidget()) {
            container->setVisible(static_cast<bool>(mounted));
        }
    };
    refresh();
    return {std::move(container), std::move(refresh)};
}

template <typename Widget, typename Control>
Rendered render_boolean(iroha::Entity entity) {
    auto widget = std::make_unique<Widget>();
    widget->setCheckable(true);
    auto refresh = [button = widget.get(), entity] {
        const auto& control = *iroha::get<Control>(entity);
        button->setChecked(control.value);
        if constexpr (std::same_as<Widget, QPushButton>) {
            button->setText(control.value ? QStringLiteral("On") : QStringLiteral("Off"));
        }
    };
    QObject::connect(widget.get(), &QAbstractButton::clicked, widget.get(),
                     [refresh, entity](bool checked) {
        if (!iroha::is_alive(entity)) return;
        refresh();
        change_widget<Control>(entity, checked);
    });
    refresh();
    return {std::move(widget), std::move(refresh)};
}

constexpr int unit_steps = 1000;

int unit_position(float value) {
    return qRound(ui::detail::unit_value(value) * unit_steps);
}

Rendered render_slider(iroha::Entity entity) {
    auto widget = std::make_unique<QSlider>(Qt::Horizontal);
    widget->setRange(0, unit_steps);
    widget->setSingleStep(10);
    auto refresh = [control = widget.get(), entity] {
        const auto& slider = *iroha::get<Slider>(entity);
        const QSignalBlocker block(control);
        control->setValue(unit_position(slider.value));
    };
    QObject::connect(widget.get(), &QSlider::valueChanged, widget.get(),
                     [refresh, entity](int position) {
        auto* slider = iroha::get<Slider>(entity);
        if (!slider) return;
        const bool controlled = static_cast<bool>(slider->on_change);
        change_widget<Slider>(entity, static_cast<float>(position) / unit_steps);
        if (!controlled && iroha::is_alive(entity)) {
            refresh();
        }
    });
    refresh();
    return {std::move(widget), std::move(refresh)};
}

Rendered render_text_input(iroha::Entity entity) {
    const auto& input = *iroha::get<Input<>>(entity);
    if (input.lines <= 1) {
        auto widget = std::make_unique<QLineEdit>();
        QObject::connect(widget.get(), &QLineEdit::textEdited, widget.get(), [entity](const QString& next) {
            change_widget<Input<>>(entity, next.toStdString());
        });
        auto refresh = [editor = widget.get(), entity, last = std::optional<std::string>{}]() mutable {
            const auto& input = *iroha::get<Input<>>(entity);
            if (input.on_change || last != input.value) {
                const auto next = QString::fromStdString(input.value);
                if (editor->text() != next) {
                    editor->setText(next);
                }
                last = input.value;
            }
        };
        refresh();
        return {std::move(widget), std::move(refresh)};
    }

    auto widget = std::make_unique<QPlainTextEdit>();
    widget->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    widget->setMinimumHeight(input.lines * widget->fontMetrics().lineSpacing() +
                             2 * widget->frameWidth() + qCeil(2 * widget->document()->documentMargin()));
    QObject::connect(widget.get(), &QPlainTextEdit::textChanged, widget.get(),
                     [editor = widget.get(), entity] {
        change_widget<Input<>>(entity, editor->toPlainText().toStdString());
    });
    auto refresh = [editor = widget.get(), entity, last = std::optional<std::string>{}]() mutable {
        const auto& input = *iroha::get<Input<>>(entity);
        if (input.on_change || last != input.value) {
            const auto next = QString::fromStdString(input.value);
            if (editor->toPlainText() != next) {
                const QSignalBlocker block(editor);
                editor->setPlainText(next);
            }
            last = input.value;
        }
    };
    refresh();
    return {std::move(widget), std::move(refresh)};
}

class ConsoleEditor final : public QObject {
public:
    ConsoleEditor(QWidget* editor, iroha::Entity entity, bool multiline,
                  std::function<QString()> read, std::function<void(const QString&)> write)
        : QObject(editor), entity_(entity), multiline_(multiline), read_(std::move(read)),
          write_(std::move(write)) {
        editor->installEventFilter(this);
    }

    void submit() {
        auto text = read_().toStdString();
        if (text.empty()) return;
        write_({});
        history_position_.reset();
        candidates_.clear();
        if (auto* console = entity_.get<TextConsole>()) console->submit(std::move(text));
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() != QEvent::KeyPress) return QObject::eventFilter(watched, event);
        auto* key = static_cast<QKeyEvent*>(event);
        auto* console = entity_.get<TextConsole>();
        if (!console) return false;
        const bool control = key->modifiers().testFlag(Qt::ControlModifier);
        if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && (!multiline_ || control)) {
            submit();
            return true;
        }
        if (console->history && (!multiline_ || control)) {
            if (key->key() == Qt::Key_Up && !console->input_history.empty()) {
                navigate(console->input_history, true);
                return true;
            }
            if (key->key() == Qt::Key_Down && history_position_) {
                navigate(console->input_history, false);
                return true;
            }
        }
        if (key->key() == Qt::Key_Tab && console->completion_handler) {
            complete(*console);
            return true;
        }
        candidates_.clear();
        return QObject::eventFilter(watched, event);
    }

private:
    void navigate(const std::vector<std::string>& history, bool older) {
        candidates_.clear();
        if (!history_position_) {
            draft_ = read_();
            history_position_ = history.size();
        }
        auto& position = *history_position_;
        if (position > history.size()) position = history.size();
        if (older && position > 0) --position;
        if (!older && position < history.size()) ++position;
        if (position == history.size()) {
            write_(draft_);
            history_position_.reset();
        } else {
            write_(QString::fromStdString(history[position]));
        }
    }

    void complete(const TextConsole& console) {
        const auto current = read_().toStdString();
        if (candidates_.empty() || current != candidates_[candidate_]) {
            candidates_ = console.complete(current);
            candidate_ = 0;
        } else {
            candidate_ = (candidate_ + 1) % candidates_.size();
        }
        if (!candidates_.empty()) write_(QString::fromStdString(candidates_[candidate_]));
    }

    iroha::Entity entity_;
    bool multiline_;
    std::function<QString()> read_;
    std::function<void(const QString&)> write_;
    std::optional<std::size_t> history_position_;
    QString draft_;
    std::vector<std::string> candidates_;
    std::size_t candidate_ = 0;
};

void append_console_entry(QTextBrowser& browser, const ConsoleEntry& entry, bool first) {
    QTextCursor cursor(browser.document());
    cursor.movePosition(QTextCursor::End);
    if (!first) cursor.insertBlock(QTextBlockFormat{}, QTextCharFormat{});
    if (entry.style == ConsoleStyle::markdown) {
        QTextDocument markdown;
        markdown.setMarkdown(QString::fromStdString(entry.text),
            QTextDocument::MarkdownFeatures{QTextDocument::MarkdownDialectGitHub, QTextDocument::MarkdownNoHTML});
        cursor.insertFragment(QTextDocumentFragment(&markdown));
        return;
    }
    QTextCharFormat format;
    switch (entry.style) {
        case ConsoleStyle::warning:
            format.setForeground(QColor(190, 120, 0));
            format.setFontWeight(QFont::DemiBold);
            break;
        case ConsoleStyle::error:
            format.setForeground(QColor(210, 55, 55));
            format.setFontWeight(QFont::Bold);
            break;
        case ConsoleStyle::important: format.setFontWeight(QFont::Bold); break;
        case ConsoleStyle::note: format.setForeground(browser.palette().color(QPalette::PlaceholderText)); break;
        default: break;
    }
    cursor.insertText(QString::fromStdString(entry.text), format);
}

Rendered render_console(iroha::Entity entity) {
    const auto& console = *entity.get<TextConsole>();
    auto container = std::make_unique<QWidget>();
    auto* layout = new QVBoxLayout(container.get());
    layout->setContentsMargins(0, 0, 0, 0);
    auto* output = new QTextBrowser(container.get());
    output->setOpenLinks(false);
    output->setOpenExternalLinks(false);
    output->setAccessibleName(QStringLiteral("Console output"));
    layout->addWidget(output, 1);
    if (console.show_input) {
        auto* input_row = new QHBoxLayout();
        layout->addLayout(input_row);
        auto* prompt = new QLabel(QString::fromStdString(console.prompt), container.get());
        prompt->setTextFormat(Qt::PlainText);
        prompt->setVisible(!console.prompt.empty());
        input_row->addWidget(prompt);
        ConsoleEditor* input;
        if (console.multiline) {
            auto* editor = new QPlainTextEdit(container.get());
            editor->setPlaceholderText(QString::fromStdString(console.placeholder));
            editor->setAccessibleName(QStringLiteral("Console input"));
            editor->setFixedHeight(editor->fontMetrics().lineSpacing() * 3 + 16);
            input_row->addWidget(editor, 1);
            input = new ConsoleEditor(editor, entity, true, [editor] { return editor->toPlainText(); },
                [editor](const QString& text) { editor->setPlainText(text); editor->moveCursor(QTextCursor::End); });
        } else {
            auto* editor = new QLineEdit(container.get());
            editor->setPlaceholderText(QString::fromStdString(console.placeholder));
            editor->setAccessibleName(QStringLiteral("Console input"));
            input_row->addWidget(editor, 1);
            input = new ConsoleEditor(editor, entity, false, [editor] { return editor->text(); },
                [editor](const QString& text) { editor->setText(text); });
        }
        auto* send = new QPushButton(QStringLiteral("Send"), container.get());
        input_row->addWidget(send);
        QObject::connect(send, &QPushButton::clicked, input, [input] { input->submit(); });
    }

    auto refresh = [entity, output, rendered = std::size_t{0}, revision = std::size_t{0},
                    previous = static_cast<const TextConsole*>(nullptr)]() mutable {
        auto* state = entity.get<TextConsole>();
        if (!state) return;
        auto* scrollbar = output->verticalScrollBar();
        const auto position = scrollbar->value();
        const bool follow = position == scrollbar->maximum();
        if (previous != state || revision != state->buffer_revision || rendered > state->entries.size()) {
            output->clear();
            rendered = 0;
            revision = state->buffer_revision;
            previous = state;
        }
        for (; rendered < state->entries.size(); ++rendered) {
            append_console_entry(*output, state->entries[rendered], rendered == 0);
        }
        scrollbar->setValue(follow ? scrollbar->maximum() : position);
    };
    refresh();
    return {std::move(container), std::move(refresh)};
}

template <typename T>
Rendered render_number_input(iroha::Entity entity) {
    using Widget = std::conditional_t<std::same_as<T, int>, QSpinBox, QDoubleSpinBox>;
    auto widget = std::make_unique<Widget>();
    widget->setKeyboardTracking(false);
    if constexpr (std::same_as<T, float>) {
        widget->setDecimals(6);
        widget->setSingleStep(0.1);
    }
    QObject::connect(widget.get(), &Widget::valueChanged, widget.get(), [entity](auto next) {
        change_widget<Input<T>>(entity, static_cast<T>(next));
    });
    auto refresh = [editor = widget.get(), entity, last = std::optional<T>{}]() mutable {
        const auto& input = *iroha::get<Input<T>>(entity);
        const auto next = input.bounded(input.value);
        const QSignalBlocker block(editor);
        if (editor->minimum() != input.min || editor->maximum() != input.max) {
            editor->setRange(input.min, input.max);
        }
        if (input.on_change || last != next) {
            if (static_cast<T>(editor->value()) != next) {
                editor->setValue(next);
            }
            last = next;
        }
    };
    refresh();
    return {std::move(widget), std::move(refresh)};
}

class ControlledRadioButton final : public QRadioButton {
public:
    using QRadioButton::QRadioButton;

protected:
    // Only a committed group value can change the checked state.
    void nextCheckState() override {}
};

Rendered render_radio(RadioBinding binding) {
    auto widget = std::make_unique<ControlledRadioButton>(QString::fromStdString(binding.text()));
    widget->setAutoExclusive(false);
    auto refresh = [button = widget.get(), selected = std::move(binding.selected), text = std::move(binding.text)] {
        button->setText(QString::fromStdString(text()));
        button->setChecked(selected());
    };
    QObject::connect(widget.get(), &QRadioButton::clicked, widget.get(), std::move(binding.select));
    refresh();
    return {std::move(widget), std::move(refresh)};
}

Rendered render_content(const Component& component, const RadioGroupView& group, int fallback_depth) {
    auto entity = component.entity();
    if (group.bind) {
        auto binding = group.bind(component);
        if (binding.selected) {
            return render_radio(std::move(binding));
        }
    }
    if (auto nested = component.radio_group(); nested.children) {
        return render_box(children_of(entity), QBoxLayout::TopToBottom, nested);
    }
    if (auto mount = component.mount()) {
        Rendered rendered;
        mount->present([&] { rendered = render(mount->root); });
        return {std::move(rendered.widget), [entity, refresh = std::move(rendered.refresh)] {
            if (auto* mount = iroha::get<CompositeMount>(entity)) mount->present(refresh);
        }};
    }
    if (component.get_if<Row>()) {
        return render_box(children_of(entity), QBoxLayout::LeftToRight, group);
    }
    if (component.get_if<Column>()) {
        return render_box(children_of(entity), QBoxLayout::TopToBottom, group);
    }
    if (component.get_if<Stack>()) {
        return render_stack(entity, group);
    }
    if (const auto* table = component.get_if<Table>()) {
        return render_table(*table, group);
    }
    if (component.get_if<Slot>()) {
        return render_slot(entity, group);
    }
    if (component.get_if<Separator>()) {
        auto line = std::make_unique<QFrame>();
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        line->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        return {std::move(line)};
    }
    if (component.get_if<Toggle>()) {
        return render_boolean<QPushButton, Toggle>(entity);
    }
    if (component.get_if<Checkbox>()) {
        return render_boolean<QCheckBox, Checkbox>(entity);
    }
    if (component.get_if<Input<>>()) {
        return render_text_input(entity);
    }
    if (component.get_if<TextConsole>()) {
        return render_console(entity);
    }
    if (component.get_if<Input<int>>()) {
        return render_number_input<int>(entity);
    }
    if (component.get_if<Input<float>>()) {
        return render_number_input<float>(entity);
    }
    if (component.get_if<Slider>()) {
        return render_slider(entity);
    }
    if (component.get_if<ProgressBar>()) {
        auto widget = std::make_unique<QProgressBar>();
        widget->setTextVisible(false);
        widget->setRange(0, unit_steps);
        auto refresh = [bar = widget.get(), entity] {
            bar->setValue(unit_position(iroha::get<ProgressBar>(entity)->value));
        };
        refresh();
        return {std::move(widget), std::move(refresh)};
    }
    if (component.get_if<Text>()) {
        auto widget = std::make_unique<QLabel>();
        widget->setTextFormat(Qt::PlainText);
        widget->setWordWrap(true);
        auto refresh = [label = widget.get(), entity, font = widget->font()] {
            update_text(*label, *iroha::get<Text>(entity), font);
        };
        refresh();
        return {std::move(widget), refresh};
    }
    if (component.get_if<IconButton>()) {
        return render_icon_button(entity);
    }
    if (component.get_if<Button>()) {
        auto widget = std::make_unique<QPushButton>();
        auto callback = std::make_shared<std::function<void()>>();
        QObject::connect(widget.get(), &QPushButton::clicked, widget.get(), [callback] {
            const auto invoke = *callback;
            if (invoke) {
                invoke();
            }
        });
        auto refresh = [widget = widget.get(), entity, callback] {
            auto* button = iroha::get<Button>(entity);
            widget->setText(QString::fromStdString(button->text));
            widget->setEnabled(button->enabled);
            *callback = [entity] { activate_widget<Button>(entity); };
        };
        refresh();
        return {std::move(widget), std::move(refresh)};
    }
    if (fallback_depth == 32) {
        throw std::logic_error("Clockwork Qt fallback chain exceeds 32 steps");
    }
    auto fallback = std::make_shared<Component>(component.fallback());
    auto rendered = render(*fallback, group, fallback_depth + 1);
    return {std::move(rendered.widget), [fallback, refresh = std::move(rendered.refresh)] { refresh(); }};
}

Rendered render(const Component& component, const RadioGroupView& group, int fallback_depth) {
    auto entity = component.entity();
    Rendered rendered;
    present_widget(entity, [&] { rendered = render_content(component, group, fallback_depth); });
    if (!rendered.widget) throw std::logic_error("Clockwork node is no longer available");
    auto refresh = std::move(rendered.refresh);
    rendered.refresh = [entity, refresh = std::move(refresh)] {
        present_widget(entity, refresh);
    };
    return rendered;
}

}
}

namespace clockwork::qt {

Host::Host(QWidget& window) : lifetime_(std::make_shared<int>(0)) {
    if (window.layout()) {
        throw std::invalid_argument("Clockwork Qt host requires a window without a layout");
    }
    layout_ = new QVBoxLayout(&window);
}

Host::~Host() {
    lifetime_.reset();
    if (root_) iroha::unobserve(root_, observer_);
    refresh_ = {};
    if (auto* root = layout_->itemAt(0)) {
        delete root->widget();
    }
    if (owns_root_) iroha::destroy_tree(root_);
}

void Host::set_root(const ui::Component& component) {
    if (component.entity()) {
        set_root(component.entity());
        return;
    }
    auto entity = component.create();
    try {
        set_root(entity);
        owns_root_ = true;
    } catch (...) {
        iroha::destroy_tree(entity);
        throw;
    }
}

void Host::set_root(iroha::Entity entity) {
    if (entity == root_) return;
    auto root = render(ui::Node::from_entity(entity));
    auto observer = iroha::listen<WidgetChanged>(entity, [this, lifetime = std::weak_ptr<void>{lifetime_},
                                                          entity](const iroha::Event<WidgetChanged>&) {
        if (!lifetime.expired() && root_ == entity && refresh_) refresh_();
    });
    if (root_) iroha::unobserve(root_, observer_);
    refresh_ = {};
    if (auto* previous = layout_->itemAt(0)) {
        auto* widget = previous->widget();
        layout_->removeWidget(widget);
        widget->hide();
        widget->deleteLater();
    }
    if (owns_root_) iroha::destroy_tree(root_);
    root_ = entity;
    observer_ = observer;
    owns_root_ = false;
    layout_->addWidget(root.widget.release());
    refresh_ = std::move(root.refresh);
}

}
