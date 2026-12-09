module;

#include <any>
#include <concepts>
#include <deque>
#include <functional>
#include <limits>
#include <memory>
#include <type_traits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

export module clockwork.ui;

export namespace clockwork::ui {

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
};

template <typename Payload>
class Signal {
public:
    Subscription add(std::function<void(const Payload&)> handler) {
        auto entry = detail::own<Handler>(std::move(handler));
        handlers_.push_back(entry);
        return Subscription{std::move(entry)};
    }

    [[nodiscard]] bool empty() {
        std::erase_if(handlers_, [](const auto& handler) { return handler.expired(); });
        return handlers_.empty();
    }

    void deliver(const Payload& payload) {
        std::erase_if(handlers_, [](const auto& handler) { return handler.expired(); });
        const auto listeners = handlers_;
        for (const auto& listener : listeners) {
            if (auto handler = listener.lock()) {
                (*handler)(payload);
            }
        }
    }

private:
    using Handler = std::function<void(const Payload&)>;
    std::vector<std::weak_ptr<Handler>> handlers_;
};

}

export namespace clockwork::ui {

// State and its subscribers run on the owning thread.
template <typename T>
class State {
public:
    explicit State(T initial)
        : State(detail::own<const T>(std::move(initial))) {}

    State(const State&) = delete;
    State& operator=(const State&) = delete;

    [[nodiscard]] std::shared_ptr<const T> snapshot() const { return history_.back(); }
    [[nodiscard]] const auto& history() const { return history_; }

    [[nodiscard]] Subscription subscribe(WholeState<T>,
                                         std::function<void(const StateUpdate<T>&)> handler) {
        return whole_.add(std::move(handler));
    }

    template <auto Member, typename Handler>
    [[nodiscard]] Subscription subscribe(StateMember<Member>, Handler handler) {
        return member_channel(Member).signal.add(std::move(handler));
    }

    void emit(T next) {
        enqueue([value = std::move(next)](const T&) mutable { return std::move(value); });
    }

    template <typename Update>
        requires std::same_as<std::invoke_result_t<Update&, T&>, void>
    void update(Update update) {
        // Apply queued edits to the latest committed snapshot.
        enqueue([update = std::move(update)](const T& current) mutable {
            auto next = current;
            std::invoke(update, next);
            return next;
        });
    }

    template <typename Pointer>
    [[nodiscard]] auto sub(Pointer member);

    template <auto Member>
    [[nodiscard]] auto sub() { return sub(Member); }

private:
    template <typename>
    friend class State;

    template <typename>
    friend class StateProjection;

    using Edit = std::move_only_function<T(const T&)>;

    void enqueue(Edit next) {
        pending_.push_back(std::move(next));
        if (delivering_) {
            return;
        }

        delivering_ = true;
        try {
            while (!pending_.empty()) {
                auto edit = std::move(pending_.front());
                pending_.pop_front();
                auto previous = snapshot();
                auto value = edit(*previous);
                if (*previous == value) {
                    continue;
                }
                auto current = detail::own<const T>(std::move(value));
                publish({std::move(previous), std::move(current)});
            }
        } catch (...) {
            delivering_ = false;
            pending_.clear();
            throw;
        }
        delivering_ = false;
    }

    explicit State(std::shared_ptr<const T> initial) : history_{std::move(initial)} {}

    void publish(const StateUpdate<T>& update) {
        history_.push_back(update.current);
        const auto member_count = members_.size();
        whole_.deliver(update);
        for (std::size_t i = 0; i < member_count; ++i) {
            members_[i]->deliver(update);
        }
    }

    struct Channel {
        std::any selector;
        virtual ~Channel() = default;
        virtual void deliver(const StateUpdate<T>& update) = 0;
    };

    template <typename Pointer>
    struct MemberChannel final : Channel {
        using Value = typename detail::MemberValue<Pointer>::type;
        explicit MemberChannel(Pointer member) : member(member) { this->selector = member; }

        void deliver(const StateUpdate<T>& update) override {
            auto child = projection.lock();
            if (!child && signal.empty()) {
                return;
            }
            const auto& current = (*update.current).*member;
            if (((*update.previous).*member) == current) {
                return;
            }
            if (child && child->snapshot().get() != &current) {
                auto& projected = child->state_;
                projected.publish({projected.snapshot(), std::shared_ptr<const Value>{update.current, &current}});
            }
            signal.deliver(current);
        }

        Pointer member;
        detail::Signal<Value> signal;
        std::weak_ptr<StateProjection<Value>> projection;
    };

    template <typename Pointer>
    MemberChannel<Pointer>& member_channel(Pointer member) {
        if (member == nullptr) {
            throw std::invalid_argument("Clockwork state member selector is null");
        }
        for (auto& channel : members_) {
            const auto* selector = std::any_cast<Pointer>(&channel->selector);
            if (selector && *selector == member) {
                return static_cast<MemberChannel<Pointer>&>(*channel);
            }
        }
        auto channel = std::make_unique<MemberChannel<Pointer>>(member);
        auto& result = *channel;
        members_.push_back(std::move(channel));
        return result;
    }

    std::vector<std::shared_ptr<const T>> history_;
    std::deque<Edit> pending_;
    detail::Signal<StateUpdate<T>> whole_;
    std::vector<std::unique_ptr<Channel>> members_;
    bool delivering_ = false;
};

template <typename T>
class StateProjection {
public:
    [[nodiscard]] auto snapshot() const { return state_.snapshot(); }
    [[nodiscard]] const auto& history() const { return state_.history(); }

    template <typename Selector, typename Handler>
    [[nodiscard]] Subscription subscribe(Selector selector, Handler handler) const {
        return state_.subscribe(selector, std::move(handler));
    }

private:
    template <typename>
    friend class State;

    template <typename>
    friend class StateSource;

    explicit StateProjection(std::shared_ptr<const T> initial) : state_(std::move(initial)) {}

    mutable State<T> state_;
};

template <typename T>
template <typename Pointer>
auto State<T>::sub(Pointer member) {
    auto& channel = member_channel(member);
    using Projection = StateProjection<typename detail::MemberValue<Pointer>::type>;
    auto child = channel.projection.lock();
    if (!child) {
        using Value = typename detail::MemberValue<Pointer>::type;
        auto current = snapshot();
        child = std::shared_ptr<Projection>(
            new Projection(std::shared_ptr<const Value>{current, &((*current).*member)}));
        channel.projection = child;
    }
    return std::shared_ptr<const Projection>{std::move(child)};
}

// A mountable source reads snapshots and routes writes to the owning State.
template <typename T>
class StateSource {
public:
    StateSource() = default;
    explicit StateSource(std::shared_ptr<State<T>> state) : read_(std::move(state)) {}

    explicit operator bool() const { return static_cast<bool>(read_); }

    [[nodiscard]] auto snapshot() const { return read_->snapshot(); }

    [[nodiscard]] Subscription subscribe(WholeState<T> selector,
                                         std::function<void(const StateUpdate<T>&)> handler) const {
        return read_->subscribe(selector, std::move(handler));
    }

    void emit(T next) const {
        if (write_) {
            if constexpr (std::is_move_assignable_v<T>) {
                update([value = std::move(next)](T& current) mutable { current = std::move(value); });
            } else {
                throw std::logic_error("Clockwork projected values must be assignable");
            }
        } else {
            read_->emit(std::move(next));
        }
    }

    template <typename Update>
        requires std::same_as<std::invoke_result_t<Update&, T&>, void>
    void update(Update update) const {
        if (write_) {
            write_(std::move(update));
        } else {
            read_->update(std::move(update));
        }
    }

    template <auto Member>
        requires requires(T& current) { current.*Member = std::move(current.*Member); }
    [[nodiscard]] auto project(StateMember<Member>) const {
        using Value = typename detail::MemberValue<decltype(Member)>::type;
        auto projection = read_->template sub<Member>();
        StateSource<Value> child{std::shared_ptr<State<Value>>{projection, &projection->state_}};
        child.write_ = [parent = *this](typename StateSource<Value>::Edit edit) {
            parent.update([edit = std::move(edit)](T& current) mutable { edit(current.*Member); });
        };
        return child;
    }

private:
    template <typename>
    friend class StateSource;

    using Edit = std::move_only_function<void(T&)>;
    std::shared_ptr<State<T>> read_;
    std::function<void(Edit)> write_;
};

class Component;
struct CompositeMount;

}

namespace clockwork::ui::detail {

struct RequiredComponent {
    // Register through the same map as subscriptions.add and keep the fluent chain.
    template <typename Self, typename Selector, typename Handler>
        requires requires(Self&& target, Selector selector, Handler handler) {
            target.subscriptions.add(selector, std::move(handler));
        }
    decltype(auto) watch(this Self&& target, Selector selector, Handler handler) {
        target.subscriptions.add(selector, std::move(handler));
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
        return std::forward<Self>(target).watch(selector, [](auto& widget, const Value& value) {
            if constexpr (requires { widget.set(value); }) {
                widget.set(value);
            } else {
                widget.set_text(value);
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
};

template <typename T>
concept HasFallback = requires (const T& value) {
    { value.fallback() } -> std::same_as<Component>;
};

struct StateEvent {
    std::any snapshots;
    bool initial = false;
};

template <typename T>
struct MountState {
    StateSource<T> state;
    std::shared_ptr<bool> presenting;
};

}

export namespace clockwork::ui {

template <typename Target>
class ComponentSubscriptions {
public:
    template <typename T, typename Handler>
    void add(WholeState<T>, Handler handler) {
        whole_.emplace_back([handler = std::move(handler)](Target& target, const detail::StateEvent& event) mutable {
            if (const auto* update = std::any_cast<StateUpdate<T>>(&event.snapshots)) {
                if (event.initial) {
                    handler(target, StateUpdate<T>{nullptr, update->current});
                } else {
                    handler(target, *update);
                }
            }
        });
    }

    template <auto Member, typename Handler>
    void add(StateMember<Member>, Handler handler) {
        using Channel = MemberHandlers<Member>;
        for (auto& entry : members_) {
            if (auto* channel = std::any_cast<Channel>(&entry.handlers)) {
                channel->add(std::move(handler));
                return;
            }
        }
        Channel channel;
        channel.add(std::move(handler));
        members_.push_back({std::move(channel), [](std::any& handlers, Target& target,
                                                  const detail::StateEvent& event) {
            std::any_cast<Channel&>(handlers).deliver(target, event);
        }});
    }

    void notify(Target& target, const detail::StateEvent& event) {
        for (auto& handler : whole_) {
            handler(target, event);
        }
        for (auto& member : members_) {
            member.deliver(member.handlers, target, event);
        }
    }

private:
    template <auto Member>
    struct MemberHandlers {
        template <typename T, typename M>
        static T owner(M T::*);

        using StateType = decltype(owner(Member));
        using Value = typename detail::MemberValue<decltype(Member)>::type;
        std::vector<std::function<void(Target&, const Value&)>> handlers;

        template <typename Handler>
        void add(Handler handler) { handlers.emplace_back(std::move(handler)); }

        void deliver(Target& target, const detail::StateEvent& event) {
            const auto* update = std::any_cast<StateUpdate<StateType>>(&event.snapshots);
            if (update && (event.initial || !update->previous ||
                           !((*update->previous).*Member == (*update->current).*Member))) {
                for (auto& handler : handlers) {
                    handler(target, (*update->current).*Member);
                }
            }
        }
    };

    struct MemberEntry {
        std::any handlers;
        void (*deliver)(std::any&, Target&, const detail::StateEvent&);
    };

    std::vector<std::function<void(Target&, const detail::StateEvent&)>> whole_;
    std::vector<MemberEntry> members_;
};

enum class SequenceDirection { horizontal, vertical, zindex };

template <SequenceDirection Direction = SequenceDirection::horizontal>
struct Sequence : detail::RequiredComponent {
    std::vector<Component> children;
    ComponentSubscriptions<Sequence> subscriptions;
    static constexpr SequenceDirection direction = Direction;

    void notify_children(const detail::StateEvent& event);
};

using Row = Sequence<SequenceDirection::horizontal>;
using Column = Sequence<SequenceDirection::vertical>;
using Stack = Sequence<SequenceDirection::zindex>;

enum class SimpleTextStyle {
    normal, strong, emphasized, title, header1, header2, header3, caption, fineprint,
};

struct Separator : detail::RequiredComponent {};

struct Text : detail::RequiredComponent {
    std::string text;
    SimpleTextStyle style = SimpleTextStyle::normal;
    ComponentSubscriptions<Text> subscriptions;

    void set_text(std::string value) { text = std::move(value); }
};

struct Button : detail::RequiredComponent {
    std::string text;
    std::function<void()> on_click;
    bool enabled = true;
    ComponentSubscriptions<Button> subscriptions;

    void activate() const {
        if (enabled && on_click) {
            on_click();
        }
    }
};

enum class Icons { back, forward };

struct IconButton : detail::RequiredComponent {
    Icons icon;
    std::string label;
    std::function<void()> on_click;
    bool enabled = true;
    ComponentSubscriptions<IconButton> subscriptions;

    void activate() const {
        if (enabled && on_click) {
            on_click();
        }
    }
};

template <typename Widget>
struct BooleanControl : detail::RequiredComponent {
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
    float value = 0.0f;
    ComponentSubscriptions<ProgressBar> subscriptions;

    void set(float next) { value = detail::unit_value(next); }
};

struct Slider : detail::RequiredComponent {
    float value = 0.0f;
    std::function<void(float)> on_change;
    ComponentSubscriptions<Slider> subscriptions;

    void set(float next) { value = detail::unit_value(next); }
};

template <typename T = std::string>
struct Input;

template <>
struct Input<std::string> : detail::RequiredComponent {
    std::string value;
    int lines = 1;
    std::function<void(std::string)> on_change;
    ComponentSubscriptions<Input> subscriptions;

    void set(std::string next) { value = std::move(next); }
};

template <typename T>
    requires (std::same_as<T, int> || std::same_as<T, float>)
struct Input<T> : detail::RequiredComponent {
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

template <typename T>
struct Radio : detail::RequiredComponent {
    T value;
    std::string text;
};

// Renderer access to a group without exposing its option value type.
struct RadioBinding {
    const std::string* text = nullptr;
    std::function<bool()> selected;
    std::function<void()> select;
};

struct RadioGroupView {
    const std::vector<Component>* children = nullptr;
    std::function<RadioBinding(const Component&)> bind;
};

class Component {
public:
    template <typename T>
        requires (!std::same_as<T, Component> &&
                  (std::derived_from<T, detail::RequiredComponent> || detail::HasFallback<T>) &&
                  std::copy_constructible<T>)
    Component(const T& value) : value_(value) {
        if constexpr (detail::HasFallback<T>) {
            fallback_ = [](const std::any& stored) {
                return std::any_cast<const T&>(stored).fallback();
            };
        }
        if constexpr (requires(const T& target) {
            { target.radio_group() } -> std::same_as<RadioGroupView>;
        }) {
            radio_group_ = [](const std::any& stored) {
                return std::any_cast<const T&>(stored).radio_group();
            };
        }
        notify_ = [](std::any& stored, const detail::StateEvent& event) {
            auto& target = std::any_cast<T&>(stored);
            if constexpr (requires { target.subscriptions.notify(target, event); }) {
                target.subscriptions.notify(target, event);
            }
            if constexpr (requires { target.notify_children(event); }) {
                target.notify_children(event);
            }
        };
        if constexpr (requires(const T& target) {
            { target.mount() } -> std::same_as<std::shared_ptr<CompositeMount>>;
        }) {
            mount_ = [](const std::any& stored) { return std::any_cast<const T&>(stored).mount(); };
        }
    }

    template <typename T>
    [[nodiscard]] const T* get_if() const noexcept { return std::any_cast<T>(&value_); }

    template <typename T>
    void notify(const StateUpdate<T>& update) { notify(detail::StateEvent{update}); }

    void notify(const detail::StateEvent& event) {
        if (value_.has_value()) {
            notify_(value_, event);
        }
    }

    [[nodiscard]] Component fallback() const {
        if (!fallback_ || !value_.has_value()) {
            throw std::logic_error("Component has no fallback");
        }
        return fallback_(value_);
    }

    [[nodiscard]] std::shared_ptr<CompositeMount> mount() const {
        return mount_ && value_.has_value() ? mount_(value_) : nullptr;
    }

    [[nodiscard]] RadioGroupView radio_group() const {
        return radio_group_ && value_.has_value() ? radio_group_(value_) : RadioGroupView{};
    }

private:
    std::any value_;
    Component (*fallback_)(const std::any&) = nullptr;
    void (*notify_)(std::any&, const detail::StateEvent&);
    std::shared_ptr<CompositeMount> (*mount_)(const std::any&) = nullptr;
    RadioGroupView (*radio_group_)(const std::any&) = nullptr;
};

template <SequenceDirection Direction>
void Sequence<Direction>::notify_children(const detail::StateEvent& event) {
    for (auto& child : children) {
        child.notify(event);
    }
}

template <typename T>
struct RadioGroup : detail::RequiredComponent {
    T value;
    std::vector<Component> children;
    std::function<void(T)> on_change;
    ComponentSubscriptions<RadioGroup> subscriptions;

    void set(T next) { value = std::move(next); }

    void notify_children(const detail::StateEvent& event) {
        for (auto& child : children) {
            child.notify(event);
        }
    }

    [[nodiscard]] RadioGroupView radio_group() const {
        return {&children, [this](const Component& child) -> RadioBinding {
            const auto* option = child.get_if<Radio<T>>();
            if (!option) {
                return {};
            }
            return {&option->text,
                    [this, option] { return value == option->value; },
                    [this, option] {
                        if (value != option->value && on_change) {
                            auto change = on_change;
                            change(option->value);
                        }
                    }};
        }};
    }
};

namespace detail {

// Copies get independent components while a mounted child keeps a stable identity.
class SlotChild {
public:
    SlotChild() = default;

    template <typename T>
        requires (!std::same_as<std::remove_cvref_t<T>, SlotChild> && std::constructible_from<Component, T>)
    SlotChild(T&& child) : child_(own<Component>(std::forward<T>(child))), needs_initial_update_(true) {}

    SlotChild(const SlotChild& other)
        : child_(other.child_ ? own<Component>(*other.child_) : nullptr),
          needs_initial_update_(other.needs_initial_update_) {}
    SlotChild(SlotChild&&) noexcept = default;
    SlotChild& operator=(SlotChild&&) noexcept = default;
    SlotChild& operator=(const SlotChild& other) { return *this = SlotChild(other); }

    [[nodiscard]] std::shared_ptr<const Component> operator()() const { return child_; }

    void notify(const StateEvent& event) {
        if (child_) {
            if (std::exchange(needs_initial_update_, false) && !event.initial) {
                child_->notify(StateEvent{event.snapshots, true});
            } else {
                child_->notify(event);
            }
        }
    }

private:
    std::shared_ptr<Component> child_;
    bool needs_initial_update_ = false;
};

}

struct Slot : detail::RequiredComponent {
    detail::SlotChild child;
    ComponentSubscriptions<Slot> subscriptions;

    [[nodiscard]] bool empty() const { return !child(); }
    void clear() { child = {}; }
    void set_child(Component next) { child = std::move(next); }

    void notify_children(const detail::StateEvent& event) { child.notify(event); }
};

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

    [[nodiscard]] Component with(StateSource<T> source) const {
        return Mountable{.build = build, .notify = notify, .state = std::move(source)};
    }

private:
    struct Mountable : detail::RequiredComponent {
        std::function<Component(CompositeContext<T>)> build;
        std::function<void(const T&)> notify;
        StateSource<T> state;

        [[nodiscard]] std::shared_ptr<CompositeMount> mount() const {
            auto source = state ? state : StateSource<T>{detail::own<State<T>>(T{})};
            auto presenting = detail::own<bool>(false);
            auto context = detail::own<detail::MountState<T>>(detail::MountState<T>{source, presenting});
            auto mounted = detail::own<CompositeMount>(
                CompositeMount{
                    .root = build(CompositeContext<T>{context}),
                    .source = std::move(context),
                    .presenting = std::move(presenting),
                });
            auto deliver = [weak = std::weak_ptr<CompositeMount>{mounted}, hook = notify](const StateUpdate<T>& update) {
                if (auto mount = weak.lock()) {
                    mount->root.notify(update);
                    if (hook) {
                        hook(*update.current);
                    }
                    if (mount->on_change) {
                        mount->present(mount->on_change);
                    }
                }
            };
            mounted->subscription = source.subscribe(WholeState<T>{}, deliver);
            deliver({nullptr, source.snapshot()});
            return mounted;
        }
    };
};

}
