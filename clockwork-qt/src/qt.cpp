module;

#include <any>
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <stdexcept>
#include <string>
#include <vector>

#include <QBoxLayout>
#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QCursor>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFont>
#include <QFrame>
#include <QHeaderView>
#include <QLabel>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QMouseEvent>
#include <QPointer>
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
#include <QTabBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QString>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QTextFormat>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVariant>
#include <QWidget>

module clockwork.qt;

import clockwork.ui;

namespace clockwork::qt {
namespace {

using namespace clockwork::ui;

constexpr auto node_property = "clockworkEntity";

std::uint32_t modifiers(Qt::KeyboardModifiers flags) {
    std::uint32_t result = 0;
    if (flags.testFlag(Qt::ShiftModifier)) result |= static_cast<std::uint32_t>(KeyboardModifier::shift);
    if (flags.testFlag(Qt::ControlModifier)) result |= static_cast<std::uint32_t>(KeyboardModifier::control);
    if (flags.testFlag(Qt::AltModifier)) result |= static_cast<std::uint32_t>(KeyboardModifier::alt);
    if (flags.testFlag(Qt::MetaModifier)) result |= static_cast<std::uint32_t>(KeyboardModifier::meta);
    if (flags.testFlag(Qt::KeypadModifier)) result |= static_cast<std::uint32_t>(KeyboardModifier::keypad);
    return result;
}

std::string keysym(const QKeyEvent& key) {
    switch (key.key()) {
    case Qt::Key_Escape: return "Escape";
    case Qt::Key_Return: case Qt::Key_Enter: return "Enter";
    case Qt::Key_Tab: case Qt::Key_Backtab: return "Tab";
    case Qt::Key_Left: return "ArrowLeft";
    case Qt::Key_Right: return "ArrowRight";
    case Qt::Key_Up: return "ArrowUp";
    case Qt::Key_Down: return "ArrowDown";
    case Qt::Key_Control: return "Control";
    case Qt::Key_Shift: return "Shift";
    case Qt::Key_Alt: return "Alt";
    case Qt::Key_Meta: return "Meta";
    default: break;
    }
    if (!key.text().isEmpty() && key.text().front().isPrint()) return key.text().toStdString();
    if (key.key() >= Qt::Key_Space && key.key() <= 0x10ffff) {
        const auto code = static_cast<char32_t>(key.key());
        auto symbol = QString::fromUcs4(&code, 1);
        if (!key.modifiers().testFlag(Qt::ShiftModifier)) symbol = symbol.toLower();
        return symbol.toStdString();
    }
    return QKeySequence(key.key()).toString(QKeySequence::PortableText).toStdString();
}

class InputRouter final : public QObject {
public:
    InputRouter(QWidget& window, std::function<iroha::Entity()> root)
        : window_(&window), root_(std::move(root)) {
        clear_target_.setSingleShot(true);
        QObject::connect(&clear_target_, &QTimer::timeout, this, [this] { last_target_.clear(); });
        qApp->installEventFilter(this);
    }
    ~InputRouter() override { qApp->removeEventFilter(this); }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        auto* view = qobject_cast<QWidget*>(watched);
        if (!view || (view != window_ && !window_->isAncestorOf(view))) return false;
        const auto type = event->type();
        const bool keyboard = type == QEvent::KeyPress || type == QEvent::KeyRelease;
        const bool pointer = type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease
            || type == QEvent::MouseButtonDblClick || type == QEvent::MouseMove;
        if (!keyboard && !pointer) return false;
        auto* native = static_cast<QInputEvent*>(event);
        const auto global = pointer ? static_cast<QMouseEvent*>(event)->globalPosition() : QPointF(QCursor::pos());
        // Qt may deliver an ignored event to ancestors; Clockwork already bubbles it.
        if (last_target_ && view->isAncestorOf(last_target_) && view != last_target_ && type == last_type_
            && native->timestamp() == last_timestamp_ && (keyboard ? event == last_event_ : global == last_position_)) return false;
        last_target_ = view;
        last_event_ = event;
        last_type_ = type;
        last_timestamp_ = native->timestamp();
        last_position_ = global;
        clear_target_.start(0);

        auto emitter = root_();
        for (auto* target = view; target != window_; target = target->parentWidget()) {
            const auto value = target->property(node_property);
            if (value.isValid()) {
                emitter = iroha::Entity{value.toUInt()};
                break;
            }
        }
        if (!emitter.is_alive()) return false;
        const auto position = window_->mapFromGlobal(global);
        InputEvent input{.device_type = keyboard ? InputDeviceType::keyboard : InputDeviceType::pointer,
            .x = position.x(), .y = position.y(), .z = 0,
            .action = (type == QEvent::KeyRelease || type == QEvent::MouseButtonRelease) ? InputAction::off
                : type == QEvent::MouseMove ? InputAction::move : InputAction::on,
            .modifiers = modifiers(native->modifiers())};
        if (keyboard) {
            const auto& key = *static_cast<QKeyEvent*>(event);
            input.buttons = static_cast<std::uint32_t>(QApplication::mouseButtons().toInt());
            input.keysym = keysym(key);
            input.keycode = key.nativeScanCode();
            input.repeat = key.isAutoRepeat();
            for (auto* target = view; target && target != window_; target = target->parentWidget()) {
                if (qobject_cast<QLineEdit*>(target) || qobject_cast<QPlainTextEdit*>(target) || qobject_cast<QAbstractSpinBox*>(target)) {
                    input.text_input = true;
                    break;
                }
            }
        } else {
            const auto& mouse = *static_cast<QMouseEvent*>(event);
            input.buttons = static_cast<std::uint32_t>(mouse.buttons().toInt());
            input.button = static_cast<std::uint32_t>(mouse.button());
        }
        const QPointer<QWidget> guard(view);
        emitter.emit(std::move(input));
        return guard.isNull();
    }

private:
    QWidget* window_;
    std::function<iroha::Entity()> root_;
    QPointer<QWidget> last_target_;
    QEvent* last_event_ = nullptr;
    QEvent::Type last_type_ = QEvent::None;
    quint64 last_timestamp_ = 0;
    QPointF last_position_;
    QTimer clear_target_;
};

struct Realization {
    std::unique_ptr<QWidget> view;
    std::function<void()> refresh = [] {};
};

QString display(const iroha::Text& text, const iroha::LocaleConfig& locale) {
    auto result = iroha::resolve_text(text, locale);
    for (const auto& diagnostic : result.diagnostics) qWarning("%s", diagnostic.c_str());
    return QString::fromStdString(result.value);
}

Realization render(const Component& component, const iroha::LocaleConfig& locale,
    const RadioGroupView& group = {}, int fallback_depth = 0);

Realization render_icon_button(iroha::Entity entity, const iroha::LocaleConfig& locale) {
    auto view = std::make_unique<QToolButton>();
    auto callback = std::make_shared<std::function<void()>>();
    QObject::connect(view.get(), &QToolButton::clicked, view.get(), [callback] {
        const auto invoke = *callback;
        if (invoke) {
            invoke();
        }
    });
    auto refresh = [view = view.get(), entity, callback, locale] {
        const auto& button = *iroha::get<IconButton>(entity);
        QStyleOption option;
        option.initFrom(view);
        const auto pixmap = button.icon == Icons::back ? QStyle::SP_ArrowBack : QStyle::SP_ArrowForward;
        view->setIcon(view->style()->standardIcon(pixmap, &option, view));
        const auto label = display(button.label, locale);
        view->setAccessibleName(label);
        view->setToolTip(label);
        view->setEnabled(button.enabled);
        *callback = [entity] { activate_node<IconButton>(entity); };
    };
    refresh();
    return {std::move(view), std::move(refresh)};
}

bool horizontal_direction(QBoxLayout::Direction direction) {
    return direction == QBoxLayout::LeftToRight || direction == QBoxLayout::RightToLeft;
}

int fixed_extent(float value) {
    if (!std::isfinite(value) || value <= 0.f) return 0;
    return static_cast<int>(std::min<double>(std::round(static_cast<double>(value)), 1'000'000.0));
}

int layout_stretch(const LayoutSizing* sizing) {
    if (!sizing) return 1000;
    switch (sizing->mode) {
    case SizingMode::min:
    case SizingMode::dp:
        return 0;
    case SizingMode::max:
        return 1000;
    case SizingMode::weight: {
        if (!std::isfinite(sizing->value) || sizing->value <= 0.f) return 0;
        const auto scaled = std::min<double>(static_cast<double>(sizing->value), 1'000'000.0) * 1000.0;
        return static_cast<int>(std::max<long long>(1, std::llround(scaled)));
    }
    }
    return 1000;
}

struct SizableChild {
    iroha::Entity entity;
    QWidget* view = nullptr;
    std::function<void()> refresh;
    bool fixed = false;
    int saved_min = 0;
    int saved_max = 0;
};

void apply_layout_sizing(QBoxLayout& layout, bool horizontal, int index, SizableChild& child) {
    const auto* sizing = iroha::get<LayoutSizing>(child.entity);
    const int stretch = layout_stretch(sizing);
    if (layout.stretch(index) != stretch) layout.setStretch(index, stretch);
    if (sizing && sizing->mode == SizingMode::dp) {
        if (!child.fixed) {
            child.saved_min = horizontal ? child.view->minimumWidth() : child.view->minimumHeight();
            child.saved_max = horizontal ? child.view->maximumWidth() : child.view->maximumHeight();
            child.fixed = true;
        }
        const int extent = fixed_extent(sizing->value);
        if (horizontal) {
            if (child.view->minimumWidth() != extent || child.view->maximumWidth() != extent) {
                child.view->setFixedWidth(extent);
            }
        } else if (child.view->minimumHeight() != extent || child.view->maximumHeight() != extent) {
            child.view->setFixedHeight(extent);
        }
    } else if (child.fixed) {
        if (horizontal) {
            child.view->setMinimumWidth(child.saved_min);
            child.view->setMaximumWidth(child.saved_max);
        } else {
            child.view->setMinimumHeight(child.saved_min);
            child.view->setMaximumHeight(child.saved_max);
        }
        child.fixed = false;
    }
}

Realization render_box(std::span<const iroha::Entity> children,
                    QBoxLayout::Direction direction, const RadioGroupView& group, const iroha::LocaleConfig& locale) {
    auto container = std::make_unique<QWidget>();
    auto* layout = new QBoxLayout(direction, container.get());
    layout->setContentsMargins(0, 0, 0, 0);
    const bool horizontal = horizontal_direction(direction);
    std::vector<SizableChild> entries;
    entries.reserve(children.size());
    for (const auto& child : children) {
        auto rendered = render(Node::from_entity(child), locale, group);
        auto* view = rendered.view.release();
        layout->addWidget(view, layout_stretch(iroha::get<LayoutSizing>(child)));
        entries.push_back(SizableChild{child, view, std::move(rendered.refresh)});
        apply_layout_sizing(*layout, horizontal, static_cast<int>(entries.size() - 1), entries.back());
    }
    return {std::move(container), [layout, horizontal, entries = std::move(entries)]() mutable {
        for (std::size_t index = 0; index < entries.size(); ++index) {
            entries[index].refresh();
            apply_layout_sizing(*layout, horizontal, static_cast<int>(index), entries[index]);
        }
    }};
}

Realization render_stack(iroha::Entity entity, const RadioGroupView& group, const iroha::LocaleConfig& locale) {
    auto container = std::make_unique<QWidget>();
    auto* layout = new QStackedLayout(container.get());
    layout->setStackingMode(QStackedLayout::StackAll);
    std::vector<std::function<void()>> refresh;
    for (auto child : entity.children()) {
        auto rendered = render(Node::from_entity(child), locale, group);
        // Give each layer a surface so overlapping text stays legible.
        rendered.view->setAutoFillBackground(true);
        layout->addWidget(rendered.view.release());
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

Realization with_node_presentation(iroha::Entity entity, Realization rendered) {
    const auto is_visible = [entity] {
        const auto* presentation = iroha::get<NodePresentation>(entity);
        return !presentation || presentation->visible;
    };
    const bool initial = is_visible();
    if (!initial) rendered.view->hide();
    auto refresh = [entity, view = rendered.view.get(), previous = initial,
                    children = std::move(rendered.refresh)]() mutable {
        const auto* presentation = iroha::get<NodePresentation>(entity);
        const bool next = !presentation || presentation->visible;
        if (next != previous) {
            view->setVisible(next);
            previous = next;
        }
        children();
    };
    return {std::move(rendered.view), std::move(refresh)};
}

Realization render_table(iroha::Entity entity, const Table& table, const RadioGroupView& group, const iroha::LocaleConfig& locale) {
    const auto columns = table.headers.size();
    const auto children = entity.children();
    if (columns == 0 ? !children.empty() : children.size() % columns != 0) {
        throw std::invalid_argument("Clockwork table requires a cell for every column in each row");
    }
    auto view = std::make_unique<QTableWidget>();
    view->setColumnCount(static_cast<int>(columns));
    view->setRowCount(columns ? static_cast<int>(children.size() / columns) : 0);
    QStringList headers;
    for (const auto& header : table.headers) headers.append(display(header, locale));
    view->setHorizontalHeaderLabels(headers);
    view->verticalHeader()->hide();
    view->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    view->setSelectionMode(QAbstractItemView::NoSelection);
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    std::vector<int> widths;
    for (const auto& header : headers) widths.push_back(view->fontMetrics().horizontalAdvance(header) + 20);
    std::vector<std::optional<LayoutSizing>> column_sizing(columns);
    bool explicit_sizing = false;
    std::vector<std::function<void()>> refresh;
    for (std::size_t index = 0; index < children.size(); ++index) {
        const auto column = index % columns;
        if (const auto* sizing = iroha::get<LayoutSizing>(children[index])) {
            explicit_sizing = true;
            if (!column_sizing[column]) column_sizing[column] = *sizing;
        }
        auto cell = render(Node::from_entity(children[index]), locale, group);
        auto width = cell.view->sizeHint().width();
        if (auto* label = qobject_cast<QLabel*>(cell.view.get())) {
            width = std::max(width, std::min(420, label->fontMetrics().horizontalAdvance(label->text()) + 12));
        } else if (cell.view->layout()) {
            // Composite cells need room for their controls and adjacent labels.
            width = std::max(width, cell.view->minimumSizeHint().width()) + 24;
        }
        widths[column] = std::max(widths[column], width);
        view->setCellWidget(static_cast<int>(index / columns), static_cast<int>(column), cell.view.release());
        refresh.push_back(std::move(cell.refresh));
    }
    if (!explicit_sizing) {
        for (std::size_t column = 0; column < widths.size(); ++column) {
            view->setColumnWidth(static_cast<int>(column), widths[column]);
        }
        if (!widths.empty()) {
            const auto widest = std::max_element(widths.begin(), widths.end()) - widths.begin();
            view->horizontalHeader()->setSectionResizeMode(static_cast<int>(widest), QHeaderView::Stretch);
        }
    } else {
        for (std::size_t column = 0; column < widths.size(); ++column) {
            const auto& sizing = column_sizing[column];
            const auto mode = sizing ? sizing->mode : SizingMode::max;
            const auto header = view->horizontalHeader();
            const int index = static_cast<int>(column);
            if (mode == SizingMode::dp) {
                header->setSectionResizeMode(index, QHeaderView::Fixed);
                view->setColumnWidth(index, fixed_extent(sizing->value));
            } else if (mode == SizingMode::min) {
                header->setSectionResizeMode(index, QHeaderView::Fixed);
                view->setColumnWidth(index, widths[column]);
            } else {
                // Qt stretches flexible sections equally; weight ratios are approximate.
                header->setSectionResizeMode(index, QHeaderView::Stretch);
            }
        }
    }
    view->resizeRowsToContents();
    return {std::move(view), [refresh = std::move(refresh)] {
        for (const auto& cell : refresh) cell();
    }};
}

void update_text(QLabel& label, const SimpleText& text, QFont font, const iroha::LocaleConfig& locale) {
    label.setText(display(text.text, locale));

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

Realization render_wrapper(iroha::Entity entity, const RadioGroupView& group, bool hide_empty, const iroha::LocaleConfig& locale) {
    auto container = std::make_unique<QWidget>();
    auto* layout = new QVBoxLayout(container.get());
    layout->setContentsMargins(0, 0, 0, 0);

    if (hide_empty && entity.children().empty()) {
        container->hide();
    }

    auto refresh = [layout, entity, group, hide_empty, locale, mounted = iroha::Entity{},
                    child_refresh = std::function<void()>{}]() mutable {
        auto children = entity.children();
        auto child_entity = children.empty() ? iroha::Entity{} : children.front();
        if (child_entity == mounted) {
            if (child_refresh) {
                child_refresh();
            }
            return;
        }

        Realization next;
        if (child_entity) {
            next = render(Node::from_entity(child_entity), locale, group);
        }
        child_refresh = {};
        if (auto* previous = layout->itemAt(0)) {
            auto* view = previous->widget();
            layout->removeWidget(view);
            view->hide();
            view->deleteLater();
        }
        mounted = child_entity;
        if (next.view) {
            layout->addWidget(next.view.release());
            child_refresh = std::move(next.refresh);
        }
        auto* container = layout->parentWidget();
        if (hide_empty && container->parentWidget()) {
            container->setVisible(static_cast<bool>(mounted));
        }
    };
    refresh();
    return {std::move(container), std::move(refresh)};
}

struct FloatingDialog {
    QPointer<QDialog> window;
    std::function<void()> refresh_child;

    ~FloatingDialog() {
        if (window) {
            window->hide();
            window->deleteLater();
        }
    }
};

struct DialogHost {
    QWidget* window;
    std::optional<iroha::LocaleConfig> locale;
};

std::vector<DialogHost> dialog_hosts;

void show_dialog(iroha::Entity entity, const iroha::LocaleConfig& locale, QWidget* parent = nullptr) {
    auto* state = entity.get<ui::detail::DialogRuntime>();
    if (!state || !state->shown) return;
    if (auto current = std::static_pointer_cast<FloatingDialog>(state->realization);
        current && current->window) return;

    auto rendered = render_wrapper(entity, {}, false, locale);
    auto window = std::make_unique<QDialog>(parent);
    auto* layout = new QVBoxLayout(window.get());
    layout->addWidget(rendered.view.release());
    auto floating = std::make_shared<FloatingDialog>();
    floating->refresh_child = std::move(rendered.refresh);
    const auto refresh = [entity, weak = std::weak_ptr{floating}, locale] {
        const auto popup = weak.lock();
        if (!popup || !popup->window) return;
        const auto* dialog = entity.get<Dialog>();
        const auto* current = entity.get<ui::detail::DialogRuntime>();
        if (!dialog || !current) return;
        popup->window->setWindowTitle(display(dialog->title, locale));
        popup->window->setModal(dialog->is_modal);
        popup->refresh_child();
        if (popup->window) {
            if (const auto* updated = entity.get<ui::detail::DialogRuntime>())
                popup->window->setVisible(updated->shown);
        }
    };
    QObject::connect(window.get(), &QDialog::finished, window.get(), [entity] {
        if (auto* dialog = entity.get<Dialog>()) dialog->close();
    });
    const auto observer = entity.listen<NodeChanged>([refresh](const iroha::Event<NodeChanged>&) { refresh(); });
    QObject::connect(window.get(), &QObject::destroyed, [entity, observer] { entity.unobserve(observer); });
    floating->window = window.release();
    state->realization = std::move(floating);
    refresh();
}

QString css_color(std::uint32_t argb) {
    const auto color = QColor::fromRgba(argb);
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.alpha());
}

Realization render_decorated_box(iroha::Entity entity, const RadioGroupView& group, const iroha::LocaleConfig& locale) {
    auto rendered = render_wrapper(entity, group, false, locale);
    auto* view = rendered.view.get();
    view->setObjectName(QStringLiteral("clockwork_box_%1").arg(entity.value()));
    view->setAttribute(Qt::WA_StyledBackground);
    auto refresh = [entity, view, child_refresh = std::move(rendered.refresh)] {
        const auto* box = entity.get<Box>();
        if (!box) return;
        const int width = std::max(0, box->border_width);
        const int radius = std::max(0, box->border_radius);
        const auto style = QStringLiteral("QWidget#%1 { background-color: %2; border: %3px solid %4; border-radius: %5px; }")
            .arg(view->objectName()).arg(css_color(box->background_color)).arg(width)
            .arg(css_color(box->border_color)).arg(radius);
        if (view->styleSheet() != style) {
            view->setStyleSheet(style);
            const int inset = std::max(width, radius / 2);
            view->layout()->setContentsMargins(inset, inset, inset, inset);
        }
        child_refresh();
    };
    refresh();
    return {std::move(rendered.view), std::move(refresh)};
}

Realization render_tabs(iroha::Entity entity, const RadioGroupView& group, const iroha::LocaleConfig& locale) {
    auto view = std::make_unique<QTabWidget>();
    struct Page {
        iroha::Entity tab;
        std::function<void()> refresh;
        iroha::Entity title;
        std::function<void()> refresh_title;
    };
    std::vector<Page> pages;
    for (auto tab : entity.children()) {
        auto page = render(Node::from_entity(tab), locale, group);
        view->addTab(page.view.release(), QString{});
        pages.push_back({tab, std::move(page.refresh)});
    }
    auto refresh = [entity, locale, view = view.get(), pages = std::move(pages)]() mutable {
        const auto* tabs = entity.get<TabsContainer>();
        if (!tabs) return;
        const QSignalBlocker blocker(view);
        for (std::size_t i = 0; i < pages.size(); ++i) {
            auto& page = pages[i];
            const auto index = static_cast<int>(i);
            const auto* name = page.tab.get<Name>();
            const auto label = name ? display(name->value, locale) : QString{};
            auto title = tab_title_entity(page.tab);
            if (title != page.title) {
                if (auto* previous = view->tabBar()->tabButton(index, QTabBar::LeftSide)) {
                    view->tabBar()->setTabButton(index, QTabBar::LeftSide, nullptr);
                    previous->deleteLater();
                }
                page.title = title;
                page.refresh_title = {};
                if (title) {
                    try {
                        auto header = render(Node::from_entity(title), locale);
                        // The title is the native tab's label and clicks select the tab.
                        header.view->setAttribute(Qt::WA_TransparentForMouseEvents);
                        view->tabBar()->setTabButton(index, QTabBar::LeftSide, header.view.release());
                        page.refresh_title = std::move(header.refresh);
                    } catch (const std::logic_error&) {
                        // A title node unsupported by this adapter uses the Name.
                    }
                }
            }
            view->setTabText(index, page.refresh_title ? QString{} : label);
            view->setTabToolTip(index, label);
            view->tabBar()->setAccessibleTabName(index, label);
            if (page.refresh_title) page.refresh_title();
            page.refresh();
        }
        if (!pages.empty() && tabs->selected < pages.size()) {
            view->setCurrentIndex(static_cast<int>(tabs->selected));
        }
    };
    refresh();
    QObject::connect(view.get(), &QTabWidget::currentChanged, view.get(), [entity](int index) {
        if (index >= 0) select_tab(entity, static_cast<std::size_t>(index));
    });
    return {std::move(view), std::move(refresh)};
}

template <typename NativeView, typename Control>
Realization render_boolean(iroha::Entity entity, const iroha::LocaleConfig& locale) {
    auto view = std::make_unique<NativeView>();
    view->setCheckable(true);
    auto refresh = [button = view.get(), entity, locale] {
        const auto& control = *iroha::get<Control>(entity);
        button->setChecked(control.value);
        if constexpr (std::same_as<NativeView, QPushButton>) {
            button->setText(control.value
                ? display(iroha::Text::catalog("clockwork.toggle.on").fallback("On"), locale)
                : display(iroha::Text::catalog("clockwork.toggle.off").fallback("Off"), locale));
        }
    };
    QObject::connect(view.get(), &QAbstractButton::clicked, view.get(),
                     [refresh, entity](bool checked) {
        if (!iroha::is_alive(entity)) return;
        refresh();
        change_node<Control>(entity, checked);
    });
    refresh();
    return {std::move(view), std::move(refresh)};
}

constexpr int unit_steps = 1000;

int unit_position(float value) {
    return qRound(ui::detail::unit_value(value) * unit_steps);
}

Realization render_slider(iroha::Entity entity) {
    auto view = std::make_unique<QSlider>(Qt::Horizontal);
    view->setRange(0, unit_steps);
    view->setSingleStep(10);
    auto refresh = [control = view.get(), entity] {
        const auto& slider = *iroha::get<Slider>(entity);
        const QSignalBlocker block(control);
        control->setValue(unit_position(slider.value));
    };
    QObject::connect(view.get(), &QSlider::valueChanged, view.get(),
                     [refresh, entity](int position) {
        auto* slider = iroha::get<Slider>(entity);
        if (!slider) return;
        const bool controlled = static_cast<bool>(slider->on_change);
        change_node<Slider>(entity, static_cast<float>(position) / unit_steps);
        if (!controlled && iroha::is_alive(entity)) {
            refresh();
        }
    });
    refresh();
    return {std::move(view), std::move(refresh)};
}

Realization render_text_input(iroha::Entity entity) {
    const auto& input = *iroha::get<Input<>>(entity);
    if (input.lines <= 1) {
        auto view = std::make_unique<QLineEdit>();
        QObject::connect(view.get(), &QLineEdit::textEdited, view.get(), [entity](const QString& next) {
            change_node<Input<>>(entity, next.toStdString());
        });
        auto refresh = [editor = view.get(), entity, last = std::optional<std::string>{}]() mutable {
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
        return {std::move(view), std::move(refresh)};
    }

    auto view = std::make_unique<QPlainTextEdit>();
    view->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    view->setMinimumHeight(input.lines * view->fontMetrics().lineSpacing() +
                             2 * view->frameWidth() + qCeil(2 * view->document()->documentMargin()));
    QObject::connect(view.get(), &QPlainTextEdit::textChanged, view.get(),
                     [editor = view.get(), entity] {
        change_node<Input<>>(entity, editor->toPlainText().toStdString());
    });
    auto refresh = [editor = view.get(), entity, last = std::optional<std::string>{}]() mutable {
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
    return {std::move(view), std::move(refresh)};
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

void connect_link_clicks(QTextBrowser& browser, iroha::Entity entity) {
    QObject::connect(&browser, &QTextBrowser::anchorClicked, &browser, [entity](const QUrl& url) {
        if (!entity.is_alive()) return;
        auto* runtime = iroha::get<NodeRuntime>(entity);
        if (!runtime || runtime->presenting) return;
        entity.emit(LinkClicked{url.toString().toStdString()});
    });
}

void append_console_entry(QTextBrowser& browser, const ConsoleEntry& entry, bool first, const iroha::LocaleConfig& locale) {
    QTextCursor cursor(browser.document());
    cursor.movePosition(QTextCursor::End);
    if (!first) cursor.insertBlock(QTextBlockFormat{}, QTextCharFormat{});
    if (entry.style == ConsoleStyle::markdown) {
        QTextDocument markdown;
        markdown.setMarkdown(display(entry.text, locale),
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
    cursor.insertText(display(entry.text, locale), format);
}

Realization render_console(iroha::Entity entity, const iroha::LocaleConfig& locale) {
    const auto& console = *entity.get<TextConsole>();
    auto container = std::make_unique<QWidget>();
    auto* layout = new QVBoxLayout(container.get());
    layout->setContentsMargins(0, 0, 0, 0);
    auto* output = new QTextBrowser(container.get());
    output->setOpenLinks(false);
    output->setOpenExternalLinks(false);
    output->setAccessibleName(display(iroha::Text::catalog("clockwork.console.output").fallback("Console output"), locale));
    connect_link_clicks(*output, entity);
    layout->addWidget(output, 1);
    if (console.show_input) {
        auto* input_row = new QHBoxLayout();
        layout->addLayout(input_row);
        auto* prompt = new QLabel(display(console.prompt, locale), container.get());
        prompt->setTextFormat(Qt::PlainText);
        prompt->setVisible(!prompt->text().isEmpty());
        input_row->addWidget(prompt);
        ConsoleEditor* input;
        if (console.multiline) {
            auto* editor = new QPlainTextEdit(container.get());
            editor->setPlaceholderText(display(console.placeholder, locale));
            editor->setAccessibleName(display(iroha::Text::catalog("clockwork.console.input").fallback("Console input"), locale));
            editor->setFixedHeight(editor->fontMetrics().lineSpacing() * 3 + 16);
            input_row->addWidget(editor, 1);
            input = new ConsoleEditor(editor, entity, true, [editor] { return editor->toPlainText(); },
                [editor](const QString& text) { editor->setPlainText(text); editor->moveCursor(QTextCursor::End); });
        } else {
            auto* editor = new QLineEdit(container.get());
            editor->setPlaceholderText(display(console.placeholder, locale));
            editor->setAccessibleName(display(iroha::Text::catalog("clockwork.console.input").fallback("Console input"), locale));
            input_row->addWidget(editor, 1);
            input = new ConsoleEditor(editor, entity, false, [editor] { return editor->text(); },
                [editor](const QString& text) { editor->setText(text); });
        }
        auto* send = new QPushButton(display(iroha::Text::catalog("clockwork.console.send").fallback("Send"), locale), container.get());
        input_row->addWidget(send);
        QObject::connect(send, &QPushButton::clicked, input, [input] { input->submit(); });
    }

    auto refresh = [entity, output, locale, rendered = std::size_t{0}, revision = std::size_t{0},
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
            append_console_entry(*output, state->entries[rendered], rendered == 0, locale);
        }
        scrollbar->setValue(follow ? scrollbar->maximum() : position);
    };
    refresh();
    return {std::move(container), std::move(refresh)};
}

template <typename T>
Realization render_number_input(iroha::Entity entity) {
    using NativeView = std::conditional_t<std::same_as<T, int>, QSpinBox, QDoubleSpinBox>;
    auto view = std::make_unique<NativeView>();
    view->setKeyboardTracking(false);
    if constexpr (std::same_as<T, float>) {
        view->setDecimals(6);
        view->setSingleStep(0.1);
    }
    QObject::connect(view.get(), &NativeView::valueChanged, view.get(), [entity](auto next) {
        change_node<Input<T>>(entity, static_cast<T>(next));
    });
    auto refresh = [editor = view.get(), entity, last = std::optional<T>{}]() mutable {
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
    return {std::move(view), std::move(refresh)};
}

class ControlledRadioButton final : public QRadioButton {
public:
    using QRadioButton::QRadioButton;

protected:
    // Only a committed group value can change the checked state.
    void nextCheckState() override {}
};

Realization render_radio(RadioBinding binding, const iroha::LocaleConfig& locale) {
    auto view = std::make_unique<ControlledRadioButton>(display(binding.text(), locale));
    view->setAutoExclusive(false);
    auto refresh = [button = view.get(), selected = std::move(binding.selected), text = std::move(binding.text), locale] {
        button->setText(display(text(), locale));
        button->setChecked(selected());
    };
    QObject::connect(view.get(), &QRadioButton::clicked, view.get(), std::move(binding.select));
    refresh();
    return {std::move(view), std::move(refresh)};
}

void replace_images_with_alt_text(QTextDocument& document) {
    struct Replacement {
        int position;
        int length;
        QString text;
    };
    std::vector<Replacement> images;
    for (auto block = document.begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            if (!fragment.isValid()) continue;
            const auto format = fragment.charFormat();
            if (!format.isImageFormat()) continue;
            images.push_back({fragment.position(), fragment.length(),
                format.stringProperty(QTextFormat::ImageAltText)});
        }
    }
    for (auto it = images.rbegin(); it != images.rend(); ++it) {
        QTextCursor cursor(&document);
        cursor.setPosition(it->position);
        cursor.setPosition(it->position + it->length, QTextCursor::KeepAnchor);
        cursor.insertText(it->text, QTextCharFormat{});
    }
}

Realization render_rich_text(iroha::Entity entity, const iroha::LocaleConfig& locale) {
    auto view = std::make_unique<QTextBrowser>();
    view->setOpenLinks(false);
    view->setOpenExternalLinks(false);
    view->setAccessibleName(display(iroha::Text::catalog("clockwork.rich-text").fallback("Rich text"), locale));
    view->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    connect_link_clicks(*view, entity);
    auto refresh = [browser = view.get(), entity, locale, last = std::optional<iroha::Text>{}]() mutable {
        const auto* content = iroha::get<RichTextContent>(entity);
        if (!content || (last && *last == content->markdown_source)) return;
        last = content->markdown_source;
        auto* document = browser->document();
        document->setMarkdown(display(content->markdown_source, locale),
            QTextDocument::MarkdownFeatures{QTextDocument::MarkdownDialectGitHub, QTextDocument::MarkdownNoHTML});
        replace_images_with_alt_text(*document);
    };
    refresh();
    return {std::move(view), std::move(refresh)};
}

Realization render_content(const Component& component, const RadioGroupView& group, int fallback_depth, const iroha::LocaleConfig& locale) {
    auto entity = component.entity();
    if (group.bind) {
        auto binding = group.bind(component);
        if (binding.selected) {
            return render_radio(std::move(binding), locale);
        }
    }
    if (auto nested = component.radio_group(); nested.children) {
        return render_box(entity.children(), QBoxLayout::TopToBottom, nested, locale);
    }
    if (auto mount = component.mount()) {
        Realization rendered;
        mount->present([&] { rendered = render(mount->root, locale); });
        return {std::move(rendered.view), [entity, refresh = std::move(rendered.refresh)] {
            if (auto* mount = iroha::get<CompositeMount>(entity)) mount->present(refresh);
        }};
    }
    if (component.get_if<Row>()) {
        return render_box(entity.children(), QBoxLayout::LeftToRight, group, locale);
    }
    if (component.get_if<Column>()) {
        return render_box(entity.children(), QBoxLayout::TopToBottom, group, locale);
    }
    if (component.get_if<Stack>()) {
        return render_stack(entity, group, locale);
    }
    if (const auto* table = component.get_if<Table>()) {
        return render_table(entity, *table, group, locale);
    }
    if (component.get_if<Slot>()) {
        return render_wrapper(entity, group, true, locale);
    }
    if (component.get_if<Box>()) {
        return render_decorated_box(entity, group, locale);
    }
    if (component.get_if<TabsContainer>()) {
        return render_tabs(entity, group, locale);
    }
    if (component.get_if<Tab>()) {
        return render_wrapper(entity, group, false, locale);
    }
    if (component.get_if<Separator>()) {
        auto line = std::make_unique<QFrame>();
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        line->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        return {std::move(line)};
    }
    if (component.get_if<Toggle>()) {
        return render_boolean<QPushButton, Toggle>(entity, locale);
    }
    if (component.get_if<Checkbox>()) {
        return render_boolean<QCheckBox, Checkbox>(entity, locale);
    }
    if (component.get_if<Input<>>()) {
        return render_text_input(entity);
    }
    if (component.get_if<TextConsole>()) {
        return render_console(entity, locale);
    }
    if (component.get_if<RichText>()) {
        return render_rich_text(entity, locale);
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
        auto view = std::make_unique<QProgressBar>();
        view->setTextVisible(false);
        view->setRange(0, unit_steps);
        auto refresh = [bar = view.get(), entity] {
            bar->setValue(unit_position(iroha::get<ProgressBar>(entity)->value));
        };
        refresh();
        return {std::move(view), std::move(refresh)};
    }
    if (component.get_if<SimpleText>()) {
        auto view = std::make_unique<QLabel>();
        view->setTextFormat(Qt::PlainText);
        view->setWordWrap(true);
        auto refresh = [label = view.get(), entity, locale, font = view->font()] {
            update_text(*label, *iroha::get<SimpleText>(entity), font, locale);
        };
        refresh();
        return {std::move(view), refresh};
    }
    if (component.get_if<IconButton>()) {
        return render_icon_button(entity, locale);
    }
    if (component.get_if<Button>()) {
        auto view = std::make_unique<QPushButton>();
        auto callback = std::make_shared<std::function<void()>>();
        QObject::connect(view.get(), &QPushButton::clicked, view.get(), [callback] {
            const auto invoke = *callback;
            if (invoke) {
                invoke();
            }
        });
        auto refresh = [view = view.get(), entity, callback, locale] {
            auto* button = iroha::get<Button>(entity);
            view->setText(display(button->text, locale));
            view->setEnabled(button->enabled);
            *callback = [entity] { activate_node<Button>(entity); };
        };
        refresh();
        return {std::move(view), std::move(refresh)};
    }
    if (fallback_depth == 32) {
        throw std::logic_error("Clockwork Qt fallback chain exceeds 32 steps");
    }
    auto fallback = std::make_shared<Component>(component.fallback());
    auto rendered = render(*fallback, locale, group, fallback_depth + 1);
    return {std::move(rendered.view), [fallback, refresh = std::move(rendered.refresh)] { refresh(); }};
}

Realization render(const Component& component, const iroha::LocaleConfig& locale, const RadioGroupView& group, int fallback_depth) {
    auto entity = component.entity();
    if (component.get_if<Dialog>()) {
        show_dialog(entity, locale);
        auto placeholder = std::make_unique<QWidget>();
        placeholder->hide();
        return {std::move(placeholder)};
    }
    Realization rendered;
    present_node(entity, [&] { rendered = render_content(component, group, fallback_depth, locale); });
    if (!rendered.view) throw std::logic_error("Clockwork node is no longer available");
    rendered = with_node_presentation(entity, std::move(rendered));
    if (!rendered.view->property(node_property).isValid())
        rendered.view->setProperty(node_property, entity.value());
    rendered.view->setMouseTracking(true);
    for (auto* child : rendered.view->findChildren<QWidget*>()) child->setMouseTracking(true);
    auto refresh = std::move(rendered.refresh);
    rendered.refresh = [entity, refresh = std::move(refresh)] {
        present_node(entity, refresh);
    };
    return rendered;
}

}
}

namespace clockwork::qt {

Host::Host(QWidget& window, std::optional<iroha::LocaleConfig> locale)
    : lifetime_(std::make_shared<int>(0)), locale_(std::move(locale)) {
    if (window.layout()) {
        throw std::invalid_argument("Clockwork Qt host requires a window without a layout");
    }
    layout_ = new QVBoxLayout(&window);
    window.setMouseTracking(true);
    window.setFocusPolicy(Qt::StrongFocus);
    input_router_ = std::make_unique<InputRouter>(window, [this] { return root_; });
    dialog_hosts.push_back({&window, locale_});
    ui::detail::present_dialog = [](iroha::Entity entity) {
        if (dialog_hosts.empty()) return;
        auto* active = QApplication::activeWindow();
        while (active && active->parentWidget()) active = active->parentWidget();
        const auto host = std::ranges::find(dialog_hosts, active, &DialogHost::window);
        const auto& target = host == dialog_hosts.end() ? dialog_hosts.back() : *host;
        const auto* locale = entity.world().get<iroha::LocaleConfig>();
        show_dialog(entity, target.locale.value_or(locale ? *locale : iroha::LocaleConfig{}), target.window);
    };
}

Host::~Host() {
    std::erase_if(dialog_hosts, [this](const auto& host) { return host.window == layout_->parentWidget(); });
    if (dialog_hosts.empty()) ui::detail::present_dialog = nullptr;
    input_router_.reset();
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
    const auto* world_locale = entity.world().get<iroha::LocaleConfig>();
    auto root = render(ui::Node::from_entity(entity), locale_.value_or(world_locale ? *world_locale : iroha::LocaleConfig{}));
    auto observer = iroha::listen<NodeChanged>(entity, [this, lifetime = std::weak_ptr<void>{lifetime_},
                                                          entity](const iroha::Event<NodeChanged>&) {
        if (!lifetime.expired() && root_ == entity && refresh_) refresh_();
    });
    if (root_) iroha::unobserve(root_, observer_);
    refresh_ = {};
    if (auto* previous = layout_->itemAt(0)) {
        auto* view = previous->widget();
        layout_->removeWidget(view);
        view->hide();
        view->deleteLater();
    }
    if (owns_root_) iroha::destroy_tree(root_);
    root_ = entity;
    observer_ = observer;
    owns_root_ = false;
    layout_->addWidget(root.view.release());
    refresh_ = std::move(root.refresh);
}

}
