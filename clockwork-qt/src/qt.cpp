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
