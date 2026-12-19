module;

#include <atomic>
#include <concepts>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <typeindex>
#include <utility>
#include <vector>

export module iroha;

export namespace iroha {

using Entity = std::uint32_t;
using ComponentId = std::uint64_t;

template <typename Signature>
class Behavior;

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
    Component(Entity entity, std::type_index type, std::optional<ComponentId> id)
        : entity_(entity), type_(type), id_(id) {}

    Entity entity() const { return entity_; }
    std::type_index type() const { return type_; }
    std::optional<ComponentId> id() const { return id_; }

    template <typename T>
    T* get() const;

    template <typename T>
    T* shared() const;

private:
    Entity entity_;
    std::type_index type_;
    std::optional<ComponentId> id_;
};

class RequiredPayload {
public:
    template <typename T>
    RequiredPayload(std::in_place_type_t<T>, std::function<std::unique_ptr<T>()> factory)
        : type_(typeid(T)), construct_([factory = std::move(factory)] {
            return std::shared_ptr<T>(factory());
        }) {}

    std::type_index type() const { return type_; }
    std::shared_ptr<void> construct() const { return construct_(); }

private:
    std::type_index type_;
    std::function<std::shared_ptr<void>()> construct_;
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
};

}

namespace iroha::detail {

constexpr unsigned index_bits = 20;
constexpr Entity index_mask = (Entity{1} << index_bits) - 1;
constexpr Entity max_generation = std::numeric_limits<Entity>::max() >> index_bits;

struct Slot {
    Entity generation = 1;
    Entity next_free = 0;
    bool live = false;
};

class EntityHandles {
public:
    Entity allocate() {
        std::lock_guard lock(mutex_);
        Entity index;
        if (free_) {
            index = free_;
            free_ = slots_[index].next_free;
        } else {
            if (slots_.size() > index_mask) {
                throw std::overflow_error("Entity handles exhausted");
            }
            index = static_cast<Entity>(slots_.size());
            slots_.emplace_back();
        }
        Slot& slot = slots_[index];
        slot.live = true;
        return (slot.generation << index_bits) | index;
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
        Entity index = entity & index_mask;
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
        Entity index = entity & index_mask;
        return index != 0 && index < slots_.size() && slots_[index].live
            && slots_[index].generation == (entity >> index_bits);
    }

    std::mutex mutex_;
    std::vector<Slot> slots_{1};
    Entity free_ = 0;
};

EntityHandles handles;
std::atomic<ComponentId> next_component_id{1};

ComponentId allocate_component_id() {
    auto id = next_component_id.load(std::memory_order_relaxed);
    do {
        if (id == std::numeric_limits<ComponentId>::max()) {
            throw std::overflow_error("Component IDs exhausted");
        }
    } while (!next_component_id.compare_exchange_weak(id, id + 1, std::memory_order_relaxed));
    return id;
}

using PayloadKey = std::pair<Entity, std::optional<ComponentId>>;
using PayloadTable = std::map<PayloadKey, std::shared_ptr<void>>;
std::map<std::type_index, PayloadTable> payloads;

struct Definition {
    std::shared_ptr<const void> definition;
    const std::vector<RequiredPayload>* shared;
    const std::vector<RequiredPayload>* owned;
};

std::map<std::type_index, Definition> definitions;
std::map<std::pair<Entity, std::type_index>, Component> components;

void require_alive(Entity entity) {
    if (!handles.alive(entity)) {
        throw std::invalid_argument("Entity is not alive");
    }
}

void* get_payload(Entity entity, std::type_index type, std::optional<ComponentId> id) {
    if (!handles.alive(entity)) {
        return nullptr;
    }
    auto table = payloads.find(type);
    if (table == payloads.end()) {
        return nullptr;
    }
    auto entry = table->second.find({entity, id});
    return entry == table->second.end() ? nullptr : entry->second.get();
}

void erase_payloads(Entity entity, std::optional<ComponentId> id) {
    for (auto& [type, table] : payloads) {
        table.erase({entity, id});
    }
}

void* create_shared_payload(Entity entity, std::type_index type,
                            const std::function<std::shared_ptr<void>()>& construct) {
    require_alive(entity);
    auto& table = payloads[type];
    PayloadKey key{entity, std::nullopt};
    if (table.contains(key)) {
        throw std::logic_error("Entity already has this shared Payload");
    }
    auto value = construct();
    auto* result = value.get();
    table.emplace(key, std::move(value));
    return result;
}

void register_payload(std::type_index type) {
    payloads.try_emplace(type);
}

bool is_payload_registered(std::type_index type) {
    return payloads.contains(type);
}

void register_definition(std::type_index type, Definition definition) {
    if (definitions.contains(type)) {
        throw std::logic_error("Component type already registered");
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
            register_payload(requirement.type());
        }
    }
    definitions.emplace(type, std::move(definition));
}

const void* find_component_definition(std::type_index type) {
    auto entry = definitions.find(type);
    return entry == definitions.end() ? nullptr : entry->second.definition.get();
}

const Component& create_component(Entity entity, std::type_index type) {
    require_alive(entity);
    if (components.contains({entity, type})) {
        throw std::logic_error("Entity already has this Component");
    }
    const auto& definition = definitions.at(type);
    std::optional<ComponentId> id;
    if (!definition.owned->empty()) {
        id = allocate_component_id();
    }

    // Record only newly inserted payloads, so existing shared data survives failure.
    std::vector<std::pair<PayloadTable*, PayloadKey>> created;
    created.reserve(definition.shared->size() + definition.owned->size());
    auto create_payloads = [&](const std::vector<RequiredPayload>& requirements,
                               std::optional<ComponentId> component_id) {
        PayloadKey key{entity, component_id};
        for (const auto& requirement : requirements) {
            auto& table = payloads.at(requirement.type());
            if (table.contains(key)) {
                continue;
            }
            auto value = requirement.construct();
            if (!value) {
                throw std::runtime_error("Payload constructor returned null");
            }
            table.emplace(key, std::move(value));
            created.emplace_back(&table, key);
        }
    };
    try {
        create_payloads(*definition.shared, std::nullopt);
        create_payloads(*definition.owned, id);
        return components.emplace(std::pair{entity, type}, Component{entity, type, id}).first->second;
    } catch (...) {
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
    return entry == components.end() ? nullptr : &entry->second;
}

bool destroy_component(Entity entity, std::type_index type) {
    auto entry = components.find({entity, type});
    if (entry == components.end()) {
        return false;
    }
    if (auto id = entry->second.id()) {
        erase_payloads(entity, id);
    }
    components.erase(entry);
    return true;
}

}

export namespace iroha {

Entity create_entity() {
    return detail::handles.allocate();
}

bool is_alive(Entity entity) {
    return detail::handles.alive(entity);
}

bool destroy_entity(Entity entity) {
    if (!is_alive(entity)) {
        return false;
    }
    std::erase_if(detail::components, [entity](const auto& entry) {
        return entry.first.first == entity;
    });
    for (auto& [type, table] : detail::payloads) {
        std::erase_if(table, [entity](const auto& entry) {
            return entry.first.first == entity;
        });
    }
    detail::handles.release(entity);
    return true;
}

template <typename T, typename... Args>
T& create_payload(Entity entity, Args&&... args) {
    return *static_cast<T*>(detail::create_shared_payload(entity, typeid(T), [&] {
        return std::shared_ptr<T>(new T(std::forward<Args>(args)...));
    }));
}

template <typename T>
void register_payload() {
    detail::register_payload(typeid(T));
}

template <typename T>
bool is_payload_registered() {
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
    detail::register_definition(typeid(Contract), {stored, &stored->shared, &stored->owned});
}

template <typename Contract>
const ComponentDefinition<Contract>* find_component_definition() {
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

template <typename Contract>
const Component& create_component(Entity entity) {
    return detail::create_component(entity, typeid(Contract));
}

template <typename Contract>
const Component* find_component(Entity entity) {
    return detail::find_component(entity, typeid(Contract));
}

template <typename Contract>
bool destroy_component(Entity entity) {
    return detail::destroy_component(entity, typeid(Contract));
}

}
