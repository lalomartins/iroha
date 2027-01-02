module;

#include <any>
#include <concepts>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <type_traits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

export module clockwork.ui;

export import iroha;

export namespace clockwork::ui {

void init_module() {}

template <typename T>
struct WholeState {};

template <auto Member>
struct StateMember {};

template <typename T>
struct StateUpdate {
    std::shared_ptr<const T> previous;
    std::shared_ptr<const T> current;
};

// Keep the subscription alive for as long as the handler should receive updates.
class Subscription {
public:
    Subscription() = default;
    explicit Subscription(std::shared_ptr<void> handler) : handler_(std::move(handler)) {}
    Subscription(Subscription&&) noexcept = default;
    Subscription& operator=(Subscription&&) noexcept = default;

private:
    std::shared_ptr<void> handler_;
};

template <typename T>
class StateProjection;

template <typename T>
class StateSource;

}

namespace clockwork::ui::detail {

template <typename T, typename... Args>
auto own(Args&&... args) {
    // GCC 15 can emit duplicate make_shared internals across module units.
    return std::shared_ptr<T>(new T(std::forward<Args>(args)...));
}

template <typename Pointer>
struct MemberValue;

template <typename T, typename M>
struct MemberValue<M T::*> {
    using type = std::remove_cv_t<M>;
    using owner_type = T;
};

// Observers are removed when their Clockwork owner goes away, even during delivery.
struct Observation {
    iroha::Entity source;
    iroha::ObserverId id = 0;
    ~Observation() {
        if (id) iroha::unobserve(source, id);
    }
};

template <typename T>
Subscription listen_entity(iroha::Entity entity, std::function<void(const iroha::Event<T>&)> handler,
                           bool local_only = true) {
    auto lease = detail::own<Observation>(Observation{entity});
    lease->id = iroha::listen<T>(entity, [weak = std::weak_ptr<Observation>{lease},
                                        handler = std::move(handler), local_only](const iroha::Event<T>& event) {
        if (!weak.expired() && (!local_only || event.emitter == event.receiver)) {
            handler(event);
        }
    });
    return Subscription{std::move(lease)};
}

template <typename T>
Subscription subscribe_entity(iroha::Entity entity, std::function<void(const StateUpdate<T>&)> handler) {
    return listen_entity<iroha::PayloadChanged<T>>(entity,
        [handler = std::move(handler)](const iroha::StateEvent<T>& event) {
            handler({event.data->previous, event.data->current});
        });
}

}

export namespace clockwork::ui {

template <typename T>
class State;

template <typename T>
class StateSource {
    using Handler = std::function<void(const StateUpdate<T>&)>;
    using Edit = std::move_only_function<void(T&)>;

public:
    StateSource() = default;
    explicit StateSource(iroha::Entity entity) {
        read_ = [entity] {
            auto* value = iroha::get<T>(entity);
            if (!value) throw std::logic_error("Clockwork state source is no longer available");
            return detail::own<const T>(*value);
        };
        subscribe_ = [entity](Handler handler) {
            return detail::subscribe_entity<T>(entity, std::move(handler));
        };
        write_ = [entity](Edit edit) {
            if (iroha::is_alive(entity)) iroha::update<T>(entity, std::move(edit));
        };
        replace_ = [entity](T next) {
            if (iroha::is_alive(entity)) iroha::set<T>(entity, next);
        };
    }

    explicit StateSource(std::shared_ptr<State<T>> state) {
        if (state) {
            *this = StateSource(state->entity());
            lifetime_ = std::move(state);
        }
    }

    explicit operator bool() const { return static_cast<bool>(read_); }
    [[nodiscard]] std::shared_ptr<const T> snapshot() const { return read_(); }
    [[nodiscard]] Subscription subscribe(WholeState<T>, Handler handler) const {
        return subscribe_(std::move(handler));
    }

    void emit(T next) const { replace_(std::move(next)); }

    template <typename Update>
        requires std::same_as<std::invoke_result_t<Update&, T&>, void>
    void update(Update update) const {
        write_(std::move(update));
    }

    template <typename Pointer>
    [[nodiscard]] auto project(Pointer member) const {
        using Value = typename detail::MemberValue<Pointer>::type;
        if (!member) throw std::invalid_argument("Clockwork state member selector is null");
        StateSource<Value> child;
        child.read_ = [parent = *this, member] {
            auto snapshot = parent.snapshot();
            return std::shared_ptr<const Value>{snapshot, &((*snapshot).*member)};
        };
        child.subscribe_ = [parent = *this, member](typename StateSource<Value>::Handler handler) {
            return parent.subscribe(WholeState<T>{}, [member, handler = std::move(handler)](const StateUpdate<T>& event) {
                const auto& previous = (*event.previous).*member;
                const auto& current = (*event.current).*member;
                if constexpr (requires { previous == current; }) {
                    if (previous == current) return;
                }
                handler({std::shared_ptr<const Value>{event.previous, &previous},
                         std::shared_ptr<const Value>{event.current, &current}});
            });
        };
        child.write_ = [parent = *this, member](typename StateSource<Value>::Edit edit) {
            parent.update([member, edit = std::move(edit)](T& current) mutable { edit(current.*member); });
        };
        child.replace_ = [child_write = child.write_](Value value) {
            child_write([value = std::move(value)](Value& current) mutable { current = std::move(value); });
        };
        return child;
    }

    template <auto Member>
    [[nodiscard]] auto project(StateMember<Member>) const { return project(Member); }

private:
    template <typename>
    friend class StateSource;
    std::shared_ptr<void> lifetime_;
    std::function<std::shared_ptr<const T>()> read_;
    std::function<Subscription(Handler)> subscribe_;
    std::function<void(Edit)> write_;
    std::function<void(T)> replace_;
};

template <typename T>
class StateProjection {
public:
    explicit StateProjection(StateSource<T> source) : source_(std::move(source)) {
        history_.push_back(source_.snapshot());
        subscription_ = source_.subscribe(WholeState<T>{}, [this](const StateUpdate<T>& event) {
            history_.push_back(event.current);
        });
    }
    [[nodiscard]] auto snapshot() const { return source_.snapshot(); }
    [[nodiscard]] const auto& history() const { return history_; }

    template <typename Handler>
    [[nodiscard]] Subscription subscribe(WholeState<T> selector, Handler handler) const {
        return source_.subscribe(selector, std::move(handler));
    }

    template <auto Member, typename Handler>
    [[nodiscard]] Subscription subscribe(StateMember<Member> selector, Handler handler) const {
        auto child = source_.project(selector);
        using Value = typename detail::MemberValue<decltype(Member)>::type;
        return child.subscribe(WholeState<Value>{}, [handler = std::move(handler)](const StateUpdate<Value>& event) {
            handler(*event.current);
        });
    }

private:
    StateSource<T> source_;
    std::vector<std::shared_ptr<const T>> history_;
    Subscription subscription_;
};

// Compatibility owner for application code that wants a standalone state entity and history.
template <typename T>
class State {
public:
    explicit State(T initial) : entity_(iroha::create_entity()) {
        try {
            iroha::create_payload<T>(entity_, std::move(initial));
            history_.push_back(snapshot());
            subscription_ = source().subscribe(WholeState<T>{}, [this](const StateUpdate<T>& event) {
                history_.push_back(event.current);
            });
        } catch (...) {
            iroha::destroy_entity(entity_);
            throw;
        }
    }
    ~State() {
        subscription_ = {};
        iroha::destroy_entity(entity_);
    }
    State(const State&) = delete;
    State& operator=(const State&) = delete;

    [[nodiscard]] iroha::Entity entity() const { return entity_; }
    [[nodiscard]] StateSource<T> source() const { return StateSource<T>{entity_}; }
    [[nodiscard]] std::shared_ptr<const T> snapshot() const { return source().snapshot(); }
    [[nodiscard]] const auto& history() const { return history_; }

    [[nodiscard]] Subscription subscribe(WholeState<T> selector, std::function<void(const StateUpdate<T>&)> handler) {
        return source().subscribe(selector, std::move(handler));
    }

    template <auto Member, typename Handler>
    [[nodiscard]] Subscription subscribe(StateMember<Member> selector, Handler handler) {
        auto child = source().project(selector);
        using Value = typename detail::MemberValue<decltype(Member)>::type;
        return child.subscribe(WholeState<Value>{}, [handler = std::move(handler)](const StateUpdate<Value>& event) {
            handler(*event.current);
        });
    }

    void emit(T next) { iroha::set<T>(entity_, next); }
    template <typename Update>
    void update(Update update) { iroha::update<T>(entity_, std::move(update)); }

    template <typename Pointer>
    [[nodiscard]] auto sub(Pointer member) {
        using Value = typename detail::MemberValue<Pointer>::type;
        return std::shared_ptr<const StateProjection<Value>>{
            new StateProjection<Value>(source().project(member))};
    }

    template <auto Member>
    [[nodiscard]] auto sub() { return sub(Member); }

private:
    iroha::Entity entity_;
    std::vector<std::shared_ptr<const T>> history_;
    Subscription subscription_;
};

class Node;
using Component = Node;
struct CompositeMount;

struct NodeChanged {};

struct NodeId {
    std::string value;
    bool operator==(const NodeId&) const = default;
};

struct Clicked {};

struct LinkClicked {
    std::string url;
};

enum class SizingMode { min, max, dp, weight };

struct LayoutSizing {
    SizingMode mode = SizingMode::max;
    float value = 0.f;

    bool operator==(const LayoutSizing&) const = default;
};

struct NodePresentation {
    bool visible = true;

    bool operator==(const NodePresentation&) const = default;
};

enum class InputDeviceType { pointer, keyboard };
enum class InputAction { on, off, move };
enum class PointerButton : std::uint32_t { left = 1, right = 2, middle = 4, back = 8, forward = 16 };
enum class KeyboardModifier : std::uint32_t { shift = 1, control = 2, alt = 4, meta = 8, keypad = 16 };

struct InputEvent {
    InputDeviceType device_type = InputDeviceType::pointer;
    double x = 0, y = 0, z = 0;
    InputAction action = InputAction::move;
    std::uint32_t buttons = 0;
    std::uint32_t button = 0; // Button that changed, zero for movement or keyboard events.
    std::uint32_t modifiers = 0;
    std::string keysym;
    std::uint32_t keycode = 0;
    bool text_input = false; // The native keyboard target is a text editor, including inside a composite node.
    bool repeat = false;
};

template <typename T>
struct InputChanged {
    T value;
};

struct ConsoleSubmitted {
    std::string text;
};

}

namespace clockwork::ui::detail {

struct RequiredComponent {
    std::optional<LayoutSizing> layout_sizing;
    iroha::Entity owner = iroha::Entity::None;

    template <typename Self>
    decltype(auto) show(this Self&& target) {
        if (target.owner) {
            if (iroha::is_alive(target.owner)) {
                if (auto* presentation = iroha::get<NodePresentation>(target.owner);
                    presentation && !presentation->visible) {
                    iroha::set<NodePresentation>(target.owner, NodePresentation{.visible = true});
                }
            }
        } else if constexpr (requires { target.visible; }) {
            if (target.visible) target.visible = true;
        }
        return std::forward<Self>(target);
    }

    template <typename Self>
    decltype(auto) hide(this Self&& target) {
        if (target.owner) {
            if (iroha::is_alive(target.owner)) {
                if (!iroha::get<NodePresentation>(target.owner)) {
                    iroha::create_payload<NodePresentation>(target.owner, NodePresentation{});
                }
                if (auto* presentation = iroha::get<NodePresentation>(target.owner);
                    presentation && presentation->visible) {
                    iroha::set<NodePresentation>(target.owner, NodePresentation{.visible = false});
                }
            }
        } else if constexpr (requires { target.visible; }) {
            target.visible = false;
        }
        return std::forward<Self>(target);
    }

    template <typename Self>
    decltype(auto) shrink(this Self&& target) {
        target.layout_sizing = LayoutSizing{.mode = SizingMode::min};
        return std::forward<Self>(target);
    }

    template <typename Self>
    decltype(auto) grow(this Self&& target) {
        target.layout_sizing = LayoutSizing{.mode = SizingMode::max};
        return std::forward<Self>(target);
    }

    template <typename Self>
    decltype(auto) fixed(this Self&& target, float value) {
        target.layout_sizing = LayoutSizing{.mode = SizingMode::dp, .value = value};
        return std::forward<Self>(target);
    }

    template <typename Self>
    decltype(auto) grow(this Self&& target, float value) {
        target.layout_sizing = LayoutSizing{.mode = SizingMode::weight, .value = value};
        return std::forward<Self>(target);
    }

    // Register through the same map as subscriptions.add and keep the fluent chain.
    template <typename Self, typename Selector, typename Handler>
        requires requires(Self&& target, Selector selector, Handler handler) {
            target.subscriptions.add(selector, std::move(handler));
        }
    decltype(auto) watch(this Self&& target, Selector selector, Handler handler) {
        target.subscriptions.add(selector, std::move(handler));
        return std::forward<Self>(target);
    }
    template <typename Self, typename Selector, typename Handler>
    decltype(auto) watch(this Self&& target, iroha::Entity source, Selector selector, Handler handler) {
        target.subscriptions.add(source, selector, std::move(handler));
        return std::forward<Self>(target);
    }
    template <typename Self, auto Member, typename Value = typename MemberValue<decltype(Member)>::type>
        requires (requires(Self& target, const Value& value) {
            requires std::same_as<decltype(target.value), Value>;
            target.set(value);
        } || requires(Self& target, const Value& value) {
            requires std::same_as<decltype(target.text), Value>;
            target.set_text(value);
        })
    decltype(auto) bind(this Self&& target, StateMember<Member> selector) {
        return std::forward<Self>(target).watch(selector, [](auto& node, const Value& value) {
            if constexpr (requires { node.set(value); }) {
                node.set(value);
            } else {
                node.set_text(value);
            }
        });
    }
    template <typename Self, auto Member>
    decltype(auto) bind(this Self&& target, iroha::Entity source, StateMember<Member> selector) {
        using Value = typename MemberValue<decltype(Member)>::type;
        return std::forward<Self>(target).watch(source, selector, [](auto& node, const Value& value) {
            if constexpr (requires { node.set(value); }) {
                node.set(value);
            } else {
                node.set_text(value);
            }
        });
    }
    template <typename Self, auto Member, typename Context,
              typename Value = typename MemberValue<decltype(Member)>::type>
        requires requires(Self& target, Context context, StateMember<Member> selector, Value value) {
            requires std::same_as<decltype(target.value), Value>;
            target.set(value);
            target.on_change = std::function<void(Value)>{};
            context.set_from_input(selector, std::move(value));
        }
    decltype(auto) bind_two_way(this Self&& target, StateMember<Member> selector, Context context) {
        target.on_change = [selector, context = std::move(context)](Value value) {
            context.set_from_input(selector, std::move(value));
        };
        return std::forward<Self>(target).bind(selector);
    }
    template <typename Self, auto Member>
    decltype(auto) bind_two_way(this Self&& target, iroha::Entity source, StateMember<Member> selector) {
        using StateType = typename MemberValue<decltype(Member)>::owner_type;
        using Value = typename MemberValue<decltype(Member)>::type;
        target.on_change = [source](Value value) {
            if (iroha::is_alive(source)) {
                iroha::update<StateType>(source, [value = std::move(value)](StateType& current) {
                    current.*Member = value;
                });
            }
        };
        return std::forward<Self>(target).bind(source, selector);
    }
};

template <typename T>
concept HasFallback = requires (const T& value) {
    { value.fallback() } -> std::same_as<Component>;
};

template <typename T>
struct MountState {
    StateSource<T> state;
    std::shared_ptr<bool> presenting;
    iroha::Entity entity;
};

}

export namespace clockwork::ui {

struct NodeRuntime {
    NodeRuntime() = default;
    NodeRuntime(const NodeRuntime&) = delete;
    NodeRuntime& operator=(const NodeRuntime&) = delete;

    std::any source;
    std::vector<Subscription> subscriptions;
    bool presenting = false;
};

template <typename T, typename = void>
struct NodeBehavior {
    iroha::Behavior<void(const iroha::Component&)> activate;
};

template <typename T>
struct NodeBehavior<T, std::void_t<decltype(std::declval<T&>().on_change), decltype(std::declval<T&>().value)>> {
    using Value = std::remove_cvref_t<decltype(std::declval<T&>().value)>;
    iroha::Behavior<void(const iroha::Component&)> activate;
    iroha::Behavior<void(const iroha::Component&, Value)> change;
};

template <typename T>
void activate_node(iroha::Entity entity) {
    if (auto* instance = iroha::find_component<NodeBehavior<T>>(entity)) {
        const auto& activate = iroha::component_behaviors<NodeBehavior<T>>().activate;
        if (activate) activate(*instance);
    }
}

template <typename T, typename Value>
void change_node(iroha::Entity entity, Value&& value) {
    if (auto* instance = iroha::find_component<NodeBehavior<T>>(entity)) {
        iroha::component_behaviors<NodeBehavior<T>>().change(*instance, std::forward<Value>(value));
    }
}

template <typename Present>
void present_node(iroha::Entity entity, Present&& present) {
    auto* runtime = iroha::get<NodeRuntime>(entity);
    if (!runtime) return;
    struct Restore {
        iroha::Entity entity;
        bool previous;
        ~Restore() {
            if (auto* current = iroha::get<NodeRuntime>(entity)) current->presenting = previous;
        }
    };
    const Restore restore{entity, std::exchange(runtime->presenting, true)};
    std::invoke(std::forward<Present>(present));
}

namespace detail {

inline void node_changed(iroha::Entity entity) {
    if (iroha::is_alive(entity)) {
        iroha::emit<NodeChanged>(entity, {});
    }
}

template <typename T>
StateSource<T> resolve_source(const std::any& default_source, iroha::Entity explicit_source) {
    if (explicit_source) return StateSource<T>{explicit_source};
    if (auto* source = std::any_cast<StateSource<T>>(&default_source)) return *source;
    throw std::logic_error("Clockwork watch requires a matching state source");
}

}

template <typename Target>
class ComponentSubscriptions {
public:
    template <typename T, typename Handler>
    void add(WholeState<T> selector, Handler handler) {
        add(iroha::Entity{}, selector, std::move(handler));
    }

    template <typename T, typename Handler>
    void add(iroha::Entity source, WholeState<T>, Handler handler) {
        install<T>(source, [handler = std::move(handler)](Target& target, const StateUpdate<T>& event) mutable {
            handler(target, event);
            return true;
        });
    }

    template <auto Member, typename Handler>
    void add(StateMember<Member> selector, Handler handler) {
        add(iroha::Entity{}, selector, std::move(handler));
    }

    template <auto Member, typename Handler>
    void add(iroha::Entity source, StateMember<Member>, Handler handler) {
        using StateType = typename detail::MemberValue<decltype(Member)>::owner_type;
        using Value = typename detail::MemberValue<decltype(Member)>::type;
        install<StateType>(source, [handler = std::move(handler)](Target& target, const StateUpdate<StateType>& event) mutable {
            const Value& current = (*event.current).*Member;
            if constexpr (requires(const Value& previous) { previous == current; }) {
                if (event.previous && (*event.previous).*Member == current) return false;
            }
            handler(target, current);
            return true;
        });
    }

    void connect(iroha::Entity entity, NodeRuntime& runtime) const {
        // Copy the install functions before invoking initial deliveries; a Slot may
        // construct children during an initial delivery.
        auto installers = installers_;
        for (const auto& installer : installers) {
            if (!iroha::is_alive(entity)) return;
            installer(entity, runtime);
        }
    }

private:
    template <typename StateType, typename Handler>
    void install(iroha::Entity source, Handler handler) {
        installers_.emplace_back([source, handler = std::move(handler)](iroha::Entity entity, NodeRuntime& runtime) {
            auto state = detail::resolve_source<StateType>(runtime.source, source);
            auto active_handler = detail::own<Handler>(handler);
            auto callback = [entity, active_handler](const StateUpdate<StateType>& event) {
                if (auto* target = iroha::get<Target>(entity)) {
                    if ((*active_handler)(*target, event) && event.previous && iroha::is_alive(entity)) {
                        detail::node_changed(entity);
                    }
                }
            };
            runtime.subscriptions.push_back(state.subscribe(WholeState<StateType>{}, callback));
            callback({nullptr, state.snapshot()});
        });
    }

    std::vector<std::function<void(iroha::Entity, NodeRuntime&)>> installers_;
};

enum class SequenceDirection { horizontal, vertical, zindex };

template <SequenceDirection Direction = SequenceDirection::horizontal>
struct Sequence : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    std::vector<Component> children;
    ComponentSubscriptions<Sequence> subscriptions;
    static constexpr SequenceDirection direction = Direction;


};

using Row = Sequence<SequenceDirection::horizontal>;
using Column = Sequence<SequenceDirection::vertical>;
using Stack = Sequence<SequenceDirection::zindex>;

struct Table : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    std::vector<iroha::Text> headers;
    // Cells in row-major order, one child per column of each row.
    std::vector<Component> children;
};

enum class SimpleTextStyle {
    normal, strong, emphasized, title, header1, header2, header3, caption, fineprint,
};

struct Separator : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
};

struct SimpleText : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    iroha::Text text;
    SimpleTextStyle style = SimpleTextStyle::normal;
    ComponentSubscriptions<SimpleText> subscriptions;

    void set_text(iroha::Text value) { text = std::move(value); }
};

struct RichTextContent {
    iroha::Text markdown_source;
    bool operator==(const RichTextContent&) const = default;
};

struct RichText : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    std::optional<iroha::Text> markdown_source;
    ComponentSubscriptions<RichTextContent> subscriptions;
};

struct Button : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    iroha::Text text;
    std::function<void()> on_click;
    bool enabled = true;
    ComponentSubscriptions<Button> subscriptions;
    iroha::Entity entity = iroha::Entity::None;

    void activate() const {
        if (entity) {
            activate_node<Button>(entity);
        } else if (enabled) {
            if (auto click = on_click) click();
        }
    }
};

enum class Icons { back, forward };

struct IconButton : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    Icons icon;
    iroha::Text label;
    std::function<void()> on_click;
    bool enabled = true;
    ComponentSubscriptions<IconButton> subscriptions;
    iroha::Entity entity = iroha::Entity::None;

    void activate() const {
        if (entity) {
            activate_node<IconButton>(entity);
        } else if (enabled) {
            if (auto click = on_click) click();
        }
    }
};

template <typename Tag>
struct BooleanControl : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    bool value = false;
    std::function<void(bool)> on_change;
    ComponentSubscriptions<BooleanControl> subscriptions;

    void set(bool next) { value = next; }
};

struct ToggleTag;
struct CheckboxTag;
using Toggle = BooleanControl<ToggleTag>;
using Checkbox = BooleanControl<CheckboxTag>;

namespace detail {
inline float unit_value(float value) {
    return value >= 0.0f ? (value <= 1.0f ? value : 1.0f) : 0.0f;
}
}

struct ProgressBar : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    float value = 0.0f;
    ComponentSubscriptions<ProgressBar> subscriptions;

    void set(float next) { value = detail::unit_value(next); }
};

struct Slider : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    float value = 0.0f;
    std::function<void(float)> on_change;
    ComponentSubscriptions<Slider> subscriptions;

    void set(float next) { value = detail::unit_value(next); }
};

template <typename T = std::string>
struct Input;

template <>
struct Input<std::string> : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    std::string value;
    int lines = 1;
    std::function<void(std::string)> on_change;
    ComponentSubscriptions<Input> subscriptions;

    void set(std::string next) { value = std::move(next); }
};

template <typename T>
    requires (std::same_as<T, int> || std::same_as<T, float>)
struct Input<T> : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    T value{};
    T min = std::numeric_limits<T>::lowest();
    T max = std::numeric_limits<T>::max();
    std::function<void(T)> on_change;
    ComponentSubscriptions<Input> subscriptions;

    [[nodiscard]] T bounded(T next) const {
        if (!(min <= max)) {
            throw std::invalid_argument("Clockwork input minimum exceeds maximum or is NaN");
        }
        return next >= min ? (next <= max ? next : max) : min;
    }

    void set(T next) { value = bounded(next); }
};

enum class ConsoleStyle { normal, warning, error, important, note, markdown };

struct ConsoleEntry {
    iroha::Text text;
    ConsoleStyle style = ConsoleStyle::normal;
    bool operator==(const ConsoleEntry&) const = default;
};

struct TextConsole : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    iroha::Text prompt;
    iroha::Text placeholder;
    bool history = true;
    bool multiline = false;
    bool show_input = true;
    ComponentSubscriptions<TextConsole> subscriptions;
    std::vector<ConsoleEntry> entries;
    std::size_t buffer_revision = 0;
    std::vector<std::string> input_history;
    std::function<void(std::string)> submit_handler;
    std::function<std::vector<std::string>(const std::string&)> completion_handler;
    iroha::Entity entity = iroha::Entity::None;

    template <typename Self>
    decltype(auto) on_submit(this Self&& self, std::function<void(std::string)> handler) {
        self.submit_handler = std::move(handler);
        return std::forward<Self>(self);
    }

    template <typename Self>
    decltype(auto) completion(this Self&& self,
        std::function<std::vector<std::string>(const std::string&)> handler) {
        self.completion_handler = std::move(handler);
        return std::forward<Self>(self);
    }

    void append(iroha::Text text, ConsoleStyle style = ConsoleStyle::normal) {
        entries.push_back({std::move(text), style});
        if (entity) detail::node_changed(entity);
    }

    void print(iroha::Text text) { append(std::move(text)); }
    void warn(iroha::Text text) { append(std::move(text), ConsoleStyle::warning); }
    void error(iroha::Text text) { append(std::move(text), ConsoleStyle::error); }
    void important(iroha::Text text) { append(std::move(text), ConsoleStyle::important); }
    void note(iroha::Text text) { append(std::move(text), ConsoleStyle::note); }
    void markdown(iroha::Text text) { append(std::move(text), ConsoleStyle::markdown); }

    void clear() {
        entries.clear();
        ++buffer_revision;
        if (entity) detail::node_changed(entity);
    }

    void submit(std::string text) const;

    [[nodiscard]] std::vector<std::string> complete(const std::string& text) const {
        auto handler = completion_handler;
        return handler ? handler(text) : std::vector<std::string>{};
    }
};

template <>
struct NodeBehavior<TextConsole> {
    iroha::Behavior<void(const iroha::Component&)> activate;
    iroha::Behavior<void(const iroha::Component&, std::string)> submit;
};

inline void TextConsole::submit(std::string text) const {
    if (auto* instance = entity.component<NodeBehavior<TextConsole>>()) {
        iroha::component_behaviors<NodeBehavior<TextConsole>>().submit(*instance, std::move(text));
    }
}

template <typename T>
struct Radio : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    T value;
    iroha::Text text;
};

// Renderer access to a group without exposing its option value type.
struct RadioBinding {
    std::function<iroha::Text()> text;
    std::function<bool()> selected;
    std::function<void()> select;
};

struct RadioGroupView {
    const std::vector<Component>* children = nullptr;
    std::function<RadioBinding(const Component&)> bind;
};

class Node {
public:
    std::optional<std::string> node_id;

    Node() = default;

    template <typename T>
        requires (!std::same_as<T, Node> &&
                  (std::derived_from<T, detail::RequiredComponent> || detail::HasFallback<T>) &&
                  std::copy_constructible<T>)
    Node(const T& value) : recipe_(value) {
        if constexpr (requires { std::optional<std::string>{value.node_id}; }) {
            node_id = std::optional<std::string>{value.node_id};
        }
        populate_ = &populate<T>;
        if constexpr (detail::HasFallback<T>) {
            fallback_ = [](const Node& node) {
                if (node.entity_) {
                    return from_entity(node.entity_.children().front());
                }
                return std::any_cast<const T&>(node.recipe_).fallback();
            };
        }
        if constexpr (requires(const T& target, iroha::Entity entity) {
            { target.radio_group(entity) } -> std::same_as<RadioGroupView>;
        }) {
            radio_group_ = [](const Node& node) { return node.get_if<T>()->radio_group(node.entity()); };
        }
        if constexpr (requires(T& target, iroha::Entity entity) { target.build_into(entity); }) {
            composite_ = true;
        }
    }

    [[nodiscard]] iroha::Entity entity() const { return entity_; }
    [[nodiscard]] iroha::Entity create() const { return realize().entity(); }
    [[nodiscard]] iroha::Factory<> factory(iroha::Entity parent = {}, const std::any& source = {}) const;
    [[nodiscard]] Node realize(iroha::Entity parent = {}, const std::any& source = {}) const;
    [[nodiscard]] static Node from_entity(iroha::Entity entity);

    [[nodiscard]] Node with_id(std::optional<std::string> id) const {
        if (entity_) throw std::logic_error("Clockwork node ID override requires a recipe");
        auto recipe = *this;
        recipe.node_id = std::move(id);
        return recipe;
    }

    template <typename T>
    [[nodiscard]] const T* get_if() const {
        return entity_ ? iroha::get<T>(entity_) : std::any_cast<T>(&recipe_);
    }

    [[nodiscard]] Node fallback() const {
        if (!fallback_) throw std::logic_error("Clockwork node has no fallback");
        return fallback_(*this);
    }

    [[nodiscard]] std::shared_ptr<CompositeMount> mount() const;

    [[nodiscard]] RadioGroupView radio_group() const {
        return radio_group_ ? radio_group_(*this) : RadioGroupView{};
    }

private:
    template <typename T>
    static void populate(iroha::Entity entity, const std::any& recipe, const std::any& source);

    std::any recipe_;
    iroha::Entity entity_ = iroha::Entity::None;
    void (*populate_)(iroha::Entity, const std::any&, const std::any&) = nullptr;
    Node (*fallback_)(const Node&) = nullptr;
    RadioGroupView (*radio_group_)(const Node&) = nullptr;
    bool composite_ = false;
};

template <typename T>
struct RadioGroup : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    T value;
    std::vector<Component> children;
    std::function<void(T)> on_change;
    ComponentSubscriptions<RadioGroup> subscriptions;

    void set(T next) { value = std::move(next); }



    [[nodiscard]] RadioGroupView radio_group(iroha::Entity entity) const {
        return {&children, [entity](const Component& child) -> RadioBinding {
            const auto* option = child.get_if<Radio<T>>();
            if (!option) {
                return {};
            }
            auto child_entity = child.entity();
            return {[child_entity] {
                        auto* current = iroha::get<Radio<T>>(child_entity);
                        return current ? current->text : iroha::Text{};
                    },
                    [entity, child_entity] {
                        auto* group = iroha::get<RadioGroup<T>>(entity);
                        auto* current = iroha::get<Radio<T>>(child_entity);
                        return group && current && group->value == current->value;
                    },
                    [entity, child_entity] {
                        auto* group = iroha::get<RadioGroup<T>>(entity);
                        auto* current = iroha::get<Radio<T>>(child_entity);
                        if (group && current && group->value != current->value) {
                            change_node<RadioGroup<T>>(entity, current->value);
                        }
                    }};
        }};
    }
};

namespace detail {

class SingleChild {
public:
    SingleChild() = default;

    template <typename T>
        requires (!std::same_as<std::remove_cvref_t<T>, SingleChild> && std::constructible_from<Component, T>)
    SingleChild(T&& child) : child_(own<Component>(std::forward<T>(child))) {}

    SingleChild(const SingleChild& other)
        : child_(other.child_ ? own<Component>(*other.child_) : nullptr), parent_(other.parent_) {}
    SingleChild(SingleChild&&) noexcept = default;
    SingleChild& operator=(SingleChild&&) noexcept = default;
    SingleChild& operator=(const SingleChild& other) { return *this = SingleChild(other); }

    [[nodiscard]] std::shared_ptr<const Component> operator()() const {
        if (parent_) {
            const auto children = parent_.children();
            if (children.empty()) {
                child_.reset();
            } else if (!child_ || child_->entity() != children.front()) {
                child_ = own<Component>(Node::from_entity(children.front()));
            }
        }
        return child_;
    }

    void realize(iroha::Entity parent, const std::any& source) {
        if (!parent.component<iroha::WrapperOf>()) parent.add<iroha::WrapperOf>();
        if (child_) *child_ = child_->realize(parent, source);
        parent_ = parent;
    }

    void bind_parent(iroha::Entity parent) { parent_ = parent; }

private:
    mutable std::shared_ptr<Component> child_;
    iroha::Entity parent_ = iroha::Entity::None;
};

}

struct Slot : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    detail::SingleChild child;
    ComponentSubscriptions<Slot> subscriptions;
    iroha::Entity entity = iroha::Entity::None;

    [[nodiscard]] bool empty() const { return !child(); }
    void clear() {
        if (empty()) return;
        if (entity) iroha::destroy_tree(child()->entity());
        child = {};
        if (entity) {
            child.bind_parent(entity);
            detail::node_changed(entity);
        }
    }
    void set_child(Component next) {
        if (entity) {
            auto previous = child();
            if (previous && next.entity() == previous->entity()) return;
            auto* runtime = iroha::get<NodeRuntime>(entity);
            const bool created = !next.entity();
            next = next.realize({}, runtime->source);
            try {
                entity.set_child(next.entity());
            } catch (...) {
                if (created) next.entity().destroy_tree();
                throw;
            }
            if (previous) iroha::destroy_tree(previous->entity());
        }
        child = std::move(next);
        if (entity) {
            child.bind_parent(entity);
            detail::node_changed(entity);
        }
    }
    void mount_child(iroha::Entity parent, const std::any& source) {
        entity = parent;
        child.realize(parent, source);
    }
};

struct NavigationSlot : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    iroha::Entity history;
    std::map<std::string, Component, std::less<>> routes;
    iroha::Behavior<std::optional<Component>(const iroha::HistoryEntry&)> resolve;

    [[nodiscard]] Component fallback() const {
        if (!history.trait<iroha::History>()) throw std::invalid_argument("NavigationSlot requires a History");
        if (resolve && !routes.empty()) throw std::invalid_argument("NavigationSlot requires either routes or a resolver");
        return Slot{}.watch(history, WholeState<iroha::HistoryState>{},
            [routes = routes, resolve = resolve](Slot& slot, const StateUpdate<iroha::HistoryState>& event) {
                auto current = event.current->current();
                if (event.previous && event.previous->current() == current) return;
                std::optional<Component> next;
                if (current) {
                    if (resolve) next = resolve(*current);
                    else if (auto route = routes.find(current->path); route != routes.end()) next = route->second;
                }
                if (next) slot.set_child(std::move(*next));
                else slot.clear();
            });
    }
};

struct Box : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    std::uint32_t border_color = 0x00000000;
    int border_width = 0;
    int border_radius = 0;
    std::uint32_t background_color = 0x00000000;
    detail::SingleChild child;
    ComponentSubscriptions<Box> subscriptions;

    void mount_child(iroha::Entity entity, const std::any& source) {
        child.realize(entity, source);
    }
};

struct DialogClosed {};

namespace detail {
struct DialogRuntime {
    bool shown = false;
    bool closing = false;
    std::shared_ptr<void> realization;
};

inline void (*present_dialog)(iroha::Entity) = nullptr;
}

struct Dialog : detail::RequiredComponent {
    std::optional<std::string> node_id;
    iroha::Text title;
    bool is_modal = false;
    bool one_shot = false;
    detail::SingleChild child;
    ComponentSubscriptions<Dialog> subscriptions;

    void mount_child(iroha::Entity entity, const std::any& source) {
        child.realize(entity, source);
        entity.emplace<detail::DialogRuntime>();
    }

    void show() const {
        const auto entity = owner;
        if (auto* state = entity.get<detail::DialogRuntime>(); state && !state->closing && !state->shown) {
            state->shown = true;
            try {
                if (detail::present_dialog) detail::present_dialog(entity);
            } catch (...) {
                if (auto* current = entity.get<detail::DialogRuntime>()) current->shown = false;
                throw;
            }
            detail::node_changed(entity);
        }
    }

    void hide() const {
        const auto entity = owner;
        if (auto* state = entity.get<detail::DialogRuntime>(); state && std::exchange(state->shown, false)) {
            detail::node_changed(entity);
        }
    }

    void close() const {
        const auto entity = owner;
        auto* state = entity.get<detail::DialogRuntime>();
        if (!state || state->closing) return;
        const bool destroy = one_shot;
        state->closing = true;
        const auto finish = [entity, destroy] {
            if (destroy) entity.destroy_tree();
            else if (auto* current = entity.get<detail::DialogRuntime>()) current->closing = false;
        };
        try {
            hide();
            if (entity.is_alive()) entity.emit(DialogClosed{});
        } catch (...) {
            finish();
            throw;
        }
        iroha::after_events(finish);
    }

    static iroha::Entity popup(iroha::Text title, Component child);
    static iroha::Entity modal(iroha::Text title, Component child);
};

namespace detail {
inline iroha::Entity open_dialog(iroha::Text title, Component child, bool modal) {
    const auto entity = Node{Dialog{.title = std::move(title), .is_modal = modal,
        .one_shot = true, .child = std::move(child)}}.create();
    try {
        entity.get<Dialog>()->show();
        return entity;
    } catch (...) {
        entity.destroy_tree();
        throw;
    }
}
}

inline iroha::Entity Dialog::popup(iroha::Text title, Component child) {
    return detail::open_dialog(std::move(title), std::move(child), false);
}

inline iroha::Entity Dialog::modal(iroha::Text title, Component child) {
    return detail::open_dialog(std::move(title), std::move(child), true);
}

struct Name {
    iroha::Text value;
    bool operator==(const Name&) const = default;
};

struct TabTitle {
    iroha::Entity entity = iroha::Entity::None;
    bool operator==(const TabTitle&) const = default;
};

[[nodiscard]] inline iroha::Entity tab_title_entity(iroha::Entity tab) {
    const auto* title = tab.get<TabTitle>();
    if (!title || !title->entity.get<Node>()) return iroha::Entity::None;
    for (auto ancestor = tab; ancestor;) {
        if (ancestor == title->entity) return iroha::Entity::None;
        const auto* link = ancestor.get<iroha::Parent>();
        ancestor = link && link->entity ? *link->entity : iroha::Entity::None;
    }
    return title->entity;
}

namespace detail {
struct TreeOwner {
    iroha::Entity entity;
    ~TreeOwner() { iroha::destroy_tree(entity); }
};
}

struct Tab : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    iroha::Text name;
    std::optional<Component> title;
    detail::SingleChild child;
    ComponentSubscriptions<Tab> subscriptions;

    void mount_child(iroha::Entity entity, const std::any& source) {
        if (!entity.get<Name>()) entity.add(Name{name});
        child.realize(entity, source);
        auto& runtime = *entity.get<NodeRuntime>();
        if (title) {
            if (!title->entity()) {
                auto owner = detail::own<detail::TreeOwner>();
                owner->entity = title->realize({}, source).entity();
                runtime.subscriptions.emplace_back(owner);
                entity.add(TabTitle{owner->entity});
            } else {
                entity.add(TabTitle{title->entity()});
            }
            title.reset();
        }
        auto title_observation = detail::own<Subscription>();
        auto connect_title = [entity, title_observation] {
            *title_observation = {};
            if (const auto header = tab_title_entity(entity)) {
                *title_observation = detail::listen_entity<NodeChanged>(header,
                    [entity](const iroha::Event<NodeChanged>&) { detail::node_changed(entity); }, false);
            }
        };
        connect_title();
        runtime.subscriptions.emplace_back(title_observation);
        runtime.subscriptions.push_back(detail::subscribe_entity<TabTitle>(entity,
            [entity, connect_title](const StateUpdate<TabTitle>&) {
                connect_title();
                detail::node_changed(entity);
            }));
        runtime.subscriptions.push_back(detail::subscribe_entity<Name>(entity,
            [entity](const StateUpdate<Name>&) { detail::node_changed(entity); }));
    }
};

struct TabSelected {
    std::size_t index;
    iroha::Entity tab;
};

struct TabsContainer : detail::RequiredComponent {
    std::optional<std::string> node_id;
    std::optional<bool> visible;
    std::size_t selected = 0;
    std::vector<Component> children;
    ComponentSubscriptions<TabsContainer> subscriptions;
};

// Tab selection is committed in the model so multiple presentations agree.
inline bool select_tab(iroha::Entity entity, std::size_t index) {
    auto* tabs = entity.get<TabsContainer>();
    auto* runtime = entity.get<NodeRuntime>();
    auto children = entity.children();
    if (!tabs || !runtime || runtime->presenting || index >= children.size() || tabs->selected == index) return false;
    const auto tab = children[index];
    entity.update<TabsContainer>([index](TabsContainer& next) { next.selected = index; });
    if (entity.is_alive()) entity.emit(TabSelected{index, tab});
    return true;
}

template <typename T>
class CompositeContext {
public:
    explicit CompositeContext(std::weak_ptr<detail::MountState<T>> state) : state_(std::move(state)) {}

    [[nodiscard]] StateSource<T> state() const {
        if (auto mount = state_.lock()) {
            return mount->state;
        }
        throw std::logic_error("Clockwork context is no longer mounted");
    }

    [[nodiscard]] iroha::Entity entity() const {
        if (auto mount = state_.lock()) return mount->entity;
        throw std::logic_error("Clockwork context is no longer mounted");
    }

    template <auto Member>
    [[nodiscard]] auto project(StateMember<Member> member) const {
        return state().project(member);
    }

    void emit(T next) const {
        if (auto state = state_.lock()) {
            state->state.emit(std::move(next));
        }
    }

    template <typename Update>
        requires std::same_as<std::invoke_result_t<Update&, T&>, void>
    void update(Update update) const {
        if (auto state = state_.lock()) {
            state->state.update(std::move(update));
        }
    }

    template <auto Member, typename Value>
        requires requires(T& current, Value value) { current.*Member = std::move(value); }
    void set_from_input(StateMember<Member>, Value value) const {
        if (auto state = state_.lock(); state && !*state->presenting) {
            state->state.update([value = std::move(value)](T& current) mutable {
                current.*Member = std::move(value);
            });
        }
    }

private:
    std::weak_ptr<detail::MountState<T>> state_;
};

struct CompositeMount {
    Component root;
    iroha::Entity entity = iroha::Entity::None;
    std::function<void()> on_change;
    std::shared_ptr<void> source;
    Subscription subscription;
    std::shared_ptr<bool> presenting = detail::own<bool>(false);

    // UIKit adapters wrap synchronous model-to-native writes in this scope.
    template <typename Present>
    void present(Present&& apply) const {
        struct Restore {
            bool& flag;
            bool previous;
            ~Restore() { flag = previous; }
        };
        const Restore restore{*presenting, std::exchange(*presenting, true)};
        std::invoke(std::forward<Present>(apply));
    }
};

template <typename T>
struct Composite {
    std::optional<std::string> node_id;
    std::function<Component(CompositeContext<T>)> build;
    std::function<void(const T&)> notify;

    [[nodiscard]] Component operator()() const {
        return with(StateSource<T>{});
    }

    [[nodiscard]] Component operator()(const CompositeContext<T>& context) const {
        return with(context.state());
    }

    template <typename Parent, auto Member>
        requires std::same_as<typename detail::MemberValue<decltype(Member)>::type, T>
    [[nodiscard]] Component operator()(const CompositeContext<Parent>& context, StateMember<Member> member) const {
        return with(context.project(member));
    }

    [[nodiscard]] Component with(std::shared_ptr<State<T>> source) const {
        return with(StateSource<T>{std::move(source)});
    }

    [[nodiscard]] Component with(iroha::Entity source) const {
        return with(StateSource<T>{source});
    }

    [[nodiscard]] Component with(StateSource<T> source) const {
        return Node{Mountable{.build = build, .notify = notify, .state = std::move(source)}}.with_id(node_id);
    }

    [[nodiscard]] iroha::Factory<> factory() const { return (*this)().factory(); }

private:
    struct Mountable : detail::RequiredComponent {
        std::function<Component(CompositeContext<T>)> build;
        std::function<void(const T&)> notify;
        StateSource<T> state;

        void build_into(iroha::Entity entity) {
            if (!state) {
                iroha::create_payload<T>(entity, T{});
                state = StateSource<T>{entity};
            }
            auto source = state;
            auto presenting = detail::own<bool>(false);
            auto context = detail::own<detail::MountState<T>>(detail::MountState<T>{source, presenting, entity});
            auto& mounted = iroha::create_payload<CompositeMount>(entity);
            mounted.entity = entity;
            mounted.source = context;
            mounted.presenting = presenting;
            mounted.root = build(CompositeContext<T>{context}).realize(entity, source);
            mounted.subscription = source.subscribe(WholeState<T>{}, [entity, hook = notify](const StateUpdate<T>& update) {
                if (auto* mount = iroha::get<CompositeMount>(entity)) {
                    if (hook) {
                        hook(*update.current);
                    }
                    if (mount->on_change) {
                        mount->present(mount->on_change);
                    }
                }
            });
            if (notify) notify(*source.snapshot());
        }
    };
};

inline Node Node::from_entity(iroha::Entity entity) {
    auto* node = iroha::get<Node>(entity);
    if (!node) throw std::invalid_argument("Entity is not a Clockwork node");
    return *node;
}

[[nodiscard]] inline iroha::Entity find_node(iroha::Entity root, std::string_view node_id) {
    std::vector<iroha::Entity> pending{root};
    while (!pending.empty()) {
        auto entity = pending.back();
        pending.pop_back();
        if (const auto* id = iroha::get<NodeId>(entity); id && id->value == node_id) {
            return entity;
        }
        const auto children = entity.children();
        pending.insert(pending.end(), children.rbegin(), children.rend());
    }
    return iroha::Entity::None;
}

inline Node Node::realize(iroha::Entity parent, const std::any& source) const {
    if (entity_) {
        if (!iroha::is_alive(entity_)) throw std::logic_error("Clockwork node is no longer alive");
        if (parent) iroha::set_parent(entity_, parent);
        return *this;
    }
    return from_entity(factory(parent, source)());
}

inline iroha::Factory<> Node::factory(iroha::Entity parent, const std::any& source) const {
    if (!populate_ || entity_) throw std::logic_error("Clockwork factory requires a node recipe");
    return iroha::Factory<>{.build = [recipe = *this, parent, source](iroha::Entity entity) {
        if (parent) iroha::set_parent(entity, parent);
        auto live = recipe;
        live.entity_ = entity;
        live.node_id.reset();
        live.recipe_.reset();
        iroha::create_payload<Node>(entity, std::move(live));
        if (recipe.node_id) {
            iroha::create_payload<NodeId>(entity, *recipe.node_id);
        }
        recipe.populate_(entity, recipe.recipe_, source);
    }};
}

template <typename T>
void Node::populate(iroha::Entity entity, const std::any& recipe, const std::any& source) {
    constexpr bool clickable = std::same_as<T, Button> || std::same_as<T, IconButton>;
    constexpr bool console = std::same_as<T, TextConsole>;
    constexpr bool rich_text = std::same_as<T, RichText>;
    if (!iroha::find_component_definition<NodeBehavior<T>>()) {
        NodeBehavior<T> behaviors;
        if constexpr (clickable) {
            behaviors.activate = [](const iroha::Component& self) {
                auto* runtime = self.shared<NodeRuntime>();
                if (runtime && !runtime->presenting && self.shared<T>()->enabled) {
                    iroha::emit<Clicked>(self.entity(), {});
                }
            };
        } else if constexpr (requires(const T& node) { node.activate(); }) {
            behaviors.activate = [](const iroha::Component& self) {
                self.shared<T>()->activate();
            };
        }
        if constexpr (requires { behaviors.change; }) {
            behaviors.change = [](const iroha::Component& self, typename NodeBehavior<T>::Value value) {
                auto* runtime = self.shared<NodeRuntime>();
                if (runtime && !runtime->presenting) {
                    iroha::emit<InputChanged<typename NodeBehavior<T>::Value>>(self.entity(), {std::move(value)});
                }
            };
        }
        if constexpr (console) {
            behaviors.submit = [](const iroha::Component& self, std::string text) {
                auto* runtime = self.shared<NodeRuntime>();
                if (runtime && !runtime->presenting && !text.empty()) {
                    iroha::emit<ConsoleSubmitted>(self.entity(), {std::move(text)});
                }
            };
        }
        auto definition = iroha::ComponentDefinition<NodeBehavior<T>>{
            .behaviors = std::move(behaviors),
            .shared = {
                iroha::require_payload<T>([]() -> std::unique_ptr<T> {
                    if constexpr (std::default_initializable<T>) return std::make_unique<T>();
                    throw std::logic_error("Clockwork node requires a recipe");
                }),
                iroha::require_payload<NodeRuntime>()
            }
        };
        if constexpr (rich_text) {
            definition.shared.push_back(iroha::require_payload<RichTextContent>());
        }
        iroha::define(std::move(definition));
    }
    auto& runtime = iroha::create_payload<NodeRuntime>(entity);
    runtime.source = source;
    auto& node = iroha::create_payload<T>(entity, std::any_cast<const T&>(recipe));
    node.owner = entity;
    if constexpr (requires { node.node_id.reset(); }) {
        node.node_id.reset();
    }
    if constexpr (requires { node.layout_sizing; }) {
        if (node.layout_sizing) {
            const auto sizing = *node.layout_sizing;
            node.layout_sizing.reset();
            iroha::create_payload<LayoutSizing>(entity, sizing);
        }
        runtime.subscriptions.push_back(detail::subscribe_entity<LayoutSizing>(entity,
            [entity](const StateUpdate<LayoutSizing>&) { detail::node_changed(entity); }));
    }
    if constexpr (requires { node.visible.reset(); }) {
        if (node.visible) {
            const bool visible = *node.visible;
            node.visible.reset();
            iroha::create_payload<NodePresentation>(entity, NodePresentation{.visible = visible});
        }
        runtime.subscriptions.push_back(detail::subscribe_entity<NodePresentation>(entity,
            [entity](const StateUpdate<NodePresentation>&) { detail::node_changed(entity); }));
    }
    if constexpr (rich_text) {
        if (node.markdown_source) {
            const auto source_text = std::move(*node.markdown_source);
            node.markdown_source.reset();
            iroha::create_payload<RichTextContent>(entity, RichTextContent{.markdown_source = source_text});
        }
    }
    iroha::create_component<NodeBehavior<T>>(entity);
    if constexpr (clickable) {
        node.entity = entity;
        runtime.subscriptions.push_back(detail::listen_entity<Clicked>(entity, [entity](const iroha::Event<Clicked>&) {
            if (auto* component = iroha::find_component<NodeBehavior<T>>(entity)) {
                if (auto click = component->template shared<T>()->on_click) click();
            }
        }));
    }
    if constexpr (console) {
        node.entity = entity;
        runtime.subscriptions.push_back(detail::listen_entity<ConsoleSubmitted>(entity,
            [entity](const iroha::Event<ConsoleSubmitted>& event) {
                if (event.emitter != entity) return;
                if (auto* target = entity.get<TextConsole>()) {
                    if (target->history && (target->input_history.empty()
                        || target->input_history.back() != event.data->text)) {
                        target->input_history.push_back(event.data->text);
                    }
                    if (auto handler = target->submit_handler) handler(event.data->text);
                }
            }));
    }
    if constexpr (requires { typename NodeBehavior<T>::Value; }) {
        using Value = typename NodeBehavior<T>::Value;
        runtime.subscriptions.push_back(detail::listen_entity<InputChanged<Value>>(entity,
            [entity](const iroha::Event<InputChanged<Value>>& event) {
                if (auto* component = iroha::find_component<NodeBehavior<T>>(entity)) {
                    if (auto change = component->template shared<T>()->on_change) change(event.data->value);
                }
            }));
    }
    runtime.subscriptions.push_back(detail::subscribe_entity<T>(entity, [entity](const StateUpdate<T>&) {
        if (auto* current = iroha::get<T>(entity)) {
            current->owner = entity;
            if constexpr (clickable || console) current->entity = entity;
        }
        detail::node_changed(entity);
    }));
    if constexpr (rich_text) {
        runtime.subscriptions.push_back(detail::subscribe_entity<RichTextContent>(entity,
            [entity](const StateUpdate<RichTextContent>&) { detail::node_changed(entity); }));
    }
    if constexpr (requires(T& target) { target.build_into(entity); }) {
        node.build_into(entity);
    }
    if constexpr (requires(T& target) { target.children; }) {
        if constexpr (std::same_as<T, TabsContainer>) {
            if (!entity.component<iroha::ParentOf>()) entity.add<iroha::ParentOf>();
            for (const auto& child : node.children) {
                if (!child.template get_if<Tab>()) throw std::invalid_argument("TabsContainer requires Tab children");
            }
            if (!node.children.empty() && node.selected >= node.children.size()) {
                throw std::invalid_argument("Initial selected tab is out of range");
            }
        }
        for (auto& child : node.children) child = child.realize(entity, source);
    }
    if constexpr (requires(T& target) { target.mount_child(entity, source); }) {
        node.mount_child(entity, source);
    }
    if constexpr (detail::HasFallback<T>) {
        std::size_t depth = 0;
        for (auto* parent = iroha::get<iroha::Parent>(entity); parent && parent->entity;
             parent = iroha::get<iroha::Parent>(*parent->entity)) {
            auto* ancestor = iroha::get<Node>(*parent->entity);
            if (!ancestor || !ancestor->fallback_) break;
            if (++depth >= 32) throw std::logic_error("Clockwork fallback chain exceeds 32 steps");
        }
        (void)node.fallback().realize(entity, source);
    }
    if constexpr (requires(T& target) { target.subscriptions.connect(entity, runtime); }) {
        node.subscriptions.connect(entity, runtime);
    }
}

inline std::shared_ptr<CompositeMount> Node::mount() const {
    if (!composite_) return nullptr;
    if (entity_) {
        return std::shared_ptr<CompositeMount>{std::shared_ptr<void>{}, iroha::get<CompositeMount>(entity_)};
    }
    auto realized = realize();
    auto owner = std::shared_ptr<detail::TreeOwner>(new detail::TreeOwner{realized.entity()});
    return std::shared_ptr<CompositeMount>{owner, iroha::get<CompositeMount>(realized.entity())};
}

}
