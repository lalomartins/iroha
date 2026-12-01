module;

#include <any>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <QBoxLayout>
#include <QFont>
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

std::unique_ptr<QWidget> render(const Component& component);

std::unique_ptr<QWidget> render_box(const std::vector<Component>& children,
                                   QBoxLayout::Direction direction) {
    auto container = std::make_unique<QWidget>();
    auto* layout = new QBoxLayout(direction, container.get());
    layout->setContentsMargins(0, 0, 0, 0);
    for (const auto& child : children) {
        auto widget = render(child);
        layout->addWidget(widget.release(), 1);
    }
    return container;
}

std::unique_ptr<QWidget> render_stack(const Stack& stack) {
    auto container = std::make_unique<QWidget>();
    auto* layout = new QStackedLayout(container.get());
    layout->setStackingMode(QStackedLayout::StackAll);
    for (const auto& child : stack.children) {
        auto widget = render(child);
        // Give each layer a surface so overlapping text stays legible.
        widget->setAutoFillBackground(true);
        layout->addWidget(widget.release());
    }
    if (layout->count() != 0) {
        layout->setCurrentIndex(layout->count() - 1);
        for (int i = 0; i < layout->count(); ++i) {
            layout->widget(i)->raise();
        }
    }
    return container;
}

std::unique_ptr<QWidget> render_text(const Text& text) {
    auto label = std::make_unique<QLabel>();
    label->setTextFormat(Qt::PlainText);
    label->setText(QString::fromStdString(text.text));
    label->setWordWrap(true);

    auto font = label->font();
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
    label->setFont(font);
    return label;
}

std::unique_ptr<QWidget> render(const Component& component) {
    // Bound a chain of custom fallbacks in case it never reaches a supported type.
    const Component* current = &component;
    std::optional<Component> fallback;
    for (int depth = 0; depth <= 32; ++depth) {
        if (const auto* row = current->get_if<Row>()) {
            return render_box(row->children, QBoxLayout::LeftToRight);
        }
        if (const auto* column = current->get_if<Column>()) {
            return render_box(column->children, QBoxLayout::TopToBottom);
        }
        if (const auto* stack = current->get_if<Stack>()) {
            return render_stack(*stack);
        }
        if (const auto* text = current->get_if<Text>()) {
            return render_text(*text);
        }
        if (const auto* button = current->get_if<Button>()) {
            auto widget = std::make_unique<QPushButton>(QString::fromStdString(button->text));
            QObject::connect(widget.get(), &QPushButton::clicked, widget.get(),
                             [button = *button] { button.activate(); });
            return widget;
        }
        if (depth < 32) {
            fallback = current->fallback();
            current = &*fallback;
        }
    }
    throw std::logic_error("Clockwork Qt fallback chain exceeds 32 steps");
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

void Host::set_root(const ui::Component& component) {
    auto root = render(component);
    if (auto* previous = layout_->itemAt(0)) {
        delete previous->widget();
    }
    layout_->addWidget(root.release());
}

}
