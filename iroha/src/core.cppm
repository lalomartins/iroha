module;

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <compare>
#include <concepts>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeindex>
#include <utility>
#include <variant>
#include <vector>

export module iroha:core;

export namespace iroha {

class Component;
template <typename T> class Trait;
template <typename T> struct OwnedPayload;
template <typename Signature> class Behavior;
template <typename T> struct Event;
template <typename T> struct PayloadChanged;
template <typename T> using StateEvent = Event<PayloadChanged<T>>;
using ObserverId = std::uint64_t;

class Entity {
public:
    constexpr Entity() = default;
    constexpr explicit Entity(std::uint32_t value) : value_(value) {}

    [[nodiscard]] constexpr std::uint32_t value() const { return value_; }
    constexpr explicit operator bool() const { return value_ != 0; }
    constexpr auto operator<=>(const Entity&) const = default;

    static const Entity None;
    [[nodiscard]] static Entity create();
    [[nodiscard]] static Entity create(Entity world);
    [[nodiscard]] static Entity create_named(Entity world, std::string_view name);
    [[nodiscard]] bool is_alive() const;
    bool destroy() const;
    bool destroy_tree() const;

    template <typename T, typename... Args>
    T& emplace(Args&&... args) const;

    template <typename T>
    T* get() const;

    template <typename C, typename... T>
    const Component& add(OwnedPayload<T>... payloads) const;

    template <typename C>
    const Component* component() const;

    template <typename T>
    [[nodiscard]] std::optional<T> trait() const;

    template <typename C>
    bool remove() const;

    void set_parent(Entity parent, bool propagate = true) const;
    void clear_parent() const;
    void set_child(Entity child, bool propagate = true) const;
    [[nodiscard]] std::span<const Entity> children() const;

    template <typename T>
    ObserverId listen(Behavior<void(const Event<T>&)> observer) const;

    template <typename T>
    ObserverId observe(Behavior<void(const StateEvent<T>&)> observer) const;

    bool unobserve(ObserverId id) const;

    template <typename T>
    void emit(T data) const;

    template <typename T>
        requires std::copy_constructible<T>
    void emit_state(T payload) const;

    template <typename T>
        requires std::copy_constructible<T>
    void set(const T& payload) const;

    template <typename T, typename Edit>
        requires std::copy_constructible<T> && std::invocable<Edit&, T&>
    void update(Edit edit) const;

    template <typename T>
    std::remove_cvref_t<T>& add(T&& payload) const;

    void set_world(Entity world) const;
    [[nodiscard]] Entity world() const;

private:
    std::uint32_t value_ = 0;
};

inline constexpr Entity Entity::None{};

namespace detail {

template <typename... T>
struct AlephEqualityFields {};

// Standard container equality can be declared even when comparing its contents would fail.
template <typename T, typename A>
auto aleph_equality_fields(std::vector<T, A>*) -> AlephEqualityFields<T>;

template <typename T>
auto aleph_equality_fields(std::optional<T>*) -> AlephEqualityFields<T>;

template <typename L, typename R>
auto aleph_equality_fields(std::pair<L, R>*) -> AlephEqualityFields<L, R>;

template <typename K, typename V, typename C, typename A>
auto aleph_equality_fields(std::map<K, V, C, A>*) -> AlephEqualityFields<K, V>;

template <typename K, typename V, typename C, typename A>
auto aleph_equality_fields(std::multimap<K, V, C, A>*) -> AlephEqualityFields<K, V>;

template <typename T, typename... Seen>
consteval bool aleph_payload_comparable() {
    using Value = std::remove_cv_t<T>;
    if constexpr ((std::same_as<Value, Seen> || ...)) {
        // Recursive Payloads can occur through a vector of children.
        return true;
    } else if constexpr (requires { aleph_equality_fields(static_cast<Value*>(nullptr)); }) {
        using Fields = decltype(aleph_equality_fields(static_cast<Value*>(nullptr)));
        return []<typename... Field>(AlephEqualityFields<Field...>) {
            return (aleph_payload_comparable<Field, Seen..., Value>() && ...);
        }(Fields{});
    } else {
        return requires(const Value& left, const Value& right) {
            { left == right } -> std::convertible_to<bool>;
        };
    }
}

}

using ComponentId = std::uint64_t;

template <typename R, typename... Args>
class Behavior<R(Args...)> {
public:
    Behavior() = default;

    template <typename F>
        requires (!std::same_as<std::remove_cvref_t<F>, Behavior>)
            && std::constructible_from<std::function<R(Args...)>, F>
    Behavior(F&& function) : function_(std::forward<F>(function)) {}

    R operator()(Args... args) const {
        return function_(std::forward<Args>(args)...);
    }

    explicit operator bool() const { return static_cast<bool>(function_); }

private:
    std::function<R(Args...)> function_;
};

class Component {
public:
    struct Lifecycle {
        Behavior<void(const Component&)> initialize;
        Behavior<void(const Component&)> destroy;
        Behavior<void(const Component&)> load;
        Behavior<void(const Component&)> unload;
    };

    Component(Entity entity, std::type_index type, std::optional<ComponentId> id)
        : entity_(entity), type_(type), id_(id) {}

    Entity entity() const { return entity_; }
    std::type_index type() const { return type_; }
    std::optional<ComponentId> id() const { return id_; }

    template <typename T>
    [[nodiscard]] std::optional<T> trait() const { return entity_.trait<T>(); }

    template <typename T>
    T* get() const;

    template <typename T>
    T* shared() const;

    template <auto Member, typename... Args>
    decltype(auto) call(Args&&... args) const;

    template <typename T>
    ObserverId observe(Behavior<void(const StateEvent<T>&)> observer) const;

    template <typename T, typename Edit>
        requires std::copy_constructible<T> && std::invocable<Edit&, T&>
    void update(Edit edit) const;

    [[nodiscard]] Entity world() const;
    void set_world(Entity world) const;

private:
    Entity entity_;
    std::type_index type_;
    std::optional<ComponentId> id_;
};

namespace detail {

template <auto Member> struct TraitMethod;

template <typename T, typename R, typename... Args, R(T::*Member)(Args...)>
struct TraitMethod<Member> {
    using Type = T;
    using Function = Behavior<R(const Component&, Args...)>;
};

template <typename T, typename R, typename... Args, R(T::*Member)(Args...) const>
struct TraitMethod<Member> {
    using Type = T;
    using Function = Behavior<R(const Component&, Args...)>;
};

struct TraitProvider {
    std::type_index component;
    std::weak_ptr<const void> lifetime;
};

std::optional<TraitProvider> find_trait(Entity entity, std::type_index trait);
Entity world_trait_entity(Entity entity);
const Component* find_component(Entity entity, std::type_index type);
const void* find_trait_method(std::type_index component, std::type_index trait, std::type_index method);

}

template <typename T>
class Trait {
public:
    [[nodiscard]] Entity entity() const { return entity_; }
    [[nodiscard]] bool is_alive() const {
        return provider_ && !provider_->lifetime.expired() && entity_.is_alive();
    }

protected:
    template <auto Member, typename... Args>
    decltype(auto) call(Args&&... args) const {
        using Method = detail::TraitMethod<Member>;
        static_assert(std::same_as<typename Method::Type, T>);
        if (!is_alive()) {
            throw std::logic_error("Trait provider is no longer attached");
        }
        const auto* component = detail::find_component(entity_, provider_->component);
        const auto* function = static_cast<const typename Method::Function*>(
            detail::find_trait_method(provider_->component, typeid(T), typeid(Method)));
        if (!component || !function) throw std::logic_error("Trait behavior is not bound");
        return (*function)(*component, std::forward<Args>(args)...);
    }

private:
    friend class Entity;
    template <typename Value, auto Getter, auto Setter> friend class Property;
    Entity entity_;
    std::optional<detail::TraitProvider> provider_;
};

template <typename Value, auto Getter, auto Setter = nullptr>
class Property {
    using Owner = typename detail::TraitMethod<Getter>::Type;

    static consteval bool valid_setter() {
        if constexpr (Setter == nullptr) return true;
        else return std::same_as<Owner, typename detail::TraitMethod<Setter>::Type>
            && std::invocable<decltype(Setter), Owner&, Value>;
    }

    static_assert(Getter != nullptr && std::is_invocable_r_v<Value, decltype(Getter), Owner&>);
    static_assert(!std::is_reference_v<Value>, "A Property reads a value");
    static_assert(valid_setter(), "Property setter must accept the value on the same Trait");

public:
    explicit Property(const Trait<Owner>& binding) : binding_(binding) {
        static_assert(std::is_aggregate_v<Owner>, "Traits with Properties must be aggregates");
    }
    Property(const Property&) = default;
    Property& operator=(const Property&) = delete;

    [[nodiscard]] Value get() const { return binding_.template call<Getter>(); }
    operator Value() const { return get(); }

    const Property& operator=(Value value) const requires (Setter != nullptr) {
        binding_.template call<Setter>(std::move(value));
        return *this;
    }

private:
    Trait<Owner> binding_;
};

template <typename Contract>
const Contract& component_behaviors();

class TraitImplementation {
public:
    explicit TraitImplementation(std::type_index trait) : trait_(trait) {}

    std::type_index trait() const { return trait_; }
    bool matches(std::type_index component) const { return !component_ || *component_ == component; }

    const void* method(std::type_index key) const {
        auto found = methods_.find(key);
        return found == methods_.end() ? nullptr : found->second.get();
    }

protected:
    template <auto Method, typename Contract, typename Callable>
    void store_binding(Callable&& callable) {
        if (!matches(typeid(Contract))) throw std::invalid_argument("Trait bindings use different Component types");
        component_ = typeid(Contract);
        using Function = typename detail::TraitMethod<Method>::Function;
        auto function = std::make_shared<Function>(std::forward<Callable>(callable));
        if (!methods_.emplace(typeid(detail::TraitMethod<Method>), std::move(function)).second) {
            throw std::invalid_argument("Duplicate Trait method binding");
        }
    }

    template <auto Method, auto Member, typename Contract, typename Signature>
    void bind_member(Behavior<Signature> Contract::*) {
        using Function = typename detail::TraitMethod<Method>::Function;
        static_assert(std::same_as<Function, Behavior<Signature>>,
            "Trait method and Component Behavior signatures must match (with Component self)");
        static_assert(Method != nullptr && Member != nullptr);
        store_binding<Method, Contract>([](const Component& self, auto&&... args) -> decltype(auto) {
            return self.template call<Member>(std::forward<decltype(args)>(args)...);
        });
    }

    template <auto Method, auto Group, auto Member, typename Contract, typename Fields, typename Signature>
    void bind_member(Fields Contract::*, Behavior<Signature> Fields::*) {
        static_assert(std::same_as<typename detail::TraitMethod<Method>::Function, Behavior<Signature>>,
            "Trait method and Component Behavior signatures must match (with Component self)");
        static_assert(Method != nullptr && Group != nullptr && Member != nullptr);
        store_binding<Method, Contract>([](const Component& self, auto&&... args) -> decltype(auto) {
            return ((component_behaviors<Contract>().*Group).*Member)(self, std::forward<decltype(args)>(args)...);
        });
    }

private:
    std::type_index trait_;
    std::optional<std::type_index> component_;
    std::map<std::type_index, std::shared_ptr<const void>> methods_;
};

template <typename T>
class TraitBuilder : public TraitImplementation {
public:
    TraitBuilder() : TraitImplementation(typeid(T)) {
        static_assert(std::derived_from<T, Trait<T>>);
    }

    template <auto Method, auto Member>
    TraitBuilder& bind() {
        static_assert(std::same_as<typename detail::TraitMethod<Method>::Type, T>);
        bind_member<Method, Member>(Member);
        return *this;
    }

    template <auto Method, auto Group, auto Member>
    TraitBuilder& bind() {
        static_assert(std::same_as<typename detail::TraitMethod<Method>::Type, T>);
        bind_member<Method, Group, Member>(Group, Member);
        return *this;
    }
};

template <typename T>
[[nodiscard]] TraitBuilder<T> implement() { return {}; }

template <typename C>
void implement(typename C::Implementation implementation) {
    C::aleph_install(std::move(implementation));
}

// Keep initialization local to the caller's explicit startup sequence. A failed
// entry point cannot safely repeat registration work that it already performed.
template <auto Entry>
void initialize_module() {
    static const auto failure = []() -> std::exception_ptr {
        try {
            Entry();
            return {};
        } catch (...) {
            return std::current_exception();
        }
    }();
    if (failure) std::rethrow_exception(failure);
}

template <typename T>
struct WorldTrait : Trait<T> {};

template <typename T>
std::optional<T> Entity::trait() const {
    static_assert(std::derived_from<T, Trait<T>>);
    constexpr bool world_scoped = std::derived_from<T, WorldTrait<T>>;
    using Base = std::conditional_t<world_scoped, WorldTrait<T>, Trait<T>>;
    const auto provider_entity = world_scoped ? detail::world_trait_entity(*this) : *this;
    auto provider = detail::find_trait(provider_entity, typeid(T));
    if (!provider) return std::nullopt;
    Base binding;
    binding.entity_ = provider_entity;
    binding.provider_ = std::move(provider);
    // Aggregate members initialize from the already-bound base.
    if constexpr (std::is_aggregate_v<T> && requires { T{std::move(binding)}; }) {
        return T{std::move(binding)};
    } else {
        T result{};
        static_cast<Base&>(result) = std::move(binding);
        return result;
    }
}

class RequiredPayload {
public:
    using Copier = std::shared_ptr<void>(*)(const void*);

    template <typename T>
    static std::shared_ptr<void> copy(const void* value) {
        if constexpr (std::copy_constructible<T>) {
            return std::make_shared<T>(*static_cast<const T*>(value));
        } else {
            throw std::logic_error("Payload cannot be copied");
        }
    }

    template <typename T>
    RequiredPayload(std::in_place_type_t<T>, std::function<std::unique_ptr<T>()> factory)
        : type_(typeid(T)), construct_([factory = std::move(factory)] {
            return std::shared_ptr<T>(factory());
        }), copier_(&copy<T>) {}

    std::type_index type() const { return type_; }
    std::shared_ptr<void> construct() const { return construct_(); }
    Copier copier() const { return copier_; }

private:
    std::type_index type_;
    std::function<std::shared_ptr<void>()> construct_;
    Copier copier_;
};

template <typename T>
RequiredPayload require_payload() {
    return {std::in_place_type<T>, std::function<std::unique_ptr<T>()>{
        [] { return std::make_unique<T>(); }
    }};
}

// Factories return owning unique_ptrs, including for immovable payloads.
template <typename T>
RequiredPayload require_payload(std::function<std::unique_ptr<T>()> factory) {
    return {std::in_place_type<T>, std::move(factory)};
}

template <typename Contract>
struct ComponentDefinition {
    Contract behaviors;
    std::vector<RequiredPayload> shared;
    std::vector<RequiredPayload> owned;
    Component::Lifecycle on;
    std::vector<TraitImplementation> implements;
};

template <typename T>
struct OwnedPayload {
    std::unique_ptr<T> value;
};

template <typename T>
[[nodiscard]] OwnedPayload<std::remove_cvref_t<T>> owned(T&& value) {
    using Payload = std::remove_cvref_t<T>;
    return {std::make_unique<Payload>(std::forward<T>(value))};
}

struct Parent {
    std::optional<Entity> entity;
    bool propagate = true;
    bool operator==(const Parent&) const = default;
};

struct Children {
    std::vector<Entity> entities;
    bool operator==(const Children&) const = default;
};

// The built-in component types provide the corresponding shared payloads.
struct ChildOf {};
struct ParentOf {};
struct WrapperOf {};

struct Child {
    Entity entity = Entity::None;
    bool operator==(const Child&) const = default;
};

void set_parent(Entity child, Entity parent, bool propagate = true);
void clear_parent(Entity child);
void set_child(Entity wrapper, Entity child, bool propagate = true);
[[nodiscard]] std::span<const Entity> children_of(Entity parent);
bool destroy_tree(Entity root);

struct EntityRegistry : Trait<EntityRegistry> {
    [[nodiscard]] static EntityRegistry attach(Entity entity);
    static bool detach(Entity entity);

    void insert(std::string_view name, Entity entity) const { call<&EntityRegistry::insert>(name, entity); }
    [[nodiscard]] Entity find(std::string_view name) const { return call<&EntityRegistry::find>(name); }
};

template <typename T>
struct Event {
    Entity emitter;
    Entity receiver;
    std::shared_ptr<const T> data;
    std::shared_ptr<bool> propagation_stopped;

    void stop_propagation() const {
        if (propagation_stopped) *propagation_stopped = true;
    }
};

template <typename T>
struct PayloadChanged {
    std::shared_ptr<const T> previous;
    std::shared_ptr<const T> current;
};

struct Observers {
    using Handler = Behavior<void(Entity, Entity, const std::shared_ptr<const void>&, const std::shared_ptr<bool>&)>;
    struct Entry {
        ObserverId id;
        std::type_index type;
        Handler handler;
        std::optional<ComponentId> component_id;
    };
    std::vector<std::shared_ptr<Entry>> entries;
    ObserverId next_id = 1;
};

struct Observable {};

struct HistoryEntry {
    std::string path;
    Entity entity = Entity::None;
    bool operator==(const HistoryEntry&) const = default;
};

struct HistoryState {
    std::vector<HistoryEntry> entries;
    [[nodiscard]] std::optional<HistoryEntry> current() const {
        if (entries.empty()) return std::nullopt;
        return entries.back();
    }
    bool operator==(const HistoryState&) const = default;
};

struct History : Trait<History> {
    [[nodiscard]] static History attach(Entity entity);
    static bool detach(Entity entity);

    void push(HistoryEntry entry) const { call<&History::push>(std::move(entry)); }
    void pop() const { call<&History::pop>(); }
    void replace(HistoryEntry entry) const { call<&History::replace>(std::move(entry)); }
    [[nodiscard]] HistoryState inspect() const { return call<&History::inspect>(); }
    [[nodiscard]] std::optional<HistoryEntry> get_current() const { return call<&History::get_current>(); }

    Property<HistoryState, &History::inspect> state{*this};
    Property<std::optional<HistoryEntry>, &History::get_current> current{*this};
};

// Elapsed world time is independent of any particular calendar or wall clock.
using WorldTime = std::chrono::duration<double, std::milli>;
using WorldTimestamp = std::chrono::sys_time<WorldTime>;
using TickerId = std::uint64_t;

struct Tick {
    TickerId id;
    WorldTime time;
};

struct TimeScaleChanged {
    double previous_scale;
    double scale;
    bool was_paused;
    bool paused;
};

using AlarmBehavior = Behavior<void(WorldTime)>;

struct WorldInit {
    std::optional<WorldTimestamp> epoch;
    double time_scale = 1.0;
    bool paused = false;
};

template <typename... Args>
struct Factory;

struct World : WorldTrait<World> {
    static const Factory<WorldInit> factory;
    [[nodiscard]] static Entity create(WorldInit init = {});
};

struct WorldClock : WorldTrait<WorldClock> {
    [[nodiscard]] static WorldClock attach(Entity entity);
    static bool detach(Entity entity);

    [[nodiscard]] WorldTime now() const { return call<&WorldClock::now>(); }
    [[nodiscard]] std::optional<WorldTimestamp> get_timestamp() const { return call<&WorldClock::get_timestamp>(); }
    [[nodiscard]] double get_time_scale() const { return call<&WorldClock::get_time_scale>(); }
    [[nodiscard]] bool is_paused() const { return call<&WorldClock::is_paused>(); }
    [[nodiscard]] std::optional<WorldTimestamp> get_epoch() const { return call<&WorldClock::get_epoch>(); }
    void set_time_scale(double value) const { call<&WorldClock::set_time_scale>(value); }
    void set_paused(bool value) const { call<&WorldClock::set_paused>(value); }
    void set_epoch(std::optional<WorldTimestamp> value) const { call<&WorldClock::set_epoch>(value); }
    void advance(WorldTime wall_elapsed) const { call<&WorldClock::advance>(wall_elapsed); }
    TickerId create_ticker(WorldTime resolution, WorldTime offset = {}) const {
        return call<&WorldClock::create_ticker>(resolution, offset);
    }
    TickerId subscribe_ticker(WorldTime resolution, WorldTime offset, Behavior<void(const Event<Tick>&)> handler) const {
        return call<&WorldClock::subscribe_ticker>(resolution, offset, std::move(handler));
    }
    TickerId ticker(WorldTime resolution, WorldTime offset, Behavior<void(const Event<Tick>&)> handler) const {
        return subscribe_ticker(resolution, offset, std::move(handler));
    }
    TickerId ticker(WorldTime resolution, Behavior<void(const Event<Tick>&)> handler) const {
        return ticker(resolution, {}, std::move(handler));
    }
    bool release_ticker(TickerId id) const { return call<&WorldClock::release_ticker>(id); }
    void schedule_alarm(WorldTime deadline, AlarmBehavior handler) const {
        call<&WorldClock::schedule_alarm>(deadline, std::move(handler));
    }
    void alarm(WorldTime deadline, AlarmBehavior handler) const { schedule_alarm(deadline, std::move(handler)); }
    void alarm(WorldTimestamp deadline, AlarmBehavior handler) const;
    void alarm(WorldTime deadline, Behavior<void()> handler) const;
    void alarm(WorldTimestamp deadline, Behavior<void()> handler) const;
    void timer(WorldTime delay, AlarmBehavior handler) const;
    void timer(WorldTime delay, Behavior<void()> handler) const;

    Property<WorldTime, &WorldClock::now> elapsed{*this};
    Property<std::optional<WorldTimestamp>, &WorldClock::get_timestamp> timestamp{*this};
    Property<double, &WorldClock::get_time_scale, &WorldClock::set_time_scale> time_scale{*this};
    Property<bool, &WorldClock::is_paused, &WorldClock::set_paused> paused{*this};
    Property<std::optional<WorldTimestamp>, &WorldClock::get_epoch, &WorldClock::set_epoch> epoch{*this};
};

}

export namespace std {
template <>
struct hash<iroha::Entity> {
    constexpr size_t operator()(iroha::Entity entity) const noexcept {
        return entity.value();
    }
};
}

namespace iroha::detail {

struct WorldComponent {};

struct WorldRef {
    Entity entity = Entity::None;
    bool operator==(const WorldRef&) const = default;
};

struct EntityRegistryComponent {
    Behavior<void(const Component&, std::string_view, Entity)> insert;
    Behavior<Entity(const Component&, std::string_view)> find;
};

struct EntityRegistryState {
    std::map<std::string, Entity, std::less<>> entities;
};

struct HistoryComponent {
    Behavior<void(const Component&, HistoryEntry)> push;
    Behavior<void(const Component&)> pop;
    Behavior<void(const Component&, HistoryEntry)> replace;
    Behavior<HistoryState(const Component&)> inspect;
    Behavior<std::optional<HistoryEntry>(const Component&)> current;
};

struct WorldClockState {
    WorldTime elapsed{};
    double time_scale = 1.0;
    bool paused = false;
    std::optional<WorldTimestamp> epoch;
};

struct WorldClockComponent {
    Behavior<WorldTime(const Component&)> now;
    Behavior<std::optional<WorldTimestamp>(const Component&)> timestamp;
    Behavior<void(const Component&, WorldTime)> advance;
    Behavior<void(const Component&, double)> set_time_scale;
    Behavior<void(const Component&, bool)> set_paused;
    Behavior<void(const Component&, std::optional<WorldTimestamp>)> set_epoch;
    Behavior<TickerId(const Component&, WorldTime, WorldTime)> create_ticker;
    Behavior<bool(const Component&, TickerId)> release_ticker;
    Behavior<void(const Component&, WorldTime, AlarmBehavior)> alarm;
    Behavior<double(const Component&)> time_scale;
    Behavior<bool(const Component&)> paused;
    Behavior<std::optional<WorldTimestamp>(const Component&)> epoch;
    Behavior<TickerId(const Component&, WorldTime, WorldTime, Behavior<void(const Event<Tick>&)>)> ticker;
};


constexpr unsigned index_bits = 20;
constexpr std::uint32_t index_mask = (std::uint32_t{1} << index_bits) - 1;
constexpr std::uint32_t max_generation = std::numeric_limits<std::uint32_t>::max() >> index_bits;

struct Slot {
    std::uint32_t generation = 1;
    std::uint32_t next_free = 0;
    bool live = false;
};

class EntityHandles {
public:
    Entity allocate() {
        std::lock_guard lock(mutex_);
        std::uint32_t index;
        if (free_) {
            index = free_;
            free_ = slots_[index].next_free;
        } else {
            if (slots_.size() > index_mask) {
                throw std::overflow_error("Entity handles exhausted");
            }
            index = static_cast<std::uint32_t>(slots_.size());
            slots_.emplace_back();
        }
        Slot& slot = slots_[index];
        slot.live = true;
        return Entity{(slot.generation << index_bits) | index};
    }

    bool alive(Entity entity) {
        std::lock_guard lock(mutex_);
        return alive_locked(entity);
    }

    void release(Entity entity) {
        std::lock_guard lock(mutex_);
        if (!alive_locked(entity)) {
            return;
        }
        auto index = entity.value() & index_mask;
        Slot& slot = slots_[index];
        slot.live = false;
        // Retire the slot permanently when its generation is exhausted.
        if (slot.generation < max_generation) {
            ++slot.generation;
            slot.next_free = free_;
            free_ = index;
        }
    }

private:
    bool alive_locked(Entity entity) const {
        auto index = entity.value() & index_mask;
        return index != 0 && index < slots_.size() && slots_[index].live
            && slots_[index].generation == (entity.value() >> index_bits);
    }

    std::mutex mutex_;
    std::vector<Slot> slots_{1};
    std::uint32_t free_ = 0;
};

EntityHandles handles;
std::atomic<ComponentId> next_component_id{1};

std::uint64_t allocate_id(std::atomic<std::uint64_t>& next_id, const char* exhaustion) {
    auto id = next_id.load(std::memory_order_relaxed);
    do {
        if (id == std::numeric_limits<std::uint64_t>::max()) {
            throw std::overflow_error(exhaustion);
        }
    } while (!next_id.compare_exchange_weak(id, id + 1, std::memory_order_relaxed));
    return id;
}

using PayloadKey = std::pair<Entity, std::optional<ComponentId>>;
using PayloadTable = std::map<PayloadKey, std::shared_ptr<void>>;



struct Definition {
    std::shared_ptr<const void> definition;
    const std::vector<RequiredPayload>* shared;
    const std::vector<RequiredPayload>* owned;
    const Component::Lifecycle* on;
    const std::vector<TraitImplementation>* traits;
};


auto& payloads() {
    static std::map<std::type_index, PayloadTable> tables;
    return tables;
}

auto& payload_copiers() {
    static std::map<std::type_index, RequiredPayload::Copier> copiers;
    return copiers;
}

auto& definitions() {
    static std::map<std::type_index, Definition> registry;
    return registry;
}
using ComponentKey = std::pair<Entity, std::type_index>;
struct ComponentKeyOrder {
    using is_transparent = void;
    bool operator()(const ComponentKey& a, const ComponentKey& b) const { return a < b; }
    bool operator()(const ComponentKey& a, Entity b) const { return a.first < b; }
    bool operator()(Entity a, const ComponentKey& b) const { return a < b.first; }
};
struct ComponentInstance {
    Component component;
    std::shared_ptr<const void> trait_lifetime;
    bool destroying = false;
};
std::map<ComponentKey, ComponentInstance, ComponentKeyOrder> components;

const TraitImplementation* trait_implementation(std::type_index component, std::type_index trait) {
    const auto& traits = *definitions().at(component).traits;
    auto found = std::ranges::find(traits, trait, &TraitImplementation::trait);
    return found == traits.end() ? nullptr : &*found;
}

std::optional<TraitProvider> find_trait(Entity entity, std::type_index trait) {
    if (!handles.alive(entity)) return std::nullopt;
    for (auto it = components.lower_bound(entity); it != components.end() && it->first.first == entity; ++it) {
        if (trait_implementation(it->first.second, trait)) {
            return TraitProvider{it->first.second, it->second.trait_lifetime};
        }
    }
    return std::nullopt;
}

bool is_world(Entity entity) {
    // World identity is local even though the public World Trait lookup follows a link.
    return find_trait(entity, typeid(World)).has_value();
}

Entity world_trait_entity(Entity entity) {
    return is_world(entity) ? entity : entity.world();
}

const void* find_trait_method(std::type_index component, std::type_index trait, std::type_index method) {
    auto implementation = trait_implementation(component, trait);
    return implementation ? implementation->method(method) : nullptr;
}

void require_alive(Entity entity) {
    if (!handles.alive(entity)) {
        throw std::invalid_argument("Entity is not alive");
    }
}

void* get_payload(Entity entity, std::type_index type, std::optional<ComponentId> id) {
    if (!handles.alive(entity)) {
        return nullptr;
    }
    auto table = payloads().find(type);
    if (table == payloads().end()) {
        return nullptr;
    }
    auto entry = table->second.find({entity, id});
    return entry == table->second.end() ? nullptr : entry->second.get();
}

void erase_payloads(Entity entity, std::optional<ComponentId> id) {
    for (auto& [type, table] : payloads()) {
        table.erase({entity, id});
    }
}

void erase_shared_payload(Entity entity, std::type_index type) {
    auto table = payloads().find(type);
    if (table == payloads().end()) return;
    auto entry = table->second.find({entity, std::nullopt});
    if (entry == table->second.end()) return;
    auto value = std::move(entry->second);
    table->second.erase(entry);
}

void* create_shared_payload(Entity entity, std::type_index type,
                            const std::function<std::shared_ptr<void>()>& construct) {
    require_alive(entity);
    auto& table = payloads()[type];
    PayloadKey key{entity, std::nullopt};
    if (table.contains(key)) {
        throw std::logic_error("Entity already has this shared Payload");
    }
    auto value = construct();
    auto* result = value.get();
    table.emplace(key, std::move(value));
    return result;
}

void register_payload(std::type_index type, RequiredPayload::Copier copier) {
    payloads().try_emplace(type);
    payload_copiers().try_emplace(type, copier);
}

bool is_payload_registered(std::type_index type) {
    return payloads().contains(type);
}

void register_definition(std::type_index type, Definition definition) {
    if (definitions().contains(type)) {
        throw std::logic_error("Component type already registered");
    }
    std::set<std::type_index> traits;
    for (const auto& implementation : *definition.traits) {
        if (!implementation.matches(type) || !traits.emplace(implementation.trait()).second) {
            throw std::invalid_argument("Invalid or duplicate Trait implementation");
        }
    }
    for (const auto* requirements : {definition.shared, definition.owned}) {
        std::set<std::type_index> types;
        for (const auto& requirement : *requirements) {
            if (!types.emplace(requirement.type()).second) {
                throw std::invalid_argument("Duplicate Payload requirement");
            }
        }
    }
    for (const auto* requirements : {definition.shared, definition.owned}) {
        for (const auto& requirement : *requirements) {
            register_payload(requirement.type(), requirement.copier());
        }
    }
    definitions().emplace(type, std::move(definition));
}

const void* find_component_definition(std::type_index type) {
    auto entry = definitions().find(type);
    return entry == definitions().end() ? nullptr : entry->second.definition.get();
}

const Component::Lifecycle* component_lifetime(std::type_index type) {
    auto entry = definitions().find(type);
    return entry == definitions().end() ? nullptr : entry->second.on;
}

void erase_owned_observers(Entity entity, ComponentId id) {
    if (auto* observers = static_cast<Observers*>(get_payload(entity, typeid(Observers), std::nullopt))) {
        std::erase_if(observers->entries, [id](const auto& entry) { return entry->component_id == id; });
    }
}

const Component& create_component(Entity entity, std::type_index type,
    std::vector<std::pair<std::type_index, std::shared_ptr<void>>> supplied = {}) {
    require_alive(entity);
    if (components.contains({entity, type})) {
        throw std::logic_error("Entity already has this Component");
    }
    const auto& definition = definitions().at(type);
    std::set<std::type_index> supplied_types;
    for (const auto& [payload_type, value] : supplied) {
        if (!value || !supplied_types.insert(payload_type).second
            || std::ranges::none_of(*definition.owned, [payload_type](const RequiredPayload& requirement) {
                return requirement.type() == payload_type;
            })) {
            throw std::invalid_argument("Supplied payload must match a distinct owned requirement");
        }
    }
    std::optional<ComponentId> id;
    if (!definition.owned->empty()) {
        id = allocate_id(next_component_id, "Component IDs exhausted");
    }

    // Record only newly inserted payloads, so existing shared data survives failure.
    std::vector<std::pair<PayloadTable*, PayloadKey>> created;
    created.reserve(definition.shared->size() + definition.owned->size());
    auto create_payloads = [&](const std::vector<RequiredPayload>& requirements,
                               std::optional<ComponentId> component_id) {
        PayloadKey key{entity, component_id};
        for (const auto& requirement : requirements) {
            auto& table = payloads().at(requirement.type());
            if (table.contains(key)) {
                continue;
            }
            auto seed = component_id ? std::ranges::find_if(supplied, [&](const auto& entry) {
                return entry.first == requirement.type();
            }) : supplied.end();
            auto value = seed == supplied.end() ? requirement.construct() : std::move(seed->second);
            if (!value) {
                throw std::runtime_error("Payload constructor returned null");
            }
            table.emplace(key, std::move(value));
            created.emplace_back(&table, key);
        }
    };
    bool inserted = false;
    try {
        create_payloads(*definition.shared, std::nullopt);
        create_payloads(*definition.owned, id);
        for (const auto& implementation : *definition.traits) {
            if (find_trait(entity, implementation.trait())) {
                throw std::logic_error("Entity already has a provider for this Trait");
            }
        }
        ComponentInstance instance{Component{entity, type, id}};
        if (!definition.traits->empty()) instance.trait_lifetime = std::make_shared<bool>();
        auto entry = components.emplace(std::pair{entity, type}, std::move(instance));
        inserted = entry.second;
        if (!inserted) {
            throw std::logic_error("Entity already has this Component");
        }
        if (definition.on && definition.on->initialize) {
            definition.on->initialize(entry.first->second.component);
        }
        return components.at({entity, type}).component;
    } catch (...) {
        if (inserted) {
            if (id) erase_owned_observers(entity, *id);
            components.erase({entity, type});
        }
        for (auto& [table, key] : created) {
            table->erase(key);
        }
        throw;
    }
}

const Component* find_component(Entity entity, std::type_index type) {
    if (!handles.alive(entity)) {
        return nullptr;
    }
    auto entry = components.find({entity, type});
    return entry == components.end() ? nullptr : &entry->second.component;
}

bool destroy_component(Entity entity, std::type_index type) {
    auto entry = components.find({entity, type});
    if (entry == components.end() || entry->second.destroying) {
        return false;
    }
    entry->second.destroying = true;
    std::exception_ptr failure;
    if (const auto* on = component_lifetime(type); on && on->destroy) {
        try {
            on->destroy(entry->second.component);
        } catch (...) {
            failure = std::current_exception();
        }
    }
    auto current = components.find({entity, type});
    if (current != components.end()) {
        if (auto id = current->second.component.id()) {
            erase_owned_observers(entity, *id);
            erase_payloads(entity, id);
        }
        components.erase(current);
    }
    if (failure) {
        std::rethrow_exception(failure);
    }
    return true;
}

std::move_only_function<void()> detach_hierarchy(Entity entity);
std::optional<Entity> propagated_parent(Entity entity);
void register_hierarchy();

std::deque<std::move_only_function<void()>> emissions;
std::deque<std::move_only_function<void()>> continuations;
bool delivering = false;

void drain_emissions() {
    if (delivering) {
        return;
    }
    delivering = true;
    try {
        while (!emissions.empty() || !continuations.empty()) {
            auto& pending = emissions.empty() ? continuations : emissions;
            auto next = std::move(pending.front());
            pending.pop_front();
            next();
        }
    } catch (...) {
        emissions.clear();
        continuations.clear();
        delivering = false;
        throw;
    }
    delivering = false;
}

void enqueue_emission(std::move_only_function<void()> operation) {
    emissions.push_back(std::move(operation));
    drain_emissions();
}

// Continue a multi-step operation only after reactions to its previous step settle.
void enqueue_continuation(std::move_only_function<void()> operation) {
    continuations.push_back(std::move(operation));
    drain_emissions();
}

Observers* active_observers(Entity entity) {
    if (!find_component(entity, typeid(Observable))) {
        return nullptr;
    }
    return static_cast<Observers*>(get_payload(entity, typeid(Observers), std::nullopt));
}

bool is_observed(Entity emitter, std::type_index type, std::optional<ComponentId> id = {}) {
    std::set<Entity> visited;
    for (auto receiver = std::optional<Entity>{emitter};
         receiver && handles.alive(*receiver) && visited.insert(*receiver).second;
         receiver = id ? std::nullopt : propagated_parent(*receiver)) {
        auto* observers = active_observers(*receiver);
        if (observers && std::ranges::any_of(observers->entries, [type, id](const auto& entry) {
            return entry->type == type && entry->component_id == id;
        })) {
            return true;
        }
    }
    return false;
}

void publish(Entity emitter, std::type_index type, std::shared_ptr<const void> data,
    std::optional<ComponentId> id = {}) {
    std::set<Entity> visited;
    auto stopped = std::make_shared<bool>(false);
    for (Entity receiver = emitter; handles.alive(receiver) && visited.insert(receiver).second;) {
        auto* observers = active_observers(receiver);
        if (observers) {
            auto entries = observers->entries;
            for (const auto& entry : entries) {
                if (!handles.alive(receiver)) {
                    break;
                }
                if (entry->type == type && entry->component_id == id) {
                    entry->handler(emitter, receiver, data, stopped);
                }
            }
        }
        if (id || *stopped) break;
        auto parent = propagated_parent(receiver);
        if (!parent) {
            break;
        }
        receiver = *parent;
    }
}

void replace_payload(Entity entity, std::type_index type, std::shared_ptr<void> replacement,
    std::optional<ComponentId> id = {}) {
    require_alive(entity);
    auto& entry = payloads().at(type).at({entity, id});
    entry = std::move(replacement);
}

ObserverId add_observer(Entity entity, std::type_index type, Observers::Handler handler,
    std::optional<ComponentId> component_id = {}) {
    require_alive(entity);
    if (!find_component(entity, typeid(Observable))) {
        create_component(entity, typeid(Observable));
    }
    auto* observers = active_observers(entity);
    if (observers->next_id == std::numeric_limits<ObserverId>::max()) {
        throw std::overflow_error("Observer IDs exhausted");
    }
    auto id = observers->next_id++;
    observers->entries.push_back(std::make_shared<Observers::Entry>(Observers::Entry{
        id, type, std::move(handler), component_id
    }));
    return id;
}

}

export namespace iroha {

void init_module();

EntityRegistry EntityRegistry::attach(Entity entity) {
    if (auto current = entity.trait<EntityRegistry>()) return *current;
    entity.add<detail::EntityRegistryComponent>();
    return entity.trait<EntityRegistry>().value();
}

bool EntityRegistry::detach(Entity entity) {
    return entity.remove<detail::EntityRegistryComponent>();
}

History History::attach(Entity entity) {
    if (auto current = entity.trait<History>()) return *current;
    entity.add<detail::HistoryComponent>();
    return entity.trait<History>().value();
}

bool History::detach(Entity entity) {
    return entity.remove<detail::HistoryComponent>();
}

WorldClock WorldClock::attach(Entity entity) {
    if (!detail::is_world(entity)) throw std::invalid_argument("WorldClock requires a World entity");
    if (auto current = entity.trait<WorldClock>()) return *current;
    entity.add<detail::WorldClockComponent>();
    return entity.trait<WorldClock>().value();
}

bool WorldClock::detach(Entity entity) {
    return entity.remove<detail::WorldClockComponent>();
}

Entity create_entity() {
    init_module();
    return detail::handles.allocate();
}

bool is_alive(Entity entity) {
    return detail::handles.alive(entity);
}

bool destroy_entity(Entity entity) {
    if (!is_alive(entity)) {
        return false;
    }
    for (auto entry = detail::components.lower_bound(entity);
         entry != detail::components.end() && entry->first.first == entity; ++entry) {
        if (entry->second.destroying) {
            return false;
        }
    }
    std::exception_ptr failure;
    for (;;) {
        auto entry = detail::components.lower_bound(entity);
        while (entry != detail::components.end() && entry->first.first == entity
            && entry->second.destroying) {
            ++entry;
        }
        if (entry == detail::components.end() || entry->first.first != entity) {
            break;
        }
        try {
            detail::destroy_component(entity, entry->first.second);
        } catch (...) {
            if (!failure) failure = std::current_exception();
        }
    }
    if (!is_alive(entity)) {
        if (failure) std::rethrow_exception(failure);
        return true;
    }
    auto notify_hierarchy = detail::detach_hierarchy(entity);
    std::erase_if(detail::components, [entity](const auto& entry) {
        return entry.first.first == entity;
    });
    detail::handles.release(entity);
    for (auto& [type, table] : detail::payloads()) {
        for (;;) {
            auto entry = table.lower_bound({entity, std::nullopt});
            if (entry == table.end() || entry->first.first != entity) break;
            // Payload destructors may release other entities. Run them outside map erasure.
            auto value = std::move(entry->second);
            table.erase(entry);
        }
    }
    notify_hierarchy();
    if (failure) {
        std::rethrow_exception(failure);
    }
    return true;
}

template <typename T, typename... Args>
T& create_payload(Entity entity, Args&&... args) {
    detail::register_payload(typeid(T), &RequiredPayload::copy<T>);
    return *static_cast<T*>(detail::create_shared_payload(entity, typeid(T), [&] {
        return std::shared_ptr<T>(new T(std::forward<Args>(args)...));
    }));
}

template <typename T>
std::remove_cvref_t<T>& Entity::add(T&& payload) const {
    return iroha::create_payload<std::remove_cvref_t<T>>(*this, std::forward<T>(payload));
}

template <typename T>
void register_payload() {
    detail::register_payload(typeid(T), &RequiredPayload::copy<T>);
}

template <typename T>
bool is_payload_registered() {
    init_module();
    return detail::is_payload_registered(typeid(T));
}

template <typename T>
T* get(Entity entity, std::optional<ComponentId> id = std::nullopt) {
    return static_cast<T*>(detail::get_payload(entity, typeid(T), id));
}

template <typename T>
T* Component::get() const {
    return id_ ? iroha::get<T>(entity_, id_) : nullptr;
}

template <typename T>
T* Component::shared() const {
    return iroha::get<T>(entity_);
}

template <typename Contract>
void define(ComponentDefinition<Contract> definition) {
    auto stored = std::shared_ptr<const ComponentDefinition<Contract>>(
        new ComponentDefinition<Contract>(std::move(definition)));
    detail::register_definition(typeid(Contract), {
        stored, &stored->shared, &stored->owned, &stored->on, &stored->implements
    });
}

template <typename Contract>
const ComponentDefinition<Contract>* find_component_definition() {
    init_module();
    return static_cast<const ComponentDefinition<Contract>*>(
        detail::find_component_definition(typeid(Contract)));
}

template <typename Contract>
const Contract& component_behaviors() {
    auto definition = find_component_definition<Contract>();
    if (!definition) {
        throw std::out_of_range("Component type is not registered");
    }
    return definition->behaviors;
}

template <auto Member, typename... Args>
decltype(auto) Component::call(Args&&... args) const {
    return [&]<typename Contract, typename Signature>(Behavior<Signature> Contract::* behavior) -> decltype(auto) {
        static_assert(Member != nullptr, "Component::call requires a non-null behavior member");
        if (type() != typeid(Contract)) {
            throw std::invalid_argument("Behavior contract does not match Component type");
        }
        return (component_behaviors<Contract>().*behavior)(*this, std::forward<Args>(args)...);
    }(Member);
}

template <typename Contract, typename... T>
const Component& create_component(Entity entity, OwnedPayload<T>... payloads) {
    return detail::create_component(entity, typeid(Contract),
        {{typeid(T), std::shared_ptr<void>{std::move(payloads.value)}}...});
}

template <typename Contract>
const Component* find_component(Entity entity) {
    return detail::find_component(entity, typeid(Contract));
}

template <typename Contract>
bool destroy_component(Entity entity) {
    return detail::destroy_component(entity, typeid(Contract));
}

void register_entity(Entity world, std::string_view name, Entity entity) {
    const auto registry = world.trait<EntityRegistry>();
    if (!registry) {
        throw std::invalid_argument("Entity has no EntityRegistry");
    }
    registry->insert(name, entity);
}

[[nodiscard]] Entity find_entity(Entity world, std::string_view name) {
    const auto registry = world.trait<EntityRegistry>();
    return registry ? registry->find(name) : Entity::None;
}

Entity get_world(Entity entity) {
    const auto* reference = get<detail::WorldRef>(entity);
    return reference && detail::is_world(reference->entity) ? reference->entity : Entity::None;
}

void set_world(Entity entity, Entity world) {
    detail::require_alive(entity);
    if (auto* reference = get<detail::WorldRef>(entity)) {
        reference->entity = world;
    } else if (world) {
        create_payload<detail::WorldRef>(entity, world);
    }
}

Entity Entity::world() const {
    return iroha::get_world(*this);
}

void Entity::set_world(Entity world) const {
    iroha::set_world(*this, world);
}

Entity Component::world() const {
    return entity_.world();
}

void Component::set_world(Entity world) const {
    entity_.set_world(world);
}

}

namespace iroha::detail {

[[nodiscard]] Entity clone_tree_in_world(Entity source, Entity world, Entity parent) {
    require_alive(source);
    if (is_world(source)) throw std::invalid_argument("Cannot clone a World");
    const auto copy = Entity::create(world);
    try {
        for (auto& [type, table] : payloads()) {
            if (type == typeid(Parent) || type == typeid(Children) || type == typeid(Child) ||
                type == typeid(WorldRef) || type == typeid(Observers)) continue;
            auto entry = table.find({source, std::nullopt});
            if (entry != table.end()) {
                auto value = payload_copiers().at(type)(entry->second.get());
                table.emplace(PayloadKey{copy, std::nullopt}, std::move(value));
            }
        }

        std::vector<std::type_index> types;
        for (const auto& [key, instance] : components) {
            if (key.first == source && key.second != typeid(ChildOf) && key.second != typeid(Observable)) {
                types.push_back(key.second);
            }
        }
        for (auto type : types) create_component(copy, type);

        // Snapshot before creating the independent descendants.
        const auto children = children_of(source);
        const std::vector<Entity> descendants(children.begin(), children.end());
        for (auto child : descendants) {
            (void)clone_tree_in_world(child, world, copy);
        }
        if (parent) copy.set_parent(parent, false);
        return copy;
    } catch (...) {
        copy.destroy_tree();
        throw;
    }
}

}

export namespace iroha {

// Clone shared data and descendants, recreating component-owned runtime data.
// The clone retains its source's World reference and starts unparented.
[[nodiscard]] Entity clone_tree(Entity source) {
    return detail::clone_tree_in_world(source, source.world(), Entity::None);
}

// Build in the destination's World and attach only after the copy is complete.
[[nodiscard]] Entity clone_tree(Entity source, Entity parent) {
    detail::require_alive(source);
    detail::require_alive(parent);
    for (auto ancestor = std::optional<Entity>{parent}; ancestor;) {
        if (*ancestor == source) throw std::invalid_argument("Cannot clone into the source hierarchy");
        const auto* link = ancestor->get<Parent>();
        ancestor = link ? link->entity : std::nullopt;
    }

    const auto world = detail::world_trait_entity(parent);
    return detail::clone_tree_in_world(source, world, parent);
}

// The same construction behavior can populate a new or existing entity.
template <typename... Args>
struct Factory {
    Behavior<void(Entity, Args...)> build;

    Entity operator()(Args... args) const {
        auto entity = create_entity();
        try {
            return apply(entity, std::forward<Args>(args)...);
        } catch (...) {
            destroy_tree(entity);
            throw;
        }
    }

    Entity apply(Entity entity, Args... args) const {
        detail::require_alive(entity);
        build(entity, std::forward<Args>(args)...);
        detail::require_alive(entity);
        return entity;
    }
};

template <typename T>
ObserverId listen(Entity entity, Behavior<void(const Event<T>&)> observer) {
    if (!observer) {
        throw std::invalid_argument("Observer needs a Behavior");
    }
    return detail::add_observer(entity, typeid(T),
        [observer = std::move(observer)](Entity emitter, Entity receiver,
            const std::shared_ptr<const void>& data, const std::shared_ptr<bool>& stopped) {
            observer(Event<T>{emitter, receiver, std::static_pointer_cast<const T>(data), stopped});
        });
}

template <typename T>
ObserverId observe(Entity entity, Behavior<void(const StateEvent<T>&)> observer) {
    return listen<PayloadChanged<T>>(entity, std::move(observer));
}

template <typename T>
ObserverId Component::observe(Behavior<void(const StateEvent<T>&)> observer) const {
    if (!get<T>()) throw std::invalid_argument("Component has no owned Payload of this type");
    if (!observer) throw std::invalid_argument("Observer needs a Behavior");
    return detail::add_observer(entity(), typeid(PayloadChanged<T>),
        [component_id = id(), observer = std::move(observer)](Entity emitter, Entity receiver,
            const std::shared_ptr<const void>& data, const std::shared_ptr<bool>& stopped) {
            if (iroha::get<T>(emitter, component_id)) {
                observer(StateEvent<T>{emitter, receiver,
                    std::static_pointer_cast<const PayloadChanged<T>>(data), stopped});
            }
        }, id());
}

bool unobserve(Entity entity, ObserverId id) {
    auto* observers = get<Observers>(entity);
    return observers && std::erase_if(observers->entries, [id](const auto& entry) {
        return entry->id == id;
    }) != 0;
}

}

namespace iroha::detail {

template <typename T>
const T& current_payload(Entity entity, std::optional<ComponentId> id = {}) {
    auto* current = iroha::get<T>(entity, id);
    if (!current) {
        throw std::invalid_argument("No Payload of this type at the requested key");
    }
    return *current;
}

template <typename T>
void commit(Entity entity, const T& previous, std::shared_ptr<T> next, std::optional<ComponentId> id = {}) {
    auto previous_snapshot = std::shared_ptr<const T>(new const T(previous));
    auto current_snapshot = std::shared_ptr<const T>(new const T(*next));
    auto change = std::make_shared<const PayloadChanged<T>>(PayloadChanged<T>{
        std::move(previous_snapshot), std::move(current_snapshot)
    });
    replace_payload(entity, typeid(T), std::move(next), id);
    publish(entity, typeid(PayloadChanged<T>), std::move(change), id);
}

template <typename T>
void set_payload(Entity entity, std::shared_ptr<T> next, std::optional<ComponentId> id = {}) {
    const auto& previous = current_payload<T>(entity, id);
    const auto& candidate = *next;
    if constexpr (requires { { previous == candidate } -> std::convertible_to<bool>; }) {
        if (previous == candidate) {
            return;
        }
    }
    if (is_observed(entity, typeid(PayloadChanged<T>), id)) {
        commit(entity, previous, std::move(next), id);
    } else {
        replace_payload(entity, typeid(T), std::move(next), id);
    }
}

template <typename T, typename Edit>
void update_payload(Entity entity, std::optional<ComponentId> id, Edit edit) {
    current_payload<T>(entity, id);
    enqueue_emission([entity, id, edit = std::move(edit)]() mutable {
        if (!is_alive(entity) || (id && !iroha::get<T>(entity, id))) return;
        auto next = std::shared_ptr<T>(new T(current_payload<T>(entity, id)));
        std::invoke(edit, *next);
        if (id && !iroha::get<T>(entity, id)) return;
        set_payload(entity, std::move(next), id);
    });
}

}

export namespace iroha {

// Run a Behavior after the current queue of events and their reactions settles.
void after_events(Behavior<void()> continuation) {
    if (!continuation) throw std::invalid_argument("Missing continuation Behavior");
    detail::enqueue_continuation([continuation = std::move(continuation)] { continuation(); });
}

template <typename T>
void emit(Entity entity, T data) {
    detail::require_alive(entity);
    auto event = std::shared_ptr<const T>(new const T(std::move(data)));
    detail::enqueue_emission([entity, event = std::move(event)] {
        if (is_alive(entity)) detail::publish(entity, typeid(T), event);
    });
}

template <typename T>
    requires std::copy_constructible<T>
void emit_state(Entity entity, T payload) {
    detail::current_payload<T>(entity);
    auto next = std::shared_ptr<T>(new T(std::move(payload)));
    detail::enqueue_emission([entity, next = std::move(next)] {
        if (is_alive(entity)) detail::commit(entity, detail::current_payload<T>(entity), next);
    });
}

template <typename T>
    requires std::copy_constructible<T>
void set(Entity entity, const T& payload) {
    if (std::addressof(detail::current_payload<T>(entity)) == std::addressof(payload)) {
        return;
    }
    auto next = std::shared_ptr<T>(new T(payload));
    detail::enqueue_emission([entity, next = std::move(next)] {
        if (is_alive(entity)) detail::set_payload(entity, next);
    });
}

template <typename T, typename Edit>
    requires std::copy_constructible<T> && std::invocable<Edit&, T&>
void update(Entity entity, Edit edit) {
    detail::update_payload<T>(entity, {}, std::move(edit));
}

template <typename T, typename Edit>
    requires std::copy_constructible<T> && std::invocable<Edit&, T&>
void Component::update(Edit edit) const {
    if (!id()) throw std::invalid_argument("Component has no owned Payloads");
    detail::update_payload<T>(entity(), id(), std::move(edit));
}

}

export namespace iroha {

Entity Entity::create() {
    return iroha::create_entity();
}

void push_history(Entity entity, HistoryEntry entry) {
    const auto history = entity.trait<History>();
    if (!history) throw std::invalid_argument("Entity has no History");
    history->push(std::move(entry));
}

void pop_history(Entity entity) {
    const auto history = entity.trait<History>();
    if (!history) throw std::invalid_argument("Entity has no History");
    history->pop();
}

void replace_history(Entity entity, HistoryEntry entry) {
    const auto history = entity.trait<History>();
    if (!history) throw std::invalid_argument("Entity has no History");
    history->replace(std::move(entry));
}

[[nodiscard]] HistoryState inspect_history(Entity entity) {
    const auto history = entity.trait<History>();
    if (!history) throw std::invalid_argument("Entity has no History");
    return history->state.get();
}

Entity Entity::create(Entity world) {
    auto entity = create();
    try {
        entity.set_world(world);
        return entity;
    } catch (...) {
        entity.destroy();
        throw;
    }
}

Entity Entity::create_named(Entity world, std::string_view name) {
    auto entity = create(world);
    try {
        iroha::register_entity(world, name, entity);
        return entity;
    } catch (...) {
        entity.destroy();
        throw;
    }
}

bool Entity::is_alive() const {
    return iroha::is_alive(*this);
}

bool Entity::destroy() const {
    return iroha::destroy_entity(*this);
}

template <typename T, typename... Args>
T& Entity::emplace(Args&&... args) const {
    return iroha::create_payload<T>(*this, std::forward<Args>(args)...);
}

template <typename T>
T* Entity::get() const {
    return iroha::get<T>(*this);
}

template <typename C, typename... T>
const Component& Entity::add(OwnedPayload<T>... payloads) const {
    return iroha::create_component<C>(*this, std::move(payloads)...);
}

template <typename C>
const Component* Entity::component() const {
    return iroha::find_component<C>(*this);
}

template <typename C>
bool Entity::remove() const {
    return iroha::destroy_component<C>(*this);
}

template <typename T>
ObserverId Entity::listen(Behavior<void(const Event<T>&)> observer) const {
    return iroha::listen<T>(*this, std::move(observer));
}

template <typename T>
ObserverId Entity::observe(Behavior<void(const StateEvent<T>&)> observer) const {
    return iroha::observe<T>(*this, std::move(observer));
}

bool Entity::unobserve(ObserverId id) const {
    return iroha::unobserve(*this, id);
}

template <typename T>
void Entity::emit(T data) const {
    iroha::emit<T>(*this, std::move(data));
}

template <typename T>
    requires std::copy_constructible<T>
void Entity::emit_state(T payload) const {
    iroha::emit_state<T>(*this, std::move(payload));
}

template <typename T>
    requires std::copy_constructible<T>
void Entity::set(const T& payload) const {
    iroha::set<T>(*this, payload);
}

template <typename T, typename Edit>
    requires std::copy_constructible<T> && std::invocable<Edit&, T&>
void Entity::update(Edit edit) const {
    iroha::update<T>(*this, std::move(edit));
}

}

namespace iroha::detail {

struct ClockTicker {
    TickerId id;
    WorldTime resolution;
    WorldTime offset;
    double occurrence;
    std::size_t references = 1;
};

struct ClockDeadline {
    WorldTime time;
    std::variant<ClockTicker, AlarmBehavior> action;
};

struct ClockSchedule {
    Entity owner = Entity::None;
    std::vector<ClockDeadline> deadlines;
    std::vector<ObserverId> subscriptions;
    std::deque<WorldTime> pending_advances;
    bool advancing = false;
    ClockSchedule() = default;
    ClockSchedule(const ClockSchedule&) = delete;
    ClockSchedule& operator=(const ClockSchedule&) = delete;
    ~ClockSchedule() {
        for (auto id : subscriptions) unobserve(owner, id);
    }
};

std::atomic<TickerId> next_ticker_id{1};

bool valid_time(WorldTime value) {
    return std::isfinite(value.count()) && value >= WorldTime::zero();
}

Entity clock_entity(Entity entity) { return entity; }
Entity clock_entity(const Component& component) { return component.entity(); }

template <typename T>
concept ClockSource = requires(const T& clock) {
    { clock_entity(clock) } -> std::same_as<Entity>;
};

WorldClock clock_access(ClockSource auto const& source) {
    const auto clock = clock_entity(source).template trait<WorldClock>();
    if (!clock) throw std::invalid_argument("Entity has no WorldClock");
    return *clock;
}

WorldTime ticker_deadline(const ClockTicker& ticker) {
    return WorldTime{std::fma(ticker.occurrence, ticker.resolution.count(), ticker.offset.count())};
}

TickerId create_clock_ticker(const Component& self, WorldTime resolution, WorldTime offset) {
    if (!valid_time(resolution) || resolution == WorldTime::zero() || !valid_time(offset)) {
        throw std::invalid_argument("Ticker requires a positive finite resolution and nonnegative offset");
    }
    auto& schedule = *self.get<ClockSchedule>();
    auto elapsed = self.get<WorldClockState>()->elapsed;
    for (auto& entry : schedule.deadlines) {
        if (auto* ticker = std::get_if<ClockTicker>(&entry.action);
            ticker && ticker->resolution == resolution && ticker->offset == offset) {
            if (ticker->references == std::numeric_limits<std::size_t>::max()) {
                throw std::overflow_error("Ticker references exhausted");
            }
            ++ticker->references;
            return ticker->id;
        }
    }
    ClockTicker ticker{allocate_id(next_ticker_id, "Ticker IDs exhausted"), resolution, offset, 0};
    if (offset <= elapsed) {
        ticker.occurrence = std::floor((elapsed - offset) / resolution) + 1;
    }
    auto deadline = ticker_deadline(ticker);
    // Rounding at an exact boundary must not reissue that boundary.
    if (deadline <= elapsed) {
        ++ticker.occurrence;
        deadline = ticker_deadline(ticker);
    }
    if (!valid_time(deadline) || deadline <= elapsed) {
        throw std::overflow_error("Ticker interval exceeds clock precision");
    }
    schedule.deadlines.push_back({deadline, ticker});
    return ticker.id;
}

bool release_clock_ticker(const Component& self, TickerId id) {
    auto& deadlines = self.get<ClockSchedule>()->deadlines;
    const auto entry = std::ranges::find_if(deadlines, [id](const auto& deadline) {
        const auto* ticker = std::get_if<ClockTicker>(&deadline.action);
        return ticker && ticker->id == id;
    });
    if (entry == deadlines.end()) return false;
    if (--std::get<ClockTicker>(entry->action).references == 0) deadlines.erase(entry);
    return true;
}

void schedule_clock_alarm(const Component& self, WorldTime deadline, AlarmBehavior handler) {
    if (!valid_time(deadline) || deadline < self.get<WorldClockState>()->elapsed || !handler) {
        throw std::invalid_argument("Alarm requires a Behavior and a finite deadline at or after now");
    }
    self.get<ClockSchedule>()->deadlines.push_back({deadline, std::move(handler)});
}

// Each crossed deadline gets a turn in the existing event queue. This lets
// observers and alarms schedule more work before the next deadline is processed.
struct ClockAdvance {
    Component clock;
    WorldTime end;
    bool complete = false;
    ~ClockAdvance() {
        if (!complete) {
            if (auto* schedule = clock.get<ClockSchedule>()) {
                schedule->advancing = false;
                schedule->pending_advances.clear();
            }
        }
    }
};

void advance_deadline(const std::shared_ptr<ClockAdvance>& run);

void begin_clock_advance(const std::shared_ptr<ClockAdvance>& run, WorldTime wall_elapsed) {
    auto* state = run->clock.get<WorldClockState>();
    if (!state) return;
    run->end = state->elapsed;
    if (!state->paused) run->end += wall_elapsed * state->time_scale;
    if (!valid_time(run->end)) throw std::overflow_error("WorldClock time overflow");
    advance_deadline(run);
}

void finish_clock_advance(const std::shared_ptr<ClockAdvance>& run, ClockSchedule& schedule) {
    if (schedule.pending_advances.empty()) {
        schedule.advancing = false;
        run->complete = true;
    } else {
        auto next = schedule.pending_advances.front();
        schedule.pending_advances.pop_front();
        enqueue_continuation([run, next] { begin_clock_advance(run, next); });
    }
}

void advance_deadline(const std::shared_ptr<ClockAdvance>& run) {
    auto* state = run->clock.get<WorldClockState>();
    auto* schedule = run->clock.get<ClockSchedule>();
    if (!state || !schedule) return;
    if (state->paused || state->time_scale == 0) {
        finish_clock_advance(run, *schedule);
        return;
    }

    auto next = std::min_element(schedule->deadlines.begin(), schedule->deadlines.end(),
        [](const ClockDeadline& left, const ClockDeadline& right) { return left.time < right.time; });
    if (next == schedule->deadlines.end() || next->time > run->end) {
        state->elapsed = run->end;
        finish_clock_advance(run, *schedule);
        return;
    }

    const auto deadline = next->time;
    if (auto* ticker = std::get_if<ClockTicker>(&next->action)) {
        auto event = std::make_shared<const Tick>(Tick{ticker->id, deadline});
        auto following = *ticker;
        ++following.occurrence;
        auto following_deadline = ticker_deadline(following);
        if (!valid_time(following_deadline) || following_deadline <= deadline) {
            throw std::overflow_error("Ticker interval exceeds clock precision");
        }
        *ticker = following;
        next->time = following_deadline;
        state->elapsed = deadline;
        publish(run->clock.entity(), typeid(Tick), std::move(event));
    } else {
        auto handler = std::move(std::get<AlarmBehavior>(next->action));
        schedule->deadlines.erase(next);
        state->elapsed = deadline;
        handler(deadline);
    }
    enqueue_continuation([run] { advance_deadline(run); });
}

void advance_world_clock(const Component& self, WorldTime wall_elapsed) {
    if (!valid_time(wall_elapsed)) throw std::invalid_argument("Invalid elapsed wall time");
    if (wall_elapsed == WorldTime::zero()) return;
    enqueue_emission([self, wall_elapsed] {
        auto* schedule = self.get<ClockSchedule>();
        if (!schedule) return;
        if (schedule->advancing) {
            schedule->pending_advances.push_back(wall_elapsed);
            return;
        }
        auto run = std::shared_ptr<ClockAdvance>(new ClockAdvance{self, {}});
        schedule->advancing = true;
        begin_clock_advance(run, wall_elapsed);
    });
}

void validate_time_scale(double scale) {
    if (!std::isfinite(scale) || scale < 0) throw std::invalid_argument("Invalid world time scale");
}

void validate_epoch(std::optional<WorldTimestamp> epoch) {
    if (epoch && !std::isfinite(epoch->time_since_epoch().count())) {
        throw std::invalid_argument("Invalid WorldClock epoch");
    }
}

void change_clock_speed(const Component& self, double scale, bool paused) {
    validate_time_scale(scale);
    auto& state = *self.get<WorldClockState>();
    if (state.time_scale == scale && state.paused == paused) return;
    TimeScaleChanged event{state.time_scale, scale, state.paused, paused};
    state.time_scale = scale;
    state.paused = paused;
    emit<TimeScaleChanged>(self.entity(), event);
}

TickerId subscribe_clock_ticker(const Component& self, WorldTime resolution, WorldTime offset,
                               Behavior<void(const Event<Tick>&)> handler) {
    if (!handler) throw std::invalid_argument("Ticker needs a Behavior");
    const auto entity = self.entity();
    const auto id = create_clock_ticker(self, resolution, offset);
    auto& schedule = *self.get<ClockSchedule>();
    ObserverId observer = 0;
    try {
        observer = listen<Tick>(entity, [entity, id, handler = std::move(handler)](const Event<Tick>& event) {
            if (event.emitter == entity && event.data->id == id) handler(event);
        });
        schedule.subscriptions.push_back(observer);
    } catch (...) {
        if (observer) unobserve(entity, observer);
        release_clock_ticker(self, id);
        throw;
    }
    return id;
}

}

export namespace iroha {

WorldTime now(detail::ClockSource auto const& clock) {
    return detail::clock_access(clock).elapsed.get();
}

std::optional<WorldTimestamp> timestamp(detail::ClockSource auto const& clock) {
    return detail::clock_access(clock).timestamp.get();
}

void advance_clock(detail::ClockSource auto const& clock, WorldTime wall_elapsed) {
    detail::clock_access(clock).advance(wall_elapsed);
}

void set_time_scale(detail::ClockSource auto const& clock, double scale) {
    detail::clock_access(clock).time_scale = scale;
}

void set_paused(detail::ClockSource auto const& clock, bool paused) {
    detail::clock_access(clock).paused = paused;
}

void set_epoch(detail::ClockSource auto const& clock, std::optional<WorldTimestamp> epoch) {
    detail::clock_access(clock).epoch = epoch;
}

TickerId create_ticker(detail::ClockSource auto const& clock, WorldTime resolution, WorldTime offset = {}) {
    return detail::clock_access(clock).create_ticker(resolution, offset);
}

bool release_ticker(detail::ClockSource auto const& clock, TickerId id) {
    return detail::clock_access(clock).release_ticker(id);
}

TickerId ticker(detail::ClockSource auto const& clock, WorldTime resolution, WorldTime offset,
                Behavior<void(const Event<Tick>&)> handler) {
    if (!handler) throw std::invalid_argument("Ticker needs a Behavior");
    return detail::clock_access(clock).ticker(resolution, offset, std::move(handler));
}

TickerId ticker(detail::ClockSource auto const& clock, WorldTime resolution, Behavior<void(const Event<Tick>&)> handler) {
    return ticker(clock, resolution, WorldTime::zero(), std::move(handler));
}

void alarm(detail::ClockSource auto const& clock, WorldTime deadline, AlarmBehavior handler) {
    detail::clock_access(clock).alarm(deadline, std::move(handler));
}

void WorldClock::alarm(WorldTimestamp deadline, AlarmBehavior handler) const {
    const auto reference = epoch.get();
    if (!reference) throw std::logic_error("WorldClock has no epoch");
    alarm(deadline - *reference, std::move(handler));
}

void WorldClock::timer(WorldTime delay, AlarmBehavior handler) const {
    if (!detail::valid_time(delay)) throw std::invalid_argument("Invalid timer delay");
    alarm(now() + delay, std::move(handler));
}

void WorldClock::alarm(WorldTime deadline, Behavior<void()> handler) const {
    if (!handler) throw std::invalid_argument("Alarm needs a Behavior");
    alarm(deadline, [handler = std::move(handler)](WorldTime) { handler(); });
}

void WorldClock::alarm(WorldTimestamp deadline, Behavior<void()> handler) const {
    if (!handler) throw std::invalid_argument("Alarm needs a Behavior");
    alarm(deadline, [handler = std::move(handler)](WorldTime) { handler(); });
}

void WorldClock::timer(WorldTime delay, Behavior<void()> handler) const {
    if (!detail::valid_time(delay)) throw std::invalid_argument("Invalid timer delay");
    alarm(now() + delay, std::move(handler));
}

void alarm(detail::ClockSource auto const& clock, WorldTimestamp deadline, AlarmBehavior handler) {
    detail::clock_access(clock).alarm(deadline, std::move(handler));
}

void timer(detail::ClockSource auto const& clock, WorldTime delay, AlarmBehavior handler) {
    if (!detail::valid_time(delay)) throw std::invalid_argument("Invalid timer delay");
    detail::clock_access(clock).timer(delay, std::move(handler));
}

void alarm(detail::ClockSource auto const& clock, WorldTime deadline, Behavior<void()> handler) {
    if (!handler) throw std::invalid_argument("Alarm needs a Behavior");
    alarm(clock, deadline, [handler = std::move(handler)](WorldTime) { handler(); });
}

void alarm(detail::ClockSource auto const& clock, WorldTimestamp deadline, Behavior<void()> handler) {
    if (!handler) throw std::invalid_argument("Alarm needs a Behavior");
    alarm(clock, deadline, [handler = std::move(handler)](WorldTime) { handler(); });
}

void timer(detail::ClockSource auto const& clock, WorldTime delay, Behavior<void()> handler) {
    if (!detail::valid_time(delay)) throw std::invalid_argument("Invalid timer delay");
    alarm(clock, now(clock) + delay, std::move(handler));
}

const Factory<WorldInit> World::factory{.build = [](Entity entity, WorldInit init) {
    detail::validate_epoch(init.epoch);
    detail::validate_time_scale(init.time_scale);
    if (!detail::is_world(entity)) entity.add<detail::WorldComponent>();
    const auto clock = WorldClock::attach(entity);
    (void)EntityRegistry::attach(entity);
    clock.epoch = init.epoch;
    if (const auto* builtin = entity.component<detail::WorldClockComponent>()) {
        detail::change_clock_speed(*builtin, init.time_scale, init.paused);
    } else {
        clock.time_scale = init.time_scale;
        clock.paused = init.paused;
    }
}};

Entity World::create(WorldInit init) {
    return factory(std::move(init));
}

}

namespace iroha::detail {

void register_builtins() {
    register_hierarchy();
    define(ComponentDefinition<Observable>{.shared = {require_payload<Observers>()}});
    define(ComponentDefinition<HistoryComponent>{
        .behaviors = {
            .push = [](const Component& self, HistoryEntry entry) {
                self.entity().update<HistoryState>([entry = std::move(entry)](HistoryState& state) {
                    state.entries.push_back(entry);
                });
            },
            .pop = [](const Component& self) {
                self.entity().update<HistoryState>([](HistoryState& state) {
                    if (!state.entries.empty()) state.entries.pop_back();
                });
            },
            .replace = [](const Component& self, HistoryEntry entry) {
                self.entity().update<HistoryState>([entry = std::move(entry)](HistoryState& state) {
                    if (state.entries.empty()) state.entries.push_back(entry);
                    else state.entries.back() = entry;
                });
            },
            .inspect = [](const Component& self) { return *self.shared<HistoryState>(); },
            .current = [](const Component& self) { return self.shared<HistoryState>()->current(); },
        },
        .shared = {require_payload<HistoryState>()},
        .implements = {implement<History>()
            .bind<&History::push, &HistoryComponent::push>()
            .bind<&History::pop, &HistoryComponent::pop>()
            .bind<&History::replace, &HistoryComponent::replace>()
            .bind<&History::inspect, &HistoryComponent::inspect>()
            .bind<&History::get_current, &HistoryComponent::current>()},
    });
    define(ComponentDefinition<WorldComponent>{.implements = {implement<World>()}});
    define(ComponentDefinition<EntityRegistryComponent>{
        .behaviors = {
            .insert = [](const Component& self, std::string_view name, Entity entity) {
                require_alive(entity);
                self.get<EntityRegistryState>()->entities.insert_or_assign(std::string{name}, entity);
            },
            .find = [](const Component& self, std::string_view name) {
                const auto& entities = self.get<EntityRegistryState>()->entities;
                auto entry = entities.find(name);
                return entry != entities.end() && is_alive(entry->second) ? entry->second : Entity::None;
            },
        },
        .owned = {require_payload<EntityRegistryState>()},
        .implements = {implement<EntityRegistry>()
            .bind<&EntityRegistry::insert, &EntityRegistryComponent::insert>()
            .bind<&EntityRegistry::find, &EntityRegistryComponent::find>()},
    });
    iroha::register_payload<WorldRef>();
    define(ComponentDefinition<WorldClockComponent>{
        .behaviors = {
            .now = [](const Component& self) { return self.get<WorldClockState>()->elapsed; },
            .timestamp = [](const Component& self) -> std::optional<WorldTimestamp> {
                const auto& state = *self.get<WorldClockState>();
                if (!state.epoch) return std::nullopt;
                auto time = *state.epoch + state.elapsed;
                if (!std::isfinite(time.time_since_epoch().count())) {
                    throw std::overflow_error("WorldClock timestamp overflow");
                }
                return time;
            },
            .advance = advance_world_clock,
            .set_time_scale = [](const Component& self, double scale) {
                change_clock_speed(self, scale, self.get<WorldClockState>()->paused);
            },
            .set_paused = [](const Component& self, bool paused) {
                change_clock_speed(self, self.get<WorldClockState>()->time_scale, paused);
            },
            .set_epoch = [](const Component& self, std::optional<WorldTimestamp> epoch) {
                validate_epoch(epoch);
                self.get<WorldClockState>()->epoch = epoch;
            },
            .create_ticker = create_clock_ticker,
            .release_ticker = release_clock_ticker,
            .alarm = schedule_clock_alarm,
            .time_scale = [](const Component& self) { return self.get<WorldClockState>()->time_scale; },
            .paused = [](const Component& self) { return self.get<WorldClockState>()->paused; },
            .epoch = [](const Component& self) { return self.get<WorldClockState>()->epoch; },
            .ticker = subscribe_clock_ticker,
        },
        .owned = {require_payload<WorldClockState>(), require_payload<ClockSchedule>()},
        .on = {
            .initialize = [](const Component& self) {
                self.get<ClockSchedule>()->owner = self.entity();
            },
        },
        .implements = {implement<WorldClock>()
            .bind<&WorldClock::now, &WorldClockComponent::now>()
            .bind<&WorldClock::get_timestamp, &WorldClockComponent::timestamp>()
            .bind<&WorldClock::advance, &WorldClockComponent::advance>()
            .bind<&WorldClock::set_time_scale, &WorldClockComponent::set_time_scale>()
            .bind<&WorldClock::set_paused, &WorldClockComponent::set_paused>()
            .bind<&WorldClock::set_epoch, &WorldClockComponent::set_epoch>()
            .bind<&WorldClock::create_ticker, &WorldClockComponent::create_ticker>()
            .bind<&WorldClock::release_ticker, &WorldClockComponent::release_ticker>()
            .bind<&WorldClock::schedule_alarm, &WorldClockComponent::alarm>()
            .bind<&WorldClock::get_time_scale, &WorldClockComponent::time_scale>()
            .bind<&WorldClock::is_paused, &WorldClockComponent::paused>()
            .bind<&WorldClock::get_epoch, &WorldClockComponent::epoch>()
            .bind<&WorldClock::subscribe_ticker, &WorldClockComponent::ticker>()},
    });
}

}

export namespace iroha {

void init_module() {
    initialize_module<&detail::register_builtins>();
}

}
