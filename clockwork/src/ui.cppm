module;

#include <any>
#include <concepts>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

export module clockwork.ui;

export namespace clockwork::ui {

class Component;

}

namespace clockwork::ui::detail {

// These components form the minimum interface a UIKit must implement.
struct RequiredComponent {};

template <typename T>
concept HasFallback = requires (const T& value) {
    { value.fallback() } -> std::same_as<Component>;
};

}

export namespace clockwork::ui {

enum class SequenceDirection {
    horizontal,
    vertical,
    zindex,
};

template <SequenceDirection Direction>
struct Sequence : detail::RequiredComponent {
    std::vector<Component> children;
    static constexpr SequenceDirection direction = Direction;
};

using Row = Sequence<SequenceDirection::horizontal>;
using Column = Sequence<SequenceDirection::vertical>;
using Stack = Sequence<SequenceDirection::zindex>;

enum class SimpleTextStyle {
    normal,
    strong,
    emphasized,
    title,
    header1,
    header2,
    header3,
    caption,
    fineprint,
};

struct Text : detail::RequiredComponent {
    std::string text;
    SimpleTextStyle style = SimpleTextStyle::normal;
};

struct Button : detail::RequiredComponent {
    std::string text;
    std::function<void()> on_click;

    void activate() const {
        if (on_click) {
            on_click();
        }
    }
};

// Owns a copyable component and preserves its type for UIKit dispatch.
class Component {
public:
    template <typename T>
        requires (!std::same_as<T, Component> &&
                  (std::derived_from<T, detail::RequiredComponent> || detail::HasFallback<T>) &&
                  std::copy_constructible<T>)
    Component(T value) : value_(std::move(value)) {
        if constexpr (detail::HasFallback<T>) {
            fallback_ = [](const std::any& stored) {
                return std::any_cast<const T&>(stored).fallback();
            };
        }
    }

    template <typename T>
    [[nodiscard]] const T* get_if() const noexcept {
        return std::any_cast<T>(&value_);
    }

    // Call after failing to find a renderer. Built-in components require support.
    [[nodiscard]] Component fallback() const {
        if (!fallback_ || !value_.has_value()) {
            throw std::logic_error("Component has no fallback");
        }
        return fallback_(value_);
    }

private:
    std::any value_;
    Component (*fallback_)(const std::any&) = nullptr;
};

}
