module;

#include <any>
#include <functional>
#include <memory>
#include <utility>
#include <stdexcept>
#include <string>
#include <vector>

#include <QBoxLayout>
#include <QFont>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QStackedLayout>
#include <QString>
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

Rendered render(const Component& component, int fallback_depth = 0);

Rendered render_box(const std::vector<Component>& children,
                                   QBoxLayout::Direction direction) {
    auto container = std::make_unique<QWidget>();
    auto* layout = new QBoxLayout(direction, container.get());
    layout->setContentsMargins(0, 0, 0, 0);
    std::vector<std::function<void()>> refresh;
    for (const auto& child : children) {
        auto rendered = render(child);
        layout->addWidget(rendered.widget.release(), 1);
        refresh.push_back(std::move(rendered.refresh));
    }
    return {std::move(container), [refresh = std::move(refresh)] {
        for (const auto& child : refresh) {
            child();
        }
    }};
}

Rendered render_stack(const Stack& stack) {
    auto container = std::make_unique<QWidget>();
    auto* layout = new QStackedLayout(container.get());
    layout->setStackingMode(QStackedLayout::StackAll);
    std::vector<std::function<void()>> refresh;
    for (const auto& child : stack.children) {
        auto rendered = render(child);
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

Rendered render_slot(const Slot& slot) {
    auto container = std::make_unique<QWidget>();
    auto* layout = new QVBoxLayout(container.get());
    layout->setContentsMargins(0, 0, 0, 0);

    if (slot.empty()) {
        container->hide();
    }

    auto refresh = [layout, &slot, mounted = std::shared_ptr<const Component>{},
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
            next = render(*child);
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

Rendered render(const Component& component, int fallback_depth) {
    if (auto mount = component.mount()) {
        auto rendered = render(mount->root);
        mount->on_change = std::move(rendered.refresh);
        return {std::move(rendered.widget), [mount = std::move(mount)] {}};
    }
    if (const auto* row = component.get_if<Row>()) {
        return render_box(row->children, QBoxLayout::LeftToRight);
    }
    if (const auto* column = component.get_if<Column>()) {
        return render_box(column->children, QBoxLayout::TopToBottom);
    }
    if (const auto* stack = component.get_if<Stack>()) {
        return render_stack(*stack);
    }
    if (const auto* slot = component.get_if<Slot>()) {
        return render_slot(*slot);
    }
    if (component.get_if<Separator>()) {
        auto line = std::make_unique<QFrame>();
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        line->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        return {std::move(line)};
    }
    if (const auto* text = component.get_if<Text>()) {
        auto widget = std::make_unique<QLabel>();
        widget->setTextFormat(Qt::PlainText);
        widget->setWordWrap(true);
        auto refresh = [label = widget.get(), text, font = widget->font()] { update_text(*label, *text, font); };
        refresh();
        return {std::move(widget), refresh};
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
            *callback = button->on_click;
        };
        refresh();
        return {std::move(widget), std::move(refresh)};
    }
    if (fallback_depth == 32) {
        throw std::logic_error("Clockwork Qt fallback chain exceeds 32 steps");
    }
    auto fallback = std::make_shared<Component>(component.fallback());
    auto rendered = render(*fallback, fallback_depth + 1);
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
