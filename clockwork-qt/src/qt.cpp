module;

#include <any>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <stdexcept>
#include <string>
#include <vector>

#include <QBoxLayout>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFont>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedLayout>
#include <QStyle>
#include <QStyleOption>
#include <QString>
#include <QTextDocument>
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

Rendered render_icon_button(const IconButton& button) {
    auto widget = std::make_unique<QToolButton>();
    auto callback = std::make_shared<std::function<void()>>();
    QObject::connect(widget.get(), &QToolButton::clicked, widget.get(), [callback] {
        const auto invoke = *callback;
        if (invoke) {
            invoke();
        }
    });
    auto refresh = [widget = widget.get(), &button, callback] {
        QStyleOption option;
        option.initFrom(widget);
        const auto pixmap = button.icon == Icons::back ? QStyle::SP_ArrowBack : QStyle::SP_ArrowForward;
        widget->setIcon(widget->style()->standardIcon(pixmap, &option, widget));
        const auto label = QString::fromStdString(button.label);
        widget->setAccessibleName(label);
        widget->setToolTip(label);
        widget->setEnabled(button.enabled);
        *callback = button.enabled ? button.on_click : std::function<void()>{};
    };
    refresh();
    return {std::move(widget), std::move(refresh)};
}

Rendered render_box(const std::vector<Component>& children,
                    QBoxLayout::Direction direction, const RadioGroupView& group) {
    auto container = std::make_unique<QWidget>();
    auto* layout = new QBoxLayout(direction, container.get());
    layout->setContentsMargins(0, 0, 0, 0);
    std::vector<std::function<void()>> refresh;
    for (const auto& child : children) {
        auto rendered = render(child, group);
        layout->addWidget(rendered.widget.release(), 1);
        refresh.push_back(std::move(rendered.refresh));
    }
    return {std::move(container), [refresh = std::move(refresh)] {
        for (const auto& child : refresh) {
            child();
        }
    }};
}

Rendered render_stack(const Stack& stack, const RadioGroupView& group) {
    auto container = std::make_unique<QWidget>();
    auto* layout = new QStackedLayout(container.get());
    layout->setStackingMode(QStackedLayout::StackAll);
    std::vector<std::function<void()>> refresh;
    for (const auto& child : stack.children) {
        auto rendered = render(child, group);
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

Rendered render_slot(const Slot& slot, const RadioGroupView& group) {
    auto container = std::make_unique<QWidget>();
    auto* layout = new QVBoxLayout(container.get());
    layout->setContentsMargins(0, 0, 0, 0);

    if (slot.empty()) {
        container->hide();
    }

    auto refresh = [layout, &slot, group, mounted = std::shared_ptr<const Component>{},
                    child_refresh = std::function<void()>{}]() mutable {
        auto child = slot.child();
        if (child == mounted) {
            if (child_refresh) {
                child_refresh();
            }
            return;
        }

        Rendered next;
        if (child) {
            next = render(*child, group);
        }
        child_refresh = {};
        if (auto* previous = layout->itemAt(0)) {
            auto* widget = previous->widget();
            layout->removeWidget(widget);
            widget->hide();
            widget->deleteLater();
        }
        mounted = std::move(child);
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
Rendered render_boolean(const Control& control) {
    auto widget = std::make_unique<Widget>();
    widget->setCheckable(true);
    auto refresh = [button = widget.get(), &control] {
        button->setChecked(control.value);
        if constexpr (std::same_as<Widget, QPushButton>) {
            button->setText(control.value ? QStringLiteral("On") : QStringLiteral("Off"));
        }
    };
    QObject::connect(widget.get(), &QAbstractButton::clicked, widget.get(),
                     [refresh, &control](bool checked) {
        auto change = control.on_change;
        refresh();
        if (change) {
            change(checked);
        }
    });
    refresh();
    return {std::move(widget), std::move(refresh)};
}

constexpr int unit_steps = 1000;

int unit_position(float value) {
    return qRound(ui::detail::unit_value(value) * unit_steps);
}

Rendered render_slider(const Slider& slider) {
    auto widget = std::make_unique<QSlider>(Qt::Horizontal);
    widget->setRange(0, unit_steps);
    widget->setSingleStep(10);
    auto refresh = [control = widget.get(), &slider] {
        const QSignalBlocker block(control);
        control->setValue(unit_position(slider.value));
    };
    QObject::connect(widget.get(), &QSlider::valueChanged, widget.get(),
                     [refresh, &slider](int position) {
        auto change = slider.on_change;
        if (change) {
            change(static_cast<float>(position) / unit_steps);
        } else {
            refresh();
        }
    });
    refresh();
    return {std::move(widget), std::move(refresh)};
}

Rendered render_text_input(const Input<>& input) {
    if (input.lines <= 1) {
        auto widget = std::make_unique<QLineEdit>();
        QObject::connect(widget.get(), &QLineEdit::textEdited, widget.get(), [&input](const QString& next) {
            if (auto change = input.on_change) {
                change(next.toStdString());
            }
        });
        auto refresh = [editor = widget.get(), &input, last = std::optional<std::string>{}]() mutable {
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
                     [editor = widget.get(), &input] {
        if (auto change = input.on_change) {
            change(editor->toPlainText().toStdString());
        }
    });
    auto refresh = [editor = widget.get(), &input, last = std::optional<std::string>{}]() mutable {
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

template <typename T>
Rendered render_number_input(const Input<T>& input) {
    using Widget = std::conditional_t<std::same_as<T, int>, QSpinBox, QDoubleSpinBox>;
    auto widget = std::make_unique<Widget>();
    widget->setKeyboardTracking(false);
    if constexpr (std::same_as<T, float>) {
        widget->setDecimals(6);
        widget->setSingleStep(0.1);
    }
    QObject::connect(widget.get(), &Widget::valueChanged, widget.get(), [&input](auto next) {
        if (auto change = input.on_change) {
            change(static_cast<T>(next));
        }
    });
    auto refresh = [editor = widget.get(), &input, last = std::optional<T>{}]() mutable {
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
    auto widget = std::make_unique<ControlledRadioButton>(QString::fromStdString(*binding.text));
    widget->setAutoExclusive(false);
    auto refresh = [button = widget.get(), selected = std::move(binding.selected)] {
        button->setChecked(selected());
    };
    QObject::connect(widget.get(), &QRadioButton::clicked, widget.get(), std::move(binding.select));
    refresh();
    return {std::move(widget), std::move(refresh)};
}

Rendered render(const Component& component, const RadioGroupView& group, int fallback_depth) {
    if (group.bind) {
        auto binding = group.bind(component);
        if (binding.selected) {
            return render_radio(std::move(binding));
        }
    }
    if (auto nested = component.radio_group(); nested.children) {
        return render_box(*nested.children, QBoxLayout::TopToBottom, nested);
    }
    if (auto mount = component.mount()) {
        Rendered rendered;
        mount->present([&] { rendered = render(mount->root); });
        mount->on_change = std::move(rendered.refresh);
        return {std::move(rendered.widget), [mount = std::move(mount)] {}};
    }
    if (const auto* row = component.get_if<Row>()) {
        return render_box(row->children, QBoxLayout::LeftToRight, group);
    }
    if (const auto* column = component.get_if<Column>()) {
        return render_box(column->children, QBoxLayout::TopToBottom, group);
    }
    if (const auto* stack = component.get_if<Stack>()) {
        return render_stack(*stack, group);
    }
    if (const auto* slot = component.get_if<Slot>()) {
        return render_slot(*slot, group);
    }
    if (component.get_if<Separator>()) {
        auto line = std::make_unique<QFrame>();
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        line->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        return {std::move(line)};
    }
    if (const auto* toggle = component.get_if<Toggle>()) {
        return render_boolean<QPushButton>(*toggle);
    }
    if (const auto* checkbox = component.get_if<Checkbox>()) {
        return render_boolean<QCheckBox>(*checkbox);
    }
    if (const auto* input = component.get_if<Input<>>()) {
        return render_text_input(*input);
    }
    if (const auto* input = component.get_if<Input<int>>()) {
        return render_number_input(*input);
    }
    if (const auto* input = component.get_if<Input<float>>()) {
        return render_number_input(*input);
    }
    if (const auto* slider = component.get_if<Slider>()) {
        return render_slider(*slider);
    }
    if (const auto* progress = component.get_if<ProgressBar>()) {
        auto widget = std::make_unique<QProgressBar>();
        widget->setTextVisible(false);
        widget->setRange(0, unit_steps);
        auto refresh = [bar = widget.get(), progress] { bar->setValue(unit_position(progress->value)); };
        refresh();
        return {std::move(widget), std::move(refresh)};
    }
    if (const auto* text = component.get_if<Text>()) {
        auto widget = std::make_unique<QLabel>();
        widget->setTextFormat(Qt::PlainText);
        widget->setWordWrap(true);
        auto refresh = [label = widget.get(), text, font = widget->font()] { update_text(*label, *text, font); };
        refresh();
        return {std::move(widget), refresh};
    }
    if (const auto* button = component.get_if<IconButton>()) {
        return render_icon_button(*button);
    }
    if (const auto* button = component.get_if<Button>()) {
        auto widget = std::make_unique<QPushButton>();
        auto callback = std::make_shared<std::function<void()>>();
        QObject::connect(widget.get(), &QPushButton::clicked, widget.get(), [callback] {
            const auto invoke = *callback;
            if (invoke) {
                invoke();
            }
        });
        auto refresh = [widget = widget.get(), button, callback] {
            widget->setText(QString::fromStdString(button->text));
            widget->setEnabled(button->enabled);
            *callback = button->enabled ? button->on_click : std::function<void()>{};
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

}
}

namespace clockwork::qt {

Host::Host(QWidget& window) {
    if (window.layout()) {
        throw std::invalid_argument("Clockwork Qt host requires a window without a layout");
    }
    layout_ = new QVBoxLayout(&window);
}

Host::~Host() {
    refresh_ = {};
    if (auto* root = layout_->itemAt(0)) {
        delete root->widget();
    }
}

void Host::set_root(const ui::Component& component) {
    auto model = std::make_shared<ui::Component>(component);
    auto root = render(*model);
    refresh_ = {};
    if (auto* previous = layout_->itemAt(0)) {
        auto* widget = previous->widget();
        layout_->removeWidget(widget);
        widget->hide();
        widget->deleteLater();
    }
    layout_->addWidget(root.widget.release());
    refresh_ = [model, refresh = std::move(root.refresh)] { refresh(); };
}

}
