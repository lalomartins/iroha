#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_set>
#include <variant>
#include <vector>

import iroha;

namespace {

using namespace iroha;

void check(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template <typename Exception, typename F>
void expect_throw(F operation) {
    try {
        operation();
    } catch (const Exception&) {
        return;
    }
    throw std::runtime_error("Expected exception");
}

struct Shared {
    std::string text;
};

struct Owned {
    static inline int live = 0;
    explicit Owned(int value) : value(value) { ++live; }
    Owned(const Owned&) = delete;
    Owned(Owned&&) = delete;
    ~Owned() { --live; }
    int value;
};

struct First {
    Behavior<void(const Component&)> increment;
};

struct Second {};
struct Empty {};
struct SharedOnly {};
struct Both {};
struct Duplicate {};
struct Standalone {};
struct Failing {};
struct NewShared {};
struct Throws {
    Throws() { throw std::runtime_error("construction failed"); }
};

void component_lifetimes() {
    define(ComponentDefinition<First>{
        .behaviors = {[](const Component& component) {
            ++component.get<Owned>()->value;
            component.shared<Shared>()->text += "!";
        }},
        .shared = {require_payload<Shared>()},
        .owned = {
            require_payload<Owned>([] {
                return std::make_unique<Owned>(42);
            })
        }
    });
    define(ComponentDefinition<Second>{
        .shared = {require_payload<Shared>()},
        .owned = {
            require_payload<Owned>([] {
                return std::make_unique<Owned>(7);
            })
        }
    });
    define(ComponentDefinition<Empty>{});
    define(ComponentDefinition<SharedOnly>{
        .shared = {require_payload<Shared>()}
    });

    auto definition = find_component_definition<First>();
    check(definition && definition->shared.size() == 1 && definition->owned.size() == 1,
        "Component definition not registered");
    check(!find_component_definition<Failing>(), "Unregistered component definition found");
    check(is_payload_registered<Shared>() && is_payload_registered<Owned>(), "Required types not registered");
    register_payload<Standalone>();
    check(is_payload_registered<Standalone>(), "Standalone type not registered");

    Entity other = create_entity();
    auto& only = create_component<SharedOnly>(other);
    check(!only.id(), "Shared-only component must have no ID");
    auto* auto_shared = get<Shared>(other);
    check(auto_shared && auto_shared->text.empty(), "Shared payload not created");
    check(only.shared<Shared>() == auto_shared && !only.get<Shared>(),
        "Shared-only component returned an owned payload");
    check(!only.shared<Owned>(), "Absent shared payload was found");
    destroy_component<SharedOnly>(other);
    check(get<Shared>(other) == auto_shared, "Shared-only payload was destroyed");

    Entity entity = create_entity();
    auto& shared = create_payload<Shared>(entity, "initial");
    auto& first = create_component<First>(entity);
    auto& second = create_component<Second>(entity);
    auto& empty = create_component<Empty>(entity);
    auto old_id = first.id();
    check(old_id && second.id() && old_id != second.id(), "Owned IDs must be unique");
    check(!empty.id(), "Payload-free instance must have no ID");
    check(find_component<First>(entity) == &first, "First component lookup failed");
    check(get<Shared>(entity) == &shared, "Shared payload was replaced");
    check(!first.get<Shared>() && !first.shared<Owned>(), "Component lookup crossed payload ownership");
    check(Owned::live == 2, "Owned payload lifetime count");
    check(!get<Owned>(entity), "Owned payload has shared key");
    expect_throw<std::logic_error>([&] { create_component<First>(entity); });
    expect_throw<std::logic_error>([&] { create_payload<Shared>(entity); });
    expect_throw<std::invalid_argument>([&] { second.call<&First::increment>(); });
    first.call<&First::increment>();
    check(shared.text == "initial!", "Behavior did not update shared payload");
    check(get<Owned>(entity, old_id)->value == 43, "Behavior did not update owned payload");
    check(get<Owned>(entity, second.id())->value == 7, "Owned payloads were mixed");

    check(destroy_component<First>(entity), "Component destruction failed");
    check(!find_component<First>(entity) && !get<Owned>(entity, old_id), "Removed component retained");
    check(Owned::live == 1, "Owned payload survived destruction");
    check(destroy_component<Second>(entity), "Second destruction failed");
    check(get<Shared>(entity) == &shared, "Unused shared payload was destroyed");
    auto& recreated = create_component<First>(entity);
    check(recreated.id() != old_id, "Recreated component reused ID");
    check(get<Owned>(entity, recreated.id())->value == 42, "Owned payload not recreated");
    check(shared.text == "initial!", "Shared payload not preserved");
    check(destroy_entity(entity), "Entity destruction failed");
    check(Owned::live == 0 && !get<Shared>(entity), "Entity retained payloads");
    check(!find_component<Empty>(entity) && !find_component<First>(entity), "Entity retained components");
    check(get<Shared>(other) == auto_shared, "Another entity's payload was destroyed");
    destroy_entity(other);
}

void entity_methods() {
    const auto entity = Entity::create();
    check(entity.is_alive(), "Entity creation failed");
    auto& shared = entity.add(Shared{"initial"});
    auto& first = entity.add<First>();
    check(entity.get<Shared>() == &shared && first.shared<Shared>() == &shared,
        "Entity add/get did not use shared storage");
    check(entity.component<First>() == &first && !entity.component<Second>(),
        "Entity component lookup failed");
    check(!entity.get<Owned>(), "Entity get exposed owned data");
    expect_throw<std::logic_error>([&] { entity.add<First>(); });
    auto& constructed = entity.emplace<Owned>(10);
    check(entity.get<Owned>() == &constructed && constructed.value == 10,
        "Entity emplace failed for immovable payload");
    check(entity.remove<First>() && !entity.remove<First>() && !entity.component<First>(),
        "Entity component removal failed");
    check(entity.get<Shared>() == &shared && entity.get<Owned>() == &constructed,
        "Removing component destroyed shared data");

    auto child = Entity::create();
    child.add(1);
    child.set_parent(entity);
    int changes = 0;
    const auto observer = entity.observe<int>([&](const StateEvent<int>& event) {
        check(event.emitter == child && event.receiver == entity, "Entity observer routing failed");
        ++changes;
    });
    child.set(2);
    child.set(2);
    child.update<int>([](int& value) { ++value; });
    child.emit_state(3);
    check(changes == 3 && *child.get<int>() == 3, "Entity state methods failed");
    check(entity.unobserve(observer), "Entity unobserve failed");
    int events = 0;
    entity.listen<std::string>([&](const Event<std::string>& event) {
        check(*event.data == "hello", "Entity event data lost");
        ++events;
    });
    child.emit(std::string{"hello"});
    child.clear_parent();
    child.emit(std::string{"hello"});
    check(events == 1, "Entity hierarchy or event methods failed");
    child.set_parent(entity);
    check(entity.destroy_tree() && !child.is_alive(), "Entity tree destruction failed");
    check(!entity.is_alive() && !entity.destroy() && !entity.get<Shared>(),
        "Entity methods accepted stale handle");
    expect_throw<std::invalid_argument>([&] { entity.add<Empty>(); });
    expect_throw<std::invalid_argument>([&] { entity.add(1); });
    auto standalone = Entity::create();
    check(standalone.destroy() && !standalone.is_alive(), "Entity destruction failed");
}
void failed_creation() {
    define(ComponentDefinition<Failing>{
        .shared = {
            require_payload<Shared>(),
            require_payload<NewShared>()
        },
        .owned = {
            require_payload<Owned>([] {
                return std::make_unique<Owned>(1);
            }),
            require_payload<Throws>()
        }
    });
    Entity entity = create_entity();
    auto& shared = create_payload<Shared>(entity, "existing");
    for (int attempt = 0; attempt < 2; ++attempt) {
        expect_throw<std::runtime_error>([&] { create_component<Failing>(entity); });
        check(!find_component<Failing>(entity), "Failed component was published");
        check(!get<NewShared>(entity), "New shared payload leaked");
        check(get<Shared>(entity) == &shared, "Existing shared payload lost");
        check(Owned::live == 0, "Failed owned payload leaked");
    }
    destroy_entity(entity);
}

void payload_requirements() {
    define(ComponentDefinition<Both>{
        .shared = {require_payload<Shared>()},
        .owned = {require_payload<Shared>([] {
            return std::make_unique<Shared>("owned");
        })}
    });

    expect_throw<std::invalid_argument>([] {
        define(ComponentDefinition<Duplicate>{
            .shared = {require_payload<Shared>(), require_payload<Shared>()}
        });
    });
    expect_throw<std::invalid_argument>([] {
        define(ComponentDefinition<Duplicate>{
            .owned = {require_payload<Shared>(), require_payload<Shared>()}
        });
    });
    check(!find_component_definition<Duplicate>(), "Invalid definition was registered");

    Entity entity = create_entity();
    auto& component = create_component<Both>(entity);
    auto id = component.id();
    auto* shared = get<Shared>(entity);
    auto* owned = get<Shared>(entity, id);
    check(id && shared && owned && shared != owned, "Shared and owned payloads of same type were mixed");
    check(component.shared<Shared>() == shared && component.get<Shared>() == owned,
        "Component lookup mixed shared and owned payloads of the same type");
    check(shared->text.empty() && owned->text == "owned", "Wrong payload constructed");
    destroy_component<Both>(entity);
    check(get<Shared>(entity) == shared && !get<Shared>(entity, id),
        "Shared and owned payloads had wrong lifetime");
    destroy_entity(entity);
}

void handles() {
    static_assert(sizeof(Entity) == 4);
    static_assert(Entity::None.value() == 0);
    check(Entity{} == Entity::None && !Entity::None && !is_alive(Entity::None)
        && !destroy_entity(Entity::None), "Null Entity was treated as a live handle");
    Entity previous = create_entity();
    check(is_alive(previous), "Empty entity is not alive");
    destroy_entity(previous);
    Entity replacement = create_entity();
    check(previous != replacement && is_alive(replacement), "Generation did not advance");
    check(!is_alive(previous) && !destroy_entity(previous), "Stale handle is alive");
    expect_throw<std::invalid_argument>([&] { create_payload<Shared>(previous); });
    expect_throw<std::invalid_argument>([&] { create_component<Empty>(previous); });
    create_payload<Shared>(replacement, "replacement");
    create_component<Empty>(replacement);
    check(!get<Shared>(previous) && !find_component<Empty>(previous), "Stale handle accessed replacement");
    destroy_entity(replacement);

    // Repeated reuse must retire a slot before its generation wraps.
    for (int i = 0; i < 5000; ++i) {
        auto entity = create_entity();
        check(entity != previous && entity != replacement, "Stale handle was reissued");
        destroy_entity(entity);
    }

    std::vector<std::vector<Entity>> groups(8, std::vector<Entity>(500));
    std::vector<std::jthread> threads;
    for (auto& group : groups) {
        threads.emplace_back([&group] {
            std::generate(group.begin(), group.end(), create_entity);
        });
    }
    threads.clear();
    std::vector<Entity> allocated;
    for (const auto& group : groups) {
        allocated.insert(allocated.end(), group.begin(), group.end());
    }
    std::sort(allocated.begin(), allocated.end());
    check(std::adjacent_find(allocated.begin(), allocated.end()) == allocated.end(),
        "Concurrent allocation produced duplicate handles");
    check(std::unordered_set<Entity>(allocated.begin(), allocated.end()).size() == allocated.size(),
        "Entity hashing lost distinct handles");
    for (auto entity : allocated) {
        check(destroy_entity(entity), "Concurrent allocation produced invalid handle");
    }
}

struct Initialized {};
struct BadInitializer {};
struct Seeded {};
struct SeededFailure {};
struct OwnedCounterA {};
struct OwnedCounterB {};

void observe_owned_payloads() {
    define(ComponentDefinition<OwnedCounterA>{.owned = {require_payload<int>()}});
    define(ComponentDefinition<OwnedCounterB>{.owned = {require_payload<int>()}});
    const auto entity = Entity::create();
    const auto parent = Entity::create();
    entity.set_parent(parent);
    entity.add(20);
    const auto first = entity.add<OwnedCounterA>();
    const auto second = entity.add<OwnedCounterB>();
    int first_changes = 0, second_changes = 0, shared_changes = 0, bubbled = 0;
    std::shared_ptr<const PayloadChanged<int>> snapshot;
    const auto first_observer = first.observe<int>([&](const StateEvent<int>& event) {
        snapshot = event.data;
        ++first_changes;
    });
    second.observe<int>([&](const StateEvent<int>&) { ++second_changes; });
    entity.observe<int>([&](const StateEvent<int>&) { ++shared_changes; });
    parent.observe<int>([&](const StateEvent<int>&) { ++bubbled; });
    first.update<int>([](int& value) { ++value; });
    first.update<int>([](int&) {});
    second.update<int>([](int& value) { value = 9; });
    check(first_changes == 1 && second_changes == 1 && shared_changes == 0 && bubbled == 0,
        "Owned observation crossed payload keys or reported a no-op");
    check(*snapshot->previous == 0 && *snapshot->current == 1 && *entity.get<int>() == 20,
        "Owned update lost snapshots or replaced shared data");
    entity.update<int>([](int& value) { ++value; });
    check(shared_changes == 1 && bubbled == 1 && first_changes == 1 && second_changes == 1,
        "Shared observation reached owned observers");

    bool ran_stale_edit = false;
    entity.listen<bool>([&](const Event<bool>&) {
        first.update<int>([&](int&) { ran_stale_edit = true; });
        entity.remove<OwnedCounterA>();
        entity.add<OwnedCounterA>().update<int>([](int& value) { value = 3; });
    });
    entity.emit(true);
    check(!ran_stale_edit && !entity.unobserve(first_observer) && first_changes == 1
        && *entity.component<OwnedCounterA>()->get<int>() == 3 && *snapshot->current == 1,
        "Owned observation or queued edit outlived its component instance");
    expect_throw<std::invalid_argument>([&] { first.update<int>([](int&) {}); });
    entity.destroy();
    parent.destroy();
}

void seeded_owned_payloads() {
    using MoveOnly = std::unique_ptr<int>;
    define(ComponentDefinition<Seeded>{
        .shared = {require_payload<Shared>()},
        .owned = {require_payload<int>(), require_payload<MoveOnly>()},
        .on = {
            .initialize = [](const Component& self) {
                if (*self.get<MoveOnly>()) check(**self.get<MoveOnly>() == 42, "Initializer missed move-only seed");
                ++*self.get<int>();
            },
        }
    });
    define(ComponentDefinition<SeededFailure>{
        .shared = {require_payload<Shared>(), require_payload<NewShared>()},
        .owned = {require_payload<std::shared_ptr<int>>()},
        .on = {
            .initialize = [](const Component& self) {
                check(**self.get<std::shared_ptr<int>>() == 7, "Initializer missed rollback seed");
                throw std::domain_error("initializer failed");
            },
        }
    });
    const auto entity = Entity::create();
    expect_throw<std::invalid_argument>([&] { entity.add<Seeded>(owned(1), owned(2)); });
    expect_throw<std::invalid_argument>([&] { entity.add<Seeded>(owned(Shared{})); });
    check(!entity.component<Seeded>() && !entity.get<Shared>(), "Invalid seeds created data");
    auto value = std::make_unique<int>(42);
    const auto* original = value.get();
    const auto& first = entity.add<Seeded>(owned(std::move(value)), owned(4));
    check(!value && first.get<MoveOnly>()->get() == original && *first.get<int>() == 5,
        "Seeds were not matched by type or available to the initializer");
    check(!entity.get<int>() && !entity.get<MoveOnly>(), "Owned seeds leaked into shared storage");
    entity.remove<Seeded>();
    const auto& second = entity.add<Seeded>(owned(9));
    check(*second.get<int>() == 10 && !*second.get<MoveOnly>(), "Omitted requirement was not constructed");

    auto tracked = std::make_shared<int>(7);
    std::weak_ptr<int> lifetime = tracked;
    const auto* shared = entity.get<Shared>();
    expect_throw<std::domain_error>([&] { entity.add<SeededFailure>(owned(std::move(tracked))); });
    check(lifetime.expired() && !entity.component<SeededFailure>() && !entity.get<NewShared>()
        && entity.get<Shared>() == shared, "Rollback leaked seeded data or changed shared data");
    entity.destroy();
}

void component_initializers() {
    define(ComponentDefinition<Initialized>{
        .shared = {require_payload<Shared>()},
        .owned = {require_payload<Owned>([] { return std::make_unique<Owned>(5); })},
        .on = {
            .initialize = [](const Component& self) {
                check(find_component<Initialized>(self.entity()) == &self, "Initializer cannot find its instance");
                check(self.get<Owned>() && self.shared<Shared>(), "Initializer ran before payload construction");
                self.get<Owned>()->value++;
                self.shared<Shared>()->text += "init";
            },
        }
    });
    define(ComponentDefinition<BadInitializer>{
        .shared = {require_payload<Shared>(), require_payload<NewShared>()},
        .owned = {require_payload<Owned>([] { return std::make_unique<Owned>(1); })},
        .on = {
            .initialize = [](const Component&) { throw std::runtime_error("initializer failed"); },
        }
    });
    Entity entity = create_entity();
    create_payload<Shared>(entity, "existing");
    expect_throw<std::runtime_error>([&] { create_component<BadInitializer>(entity); });
    check(!find_component<BadInitializer>(entity) && !get<NewShared>(entity) && Owned::live == 0,
        "Failed initializer leaked component or payloads");
    check(get<Shared>(entity)->text == "existing", "Failed initializer lost existing shared data");
    auto& first = create_component<Initialized>(entity);
    check(first.get<Owned>()->value == 6 && get<Shared>(entity)->text == "existinginit",
        "Initializer did not run");
    destroy_component<Initialized>(entity);
    auto& second = create_component<Initialized>(entity);
    check(second.get<Owned>()->value == 6 && get<Shared>(entity)->text == "existinginitinit",
        "Initializer did not run on recreation");
    destroy_entity(entity);
}

void component_lifecycles() {
    struct Lifecycle {
        Behavior<void(const Component&)> ping;
    };
    struct LifecycleState {
        int initialized = 0;
        int destroyed = 0;
    };
    struct ThrowingDestroy {};
    int initialized = 0;
    int destroyed = 0;
    define(ComponentDefinition<Lifecycle>{
        .shared = {require_payload<Shared>()},
        .owned = {
            require_payload<Owned>([] { return std::make_unique<Owned>(11); }),
            require_payload<LifecycleState>(),
        },
        .on = {
            .initialize = [&](const Component& self) {
                check(find_component<Lifecycle>(self.entity()) == &self,
                    "Lifespan initialize did not see its registered instance");
                check(self.get<Owned>() && self.get<LifecycleState>() && self.shared<Shared>(),
                    "Lifespan initialize missed payloads");
                ++self.get<LifecycleState>()->initialized;
                ++initialized;
            },
            .destroy = [&](const Component& self) {
                check(find_component<Lifecycle>(self.entity()) == &self,
                    "Lifespan destroy did not see its registered instance");
                check(self.get<Owned>() && self.get<LifecycleState>() && self.shared<Shared>(),
                    "Lifespan destroy ran after payload destruction");
                check(!self.entity().remove<Lifecycle>(), "Recursive component removal succeeded");
                check(!self.entity().destroy(), "Recursive entity destruction succeeded");
                ++self.get<LifecycleState>()->destroyed;
                ++destroyed;
            },
            .load = [](const Component&) {},
            .unload = [](const Component&) {},
        },
    });
    define(ComponentDefinition<ThrowingDestroy>{
        .owned = {require_payload<Owned>([] { return std::make_unique<Owned>(3); })},
        .on = {
            .destroy = [](const Component& self) {
                check(self.get<Owned>() != nullptr, "Destroy hook missed its owned payload");
                throw std::runtime_error("lifespan destroy failed");
            },
        },
    });
    const auto* definition = find_component_definition<Lifecycle>();
    check(definition && definition->on.initialize && definition->on.destroy
        && definition->on.load && definition->on.unload, "Lifespan behaviors were not registered");

    const int owned_live = Owned::live;
    Entity entity = create_entity();
    create_payload<Shared>(entity, "entity");
    const auto& first = create_component<Lifecycle>(entity);
    check(initialized == 1 && destroyed == 0 && first.get<Owned>()->value == 11
        && first.get<LifecycleState>()->initialized == 1, "Lifespan initialize did not run");
    check(destroy_component<Lifecycle>(entity) && initialized == 1 && destroyed == 1
        && !find_component<Lifecycle>(entity) && get<Shared>(entity)->text == "entity"
        && Owned::live == owned_live, "Lifespan destroy did not run before payload removal");

    create_component<Lifecycle>(entity);
    create_component<ThrowingDestroy>(entity);
    expect_throw<std::runtime_error>([&] { entity.destroy(); });
    check(!entity.is_alive() && destroyed == 2 && Owned::live == owned_live
        && find_component<ThrowingDestroy>(entity) == nullptr, "Failed destroy left entity state behind");
}

struct ObservableState {
    int count = 0;
    std::string label = "initial";
    bool operator==(const ObservableState&) const = default;
};

struct IdentityOnly {
    int value;
};

struct Hit {
    int amount;
};

struct Attacker {
    Behavior<void(const Component&, int)> attack;
};

void general_events() {
    define(ComponentDefinition<Attacker>{
        .behaviors = {[](const Component& self, int amount) {
            emit<Hit>(self.entity(), {amount});
        }}
    });
    const auto parent = create_entity();
    const auto child = create_entity();
    set_parent(child, parent);
    const auto& attacker = create_component<Attacker>(child);

    std::vector<Event<Hit>> hits;
    listen<Hit>(parent, [&](const Event<Hit>& event) { hits.push_back(event); });
    attacker.call<&Attacker::attack>(5);
    check(hits.size() == 1 && hits[0].emitter == child && hits[0].receiver == parent
        && hits[0].data->amount == 5, "Component could not emit an unrelated event");
    check(!find_component<Observable>(child) && !get<Hit>(child) && !is_payload_registered<Hit>(),
        "Emitting an event created a payload or required an Observable on the emitter");

    hits.clear();
    listen<Hit>(child, [&](const Event<Hit>& event) {
        hits.push_back(event);
        if (event.data->amount == 7) emit<Hit>(child, {8});
    });
    component_behaviors<Attacker>().attack(attacker, 7);
    check(hits.size() == 4 && hits[0].receiver == child && hits[1].receiver == parent
        && hits[2].receiver == child && hits[3].receiver == parent,
        "Nested general events did not propagate in order");
    check(hits[0].data == hits[1].data && hits[0].data->amount == 7
        && hits[2].data == hits[3].data && hits[2].data->amount == 8,
        "Generic event data changed during propagation");

    hits.clear();
    int local_calls = 0;
    const auto stopper = listen<Hit>(child, [](const Event<Hit>& event) { event.stop_propagation(); });
    const auto sibling = listen<Hit>(child, [&](const Event<Hit>&) { ++local_calls; });
    emit<Hit>(child, {1});
    check(hits.size() == 1 && hits[0].receiver == child && local_calls == 1,
        "Stopping propagation skipped a local listener or reached a parent");
    unobserve(child, stopper);
    unobserve(child, sibling);
    emit<Hit>(child, {2});
    check(hits.size() == 3 && hits.back().receiver == parent, "Propagation stop leaked between events");

    create_payload<ObservableState>(child);
    int general_calls = 0;
    int state_calls = 0;
    std::shared_ptr<const PayloadChanged<ObservableState>> state_change;
    listen<ObservableState>(child, [&](const Event<ObservableState>& event) {
        ++general_calls;
        check(event.data->count == 42, "Wrong general event data");
    });
    observe<ObservableState>(child, [&](const StateEvent<ObservableState>& event) {
        ++state_calls;
        state_change = event.data;
    });
    listen<PayloadChanged<ObservableState>>(child, [&](const StateEvent<ObservableState>& event) {
        check(event.data == state_change, "State observation used a different event pipeline");
    });
    emit<ObservableState>(child, {42, "event"});
    check(general_calls == 1 && state_calls == 0 && get<ObservableState>(child)->count == 0,
        "General event replaced state or triggered its observer");
    emit_state<ObservableState>(child, {1, "state"});
    check(general_calls == 1 && state_calls == 1 && get<ObservableState>(child)->count == 1
        && state_change->previous->count == 0 && state_change->current->count == 1,
        "State emission triggered an unrelated listener or failed to commit");

    set_parent(child, parent, false);
    hits.clear();
    emit<Hit>(child, {9});
    check(hits.size() == 1 && hits[0].receiver == child, "General event ignored propagation flag");
    destroy_entity(child);
    check(hits[0].data->amount == 9, "Event data expired with its emitter");
    expect_throw<std::invalid_argument>([&] { emit<Hit>(child, {10}); });
    destroy_entity(parent);
}

void observable_component() {
    const auto entity = create_entity();
    create_payload<ObservableState>(entity);
    check(!find_component<Observable>(entity) && !get<Observers>(entity),
        "Entity unexpectedly started Observable");

    int deliveries = 0;
    auto observer = observe<ObservableState>(entity, [&](const StateEvent<ObservableState>&) {
        ++deliveries;
    });
    auto* observable = find_component<Observable>(entity);
    auto* registry = get<Observers>(entity);
    check(observable && !observable->id() && observable->shared<Observers>() == registry,
        "observe did not create the Observable component and shared registry");
    emit_state<ObservableState>(entity, {1, "active"});
    check(deliveries == 1, "Observable did not deliver");

    destroy_component<Observable>(entity);
    emit_state<ObservableState>(entity, {2, "inactive"});
    check(deliveries == 1 && get<Observers>(entity) == registry && get<ObservableState>(entity)->count == 2,
        "Removing Observable changed shared payload ownership or delivered an event");

    create_component<Observable>(entity);
    emit_state<ObservableState>(entity, {3, "reactivated"});
    check(deliveries == 2, "Recreated Observable did not reuse its shared registry");
    check(unobserve(entity, observer), "Observer registration was lost");
    destroy_entity(entity);
}

void observable_hierarchy() {
    Entity root = create_entity();
    Entity parent = create_entity();
    Entity child = create_entity();
    set_parent(child, parent);
    set_parent(parent, root);
    check(find_component<ChildOf>(child) && find_component<ParentOf>(parent),
        "Hierarchy components missing");
    check(get<Parent>(child)->entity == parent && get<Parent>(child)->propagate,
        "Parent payload incorrect");
    check(get<Children>(parent)->entities == std::vector{child}, "Children payload incorrect");
    expect_throw<std::invalid_argument>([&] { set_parent(root, child); });
    expect_throw<std::invalid_argument>([&] { set_parent(child, child); });
    create_payload<ObservableState>(child);

    std::vector<StateEvent<ObservableState>> events;
    auto record = [&](const StateEvent<ObservableState>& event) {
        events.push_back(event);
        check(event.emitter == child, "Propagation changed emitter");
        check(get<ObservableState>(child)->count == event.data->current->count,
            "Observer saw an uncommitted or out-of-order value");
    };
    auto local = observe<ObservableState>(child, [&](const StateEvent<ObservableState>& event) {
        record(event);
        if (event.data->current->count == 1) {
            update<ObservableState>(child, [](auto& next) { ++next.count; });
            update<ObservableState>(child, [](auto& next) { next.label = "updated"; });
        }
    });
    observe<ObservableState>(parent, record);
    observe<ObservableState>(root, record);
    get<ObservableState>(child)->label = "silent";
    check(events.empty(), "Direct assignment emitted an event");
    emit_state<ObservableState>(child, {1, "silent"});
    check(events.size() == 9, "Nested updates did not propagate in order");
    for (std::size_t i = 0; i < events.size(); i += 3) {
        check(events[i].receiver == child && events[i + 1].receiver == parent
            && events[i + 2].receiver == root, "Incorrect propagation order");
        check(events[i].data->current == events[i + 1].data->current && events[i].data->current == events[i + 2].data->current,
            "Propagation changed event snapshot");
    }
    check(events[0].data->previous->count == 0 && events[0].data->current->count == 1
        && events[3].data->current->count == 2 && events[6].data->current->label == "updated",
        "Update snapshots incorrect");
    check(get<ObservableState>(child)->count == 2 && get<ObservableState>(child)->label == "updated",
        "Partial updates lost unchanged fields");
    get<ObservableState>(child)->label = "later";
    check(events[6].data->current->label == "updated", "Event snapshot changed after direct assignment");

    events.clear();
    set_parent(parent, root, false);
    emit_state<ObservableState>(child, {3, "stopped"});
    check(events.size() == 2 && events.back().receiver == parent, "Propagation ignored parent flag");
    set_parent(child, parent, false);
    events.clear();
    emit_state<ObservableState>(child, {4, "local"});
    check(events.size() == 1 && events[0].receiver == child, "Propagation ignored child flag");
    check(unobserve(child, local) && !unobserve(child, local), "Observer removal failed");
    events.clear();
    emit_state<ObservableState>(child, {5, "removed"});
    check(events.empty(), "Removed observer received another event");

    set_parent(child, root);
    check(get<Children>(parent)->entities.empty(), "Reparenting left an old child link");
    check(get<Children>(root)->entities == std::vector{parent, child}, "Reparenting missed new child");
    clear_parent(child);
    check(!get<Parent>(child)->entity && get<Children>(root)->entities == std::vector{parent},
        "Clearing parent left a link");
    set_parent(child, parent);
    destroy_entity(parent);
    check(!get<Parent>(child)->entity && get<Children>(root)->entities.empty(),
        "Destroying parent left stale hierarchy links");
    set_parent(child, root);
    destroy_entity(child);
    check(get<Children>(root)->entities.empty(), "Destroying child left stale parent link");
    check(!get<Observers>(child), "Destroyed entity retained observers");
    destroy_entity(root);
}

void observable_failures() {
    Entity entity = create_entity();
    expect_throw<std::invalid_argument>([&] { emit_state<ObservableState>(entity, {}); });
    create_payload<ObservableState>(entity);

    expect_throw<std::runtime_error>([&] {
        update<ObservableState>(entity, [](auto& next) {
            next.count = 99;
            throw std::runtime_error("edit failed");
        });
    });
    check(get<ObservableState>(entity)->count == 0, "Failed edit changed the payload");

    auto observer = observe<ObservableState>(entity, [&](const StateEvent<ObservableState>&) {
        update<ObservableState>(entity, [](auto& next) { ++next.count; });
        throw std::runtime_error("observer failed");
    });
    expect_throw<std::runtime_error>([&] { emit_state<ObservableState>(entity, {1, "committed"}); });
    check(get<ObservableState>(entity)->count == 1, "Observer failure undid commit or ran queued edit");
    unobserve(entity, observer);

    int calls = 0;
    observe<ObservableState>(entity, [&](const StateEvent<ObservableState>&) { ++calls; });
    emit_state<ObservableState>(entity, {1, "committed"});
    check(calls == 1 && get<ObservableState>(entity)->count == 1,
        "Explicit equal emission failed or delivery did not recover");
    destroy_entity(entity);
    expect_throw<std::invalid_argument>([&] { emit_state<ObservableState>(entity, {}); });
}

void change_aware_updates() {
    Entity parent = create_entity();
    Entity child = create_entity();
    create_payload<ObservableState>(child);
    create_payload<IdentityOnly>(child, 1);
    auto* initial = get<ObservableState>(child);
    set<ObservableState>(child, *initial);
    set<ObservableState>(child, {0, "initial"});
    check(get<ObservableState>(child) == initial, "Unchanged set replaced an unobserved payload");
    set<ObservableState>(child, {1, "silent"});
    check(get<ObservableState>(child)->count == 1 && get<ObservableState>(child)->label == "silent",
        "Unobserved set did not replace payload");

    set_parent(child, parent);
    int calls = 0;
    auto observer = observe<ObservableState>(parent, [&](const StateEvent<ObservableState>& event) {
        ++calls;
        check(event.emitter == child && event.receiver == parent, "Set did not propagate to parent");
        // A feedback write of the observed value must not emit again.
        check(calls < 3, "Equal feedback caused an emission loop");
        set<ObservableState>(child, *event.data->current);
    });
    auto* current = get<ObservableState>(child);
    set<ObservableState>(child, *current);
    set<ObservableState>(child, {1, "silent"});
    update<ObservableState>(child, [](auto& next) { next.count = 1; });
    check(calls == 0 && get<ObservableState>(child) == current, "No-op updates emitted or replaced payload");
    update<ObservableState>(child, [](auto& next) { ++next.count; });
    check(calls == 1 && get<ObservableState>(child)->count == 2
        && get<ObservableState>(child)->label == "silent", "Update did not emit a changed value");
    emit_state<ObservableState>(child, {2, "silent"});
    check(calls == 2, "Explicit equal emission was suppressed");
    unobserve(parent, observer);

    int identity_calls = 0;
    observe<IdentityOnly>(parent, [&](const StateEvent<IdentityOnly>& event) {
        ++identity_calls;
        check(event.data->current->value == 1, "Incorrect non-comparable payload");
    });
    auto* existing = get<IdentityOnly>(child);
    set<IdentityOnly>(child, *existing);
    check(identity_calls == 0 && get<IdentityOnly>(child) == existing, "Identical object was replaced");
    set<IdentityOnly>(child, {1});
    check(identity_calls == 1, "Distinct non-comparable object did not emit");
    set_parent(child, parent, false);
    set<IdentityOnly>(child, {2});
    check(identity_calls == 1 && get<IdentityOnly>(child)->value == 2,
        "Non-propagating set failed to replace payload silently");

    destroy_entity(child);
    destroy_entity(parent);
}

void factories() {
    const Factory<int> factory{.build = [](Entity self, int value) {
        create_payload<ObservableState>(self, value, "factory");
        Entity child = create_entity();
        set_parent(child, self);
        create_payload<Shared>(child, "child");
    }};
    auto first = factory(7);
    auto child = get<Children>(first)->entities.front();
    check(get<ObservableState>(first)->count == 7 && get<Shared>(child)->text == "child",
        "Factory did not construct its entity tree");
    auto existing = create_entity();
    create_payload<Standalone>(existing);
    check(factory.apply(existing, 9) == existing && get<Standalone>(existing)
        && get<ObservableState>(existing)->count == 9, "Factory application lost identity or existing data");
    destroy_tree(first);
    check(!is_alive(first) && !is_alive(child), "Factory tree was not destroyed");
    destroy_tree(existing);

    Entity failed_root{}, failed_child{};
    const Factory<> failing{.build = [&](Entity self) {
        failed_root = self;
        failed_child = create_entity();
        set_parent(failed_child, self);
        throw std::runtime_error("factory failed");
    }};
    expect_throw<std::runtime_error>([&] { failing(); });
    check(!is_alive(failed_root) && !is_alive(failed_child), "Failed factory leaked its tree");
}

struct WorldJournal : WorldTrait<WorldJournal> {
    Entity get_owner() const { return call<&WorldJournal::get_owner>(); }
    Property<Entity, &WorldJournal::get_owner> owner{*this};
};

struct JournalProvider {
    Behavior<Entity(const Component&)> owner;
};

void world_trait_lookup() {
    define(ComponentDefinition<JournalProvider>{
        .behaviors = {.owner = [](const Component& self) { return self.entity(); }},
        .implements = {implement<WorldJournal>().bind<&WorldJournal::get_owner, &JournalProvider::owner>()},
    });

    const auto first = World::create({.time_scale = 2});
    const auto second = Entity::create(first);
    World::factory.apply(second, {});
    first.add<JournalProvider>();
    const auto member = Entity::create(first);
    const auto& component = member.add<JournalProvider>();
    const auto cached = component.trait<WorldJournal>();
    check(cached && cached->entity() == first && cached->owner.get() == first,
        "Component lookup did not bind its World provider");
    check(member.trait<World>().value().entity() == first && component.trait<World>().value().entity() == first,
        "World lookup did not resolve the associated World");
    const auto clock = component.trait<WorldClock>();
    check(clock && clock->entity() == first && clock->time_scale.get() == 2,
        "Clock lookup did not use the associated World");

    check(second.world() == first && second.trait<World>().value().entity() == second && !second.trait<WorldJournal>(),
        "A World fell back to a linked World for a World Trait");
    member.set_world(second);
    check(!member.trait<WorldJournal>(), "World Trait lookup fell back to the member's local provider");
    second.add<JournalProvider>();
    check(member.trait<WorldJournal>().value().owner.get() == second && cached->owner.get() == first,
        "Changing Worlds did not isolate providers or redirected a cached Trait");

    const auto unlinked = Entity::create();
    unlinked.add<JournalProvider>();
    unlinked.set_parent(first);
    check(!unlinked.trait<World>() && !unlinked.trait<WorldJournal>() && !unlinked.trait<WorldClock>(),
        "World Trait lookup used a hierarchy parent or an unlinked local provider");
    unlinked.set_world(member);
    check(!unlinked.trait<World>() && !unlinked.trait<WorldJournal>(),
        "World Trait lookup followed a link through a non-World entity");
    expect_throw<std::invalid_argument>([&] { (void)WorldClock::attach(member); });

    first.remove<JournalProvider>();
    check(!cached->is_alive() && member.trait<WorldJournal>().value().owner.get() == second,
        "Removing a World provider invalidated an unrelated provider or kept the old Trait alive");
    second.destroy();
    check(!member.trait<World>() && !component.trait<WorldJournal>() && !member.trait<WorldClock>(),
        "A stale World link still provided World Traits");
    unlinked.destroy();
    member.destroy();
    first.destroy();
}

void world_clock_time_and_tickers() {
    using namespace std::chrono;
    Entity clock = World::create();
    const auto access = clock.trait<WorldClock>();
    check(access && access->elapsed.get() == WorldTime::zero() && !access->paused,
        "Clock Trait did not expose initial state");
    check(now(clock) == WorldTime::zero()
        && !timestamp(clock), "WorldClock did not start at zero");
    const auto epoch = sys_days{year{772} / March / 27} + hours{9};
    access->epoch = WorldTimestamp{epoch};
    check(access->timestamp.get() == WorldTimestamp{epoch} && timestamp(clock) == access->timestamp.get(),
        "WorldClock epoch incorrect");

    int minutes_seen = 0;
    int second_minutes_listener = 0;
    std::vector<WorldTime> hour_times;
    std::vector<WorldTime> half_hour_times;
    const auto minute = access->ticker(minutes{1}, [&](const Event<Tick>& event) {
        check(event.emitter == clock && event.receiver == clock && event.data->time == now(clock),
            "Ticker did not deliver at its exact deadline");
        ++minutes_seen;
    });
    check(ticker(clock, minutes{1}, [&](const Event<Tick>&) { ++second_minutes_listener; }) == minute,
        "Matching ticker did not reuse its ID");
    auto hour = ticker(clock, hours{1}, [&](const Event<Tick>& event) {
        hour_times.push_back(event.data->time);
    });
    auto half_hour = ticker(clock, hours{1}, minutes{30}, [&](const Event<Tick>& event) {
        half_hour_times.push_back(event.data->time);
    });
    check(minute != hour && hour != half_hour, "Different ticker schedules shared an ID");

    std::vector<TimeScaleChanged> speeds;
    listen<TimeScaleChanged>(clock, [&](const Event<TimeScaleChanged>& event) {
        speeds.push_back(*event.data);
    });
    access->time_scale = 2.0;
    advance_clock(clock, minutes{30});
    check(now(clock) == hours{1} && minutes_seen == 60 && second_minutes_listener == 60,
        "Scaled advance or repeated ticker listeners incorrect");
    check(hour_times == std::vector<WorldTime>{hours{1}} &&
        half_hour_times == std::vector<WorldTime>{minutes{30}}, "Ticker offsets incorrect");
    check(timestamp(clock) == WorldTimestamp{epoch + hours{1}}, "WorldClock timestamp did not advance");

    access->paused = true;
    advance_clock(clock, hours{5});
    check(now(clock) == hours{1} && minutes_seen == 60, "Paused clock advanced");
    set_paused(clock, false);
    set_time_scale(clock, 0);
    advance_clock(clock, hours{1});
    check(now(clock) == hours{1}, "Zero scale advanced");
    set_time_scale(clock, 0.5);
    advance_clock(clock, hours{1});
    check(now(clock) == minutes{90} && half_hour_times.back() == minutes{90}
        && minutes_seen == 90, "Fractional scaling or offset recurrence incorrect");
    set_time_scale(clock, 0.5);
    check(speeds.size() == 5 && speeds[0].previous_scale == 1 && speeds[0].scale == 2
        && speeds[1].paused && !speeds[2].paused && speeds[3].scale == 0,
        "Time scale or pause events were incorrect");

    std::vector<WorldTime> late_ticks;
    ticker(clock, minutes{15}, minutes{5}, [&](const Event<Tick>& event) { late_ticks.push_back(event.data->time); });
    advance_clock(clock, minutes{10});
    check(late_ticks == std::vector<WorldTime>{minutes{95}}, "Late ticker replayed past ticks or lost alignment");
    destroy_entity(clock);
}

void releasable_tickers() {
    const auto world = World::create();
    const auto first = create_ticker(world, std::chrono::seconds{1});
    const auto second = create_ticker(world, std::chrono::seconds{1});
    check(first == second, "Matching ticker acquisitions must share a schedule");
    unsigned ticks = 0;
    world.listen<Tick>([&](const Event<Tick>& event) {
        if (event.data->id == first) ++ticks;
    });
    check(release_ticker(world, first), "Could not release the first ticker acquisition");
    advance_clock(world, std::chrono::seconds{1});
    check(ticks == 1, "Releasing one acquisition removed a shared ticker");
    check(release_ticker(world, second), "Could not release the last ticker acquisition");
    advance_clock(world, std::chrono::seconds{2});
    check(ticks == 1 && !release_ticker(world, second), "Released ticker still ran");

    const auto replacement = create_ticker(world, std::chrono::seconds{1});
    check(replacement != first, "Recreated ticker reused its dead identity");
    check(release_ticker(world, replacement), "Could not release the recreated ticker");
    world.destroy_tree();
}

void world_clock_alarms_and_ordering() {
    using namespace std::chrono;
    Entity clock = World::create();
    create_payload<ObservableState>(clock);
    struct StateReaction {};
    int reactions = 0;
    observe<ObservableState>(clock, [&](const StateEvent<ObservableState>&) {
        emit<StateReaction>(clock, {});
    });
    listen<StateReaction>(clock, [&](const Event<StateReaction>&) {
        ++reactions;
        check(now(clock) == seconds{1}, "Nested event ran after the clock advanced to a later deadline");
    });
    std::vector<int> order;
    ticker(clock, seconds{1}, [&](const Event<Tick>& event) {
        auto second = static_cast<int>(duration_cast<seconds>(event.data->time).count());
        order.push_back(second * 10);
        check(now(clock) == event.data->time, "Clock was not at ticker deadline");
        if (second == 1) {
            set<ObservableState>(clock, {25, "updated by ticker"});
            timer(clock, milliseconds{500}, [&] {
                check(now(clock) == milliseconds{1500}, "Nested timer deadline wrong");
                order.push_back(15);
            });
        }
        if (second == 2) {
            check(get<ObservableState>(clock)->count == 25, "Next ticker ran before queued state change");
        }
    });
    alarm(clock, seconds{1}, [&](WorldTime deadline) {
        check(deadline == seconds{1} && now(clock) == deadline, "Alarm deadline incorrect");
        check(get<ObservableState>(clock)->count == 25, "Alarm ran before queued ticker changes");
        order.push_back(11);
        timer(clock, WorldTime::zero(), [&] { order.push_back(12); });
    });
    const auto epoch = sys_days{year{1500} / January / 1};
    set_epoch(clock, WorldTimestamp{epoch});
    alarm(clock, WorldTimestamp{epoch + seconds{2}}, [&] { order.push_back(21); });

    advance_clock(clock, seconds{3});
    check(order == std::vector{10, 11, 12, 15, 20, 21, 30},
        "Tickers and alarms did not run in deadline and registration order");
    check(now(clock) == seconds{3}, "Advance did not finish at target time");
    check(reactions == 1, "Nested ticker reaction was lost");
    timer(clock, seconds{1}, [&] { order.push_back(41); });
    advance_clock(clock, seconds{2});
    check(order == std::vector{10, 11, 12, 15, 20, 21, 30, 40, 41, 50},
        "Timer fired at wrong time or an alarm repeated");
    destroy_entity(clock);
}

void world_clock_lifecycle() {
    using namespace std::chrono;
    Entity clock = World::create();
    int ticks = 0;
    auto old_id = ticker(clock, seconds{1}, [&](const Event<Tick>&) {
        ++ticks;
        if (now(clock) == seconds{1}) set_paused(clock, true);
    });
    advance_clock(clock, seconds{10});
    check(now(clock) == seconds{1} && ticks == 1, "Pause during advance failed");
    set_paused(clock, false);
    timer(clock, seconds{1}, [&] { advance_clock(clock, seconds{2}); });
    advance_clock(clock, seconds{1});
    check(now(clock) == seconds{4} && ticks == 4, "Nested advance corrupted clock progression");
    alarm(clock, seconds{5}, [] { throw std::runtime_error("alarm failed"); });
    expect_throw<std::runtime_error>([&] { advance_clock(clock, seconds{1}); });
    check(now(clock) == seconds{5}, "Failed alarm lost elapsed time");
    advance_clock(clock, seconds{1});
    check(now(clock) == seconds{6} && ticks == 6, "Failed alarm remained scheduled or blocked clock");

    expect_throw<std::invalid_argument>([&] { set_time_scale(clock, -1); });
    expect_throw<std::invalid_argument>([&] { set_time_scale(clock, std::numeric_limits<double>::infinity()); });
    expect_throw<std::invalid_argument>([&] { advance_clock(clock, seconds{-1}); });
    expect_throw<std::invalid_argument>([&] { create_ticker(clock, WorldTime::zero()); });
    expect_throw<std::invalid_argument>([&] { create_ticker(clock, seconds{1}, seconds{-1}); });
    expect_throw<std::invalid_argument>([&] { alarm(clock, seconds{1}, [] {}); });
    expect_throw<std::invalid_argument>([&] { timer(clock, seconds{-1}, [] {}); });
    expect_throw<std::logic_error>([&] { alarm(clock, WorldTimestamp{}, [] {}); });

    timer(clock, seconds{1}, [&] { WorldClock::detach(clock); });
    advance_clock(clock, seconds{10});
    check(!clock.trait<WorldClock>() && get<Observers>(clock)->entries.empty(),
        "Destroying WorldClock in a callback retained its ticker subscriptions");
    (void)WorldClock::attach(clock);
    int new_ticks = 0;
    auto new_id = ticker(clock, seconds{1}, [&](const Event<Tick>&) { ++new_ticks; });
    advance_clock(clock, seconds{1});
    check(new_id != old_id && new_ticks == 1 && ticks == 7 && now(clock) == seconds{1},
        "Recreated WorldClock reused obsolete schedules or time");
    destroy_entity(clock);
}

void independent_world_clocks() {
    using namespace std::chrono;
    Entity first = World::create();
    Entity second = World::create();
    set_parent(second, first);
    set_time_scale(second, 3);

    int first_ticks = 0;
    int second_ticks = 0;
    ticker(first, seconds{1}, [&](const Event<Tick>&) { ++first_ticks; });
    auto second_id = create_ticker(second, seconds{1});
    listen<Tick>(first, [&](const Event<Tick>& event) {
        if (event.emitter == second && event.data->id == second_id) ++second_ticks;
    });
    advance_clock(second, seconds{1});
    check(now(first) == WorldTime::zero() && now(second) == seconds{3}
        && first_ticks == 0 && second_ticks == 3, "WorldClock instances shared time or ticker subscriptions");
    advance_clock(first, seconds{1});
    check(now(first) == seconds{1} && now(second) == seconds{3} && first_ticks == 1,
        "First WorldClock did not advance independently");
    destroy_tree(first);
}

struct WorldActor {
    Behavior<void(const Component&)> schedule;
};

struct ActorState {
    int alarms = 0;
};

void worlds() {
    using namespace std::chrono;
    define(ComponentDefinition<WorldActor>{
        .behaviors = {[](const Component& self) {
            timer(self.world(), minutes{10}, [entity = self.entity()] {
                ++get<ActorState>(entity)->alarms;
            });
        }},
        .shared = {require_payload<ActorState>()}
    });

    auto epoch = WorldTimestamp{sys_days{year{772} / March / 27}};
    auto parent = World::create();
    auto world = World::create({.epoch = epoch, .time_scale = 2.0, .paused = true});
    const auto world_role = world.trait<World>();
    const auto clock = world.trait<WorldClock>();
    check(world_role && world_role->entity() == world && clock,
        "World::create did not create the World and its clock");
    check(clock->timestamp.get() == epoch && clock->elapsed.get() == WorldTime::zero()
        && clock->time_scale.get() == 2.0
        && clock->paused.get(), "World::create did not configure clock state");

    set_parent(world, parent);
    check(get<Parent>(world)->entity == parent, "World could not have another World as parent");
    Entity ordinary = create_entity();
    set_parent(world, ordinary);
    check(get<Parent>(world)->entity == ordinary, "World parent was unexpectedly restricted");
    set_parent(world, parent);
    destroy_entity(ordinary);

    Entity actor = create_entity();
    auto& state = actor.add(ActorState{});
    check(&state == get<ActorState>(actor), "Entity::add did not create a shared payload");
    expect_throw<std::logic_error>([&] { actor.add(ActorState{}); });
    expect_throw<std::invalid_argument>([] { Entity::None.add(ActorState{}); });
    auto& actor_component = create_component<WorldActor>(actor);
    check(actor_component.world() == Entity::None && actor.world() == Entity::None,
        "Missing WorldRef did not resolve to the null Entity");
    expect_throw<std::invalid_argument>([&] { timer(actor_component.world(), minutes{1}, [] {}); });
    set_world(actor, world);
    check(actor_component.world() == world && actor.world() == world && get_world(actor) == world,
        "World lookup helpers did not resolve the same Entity");
    component_behaviors<WorldActor>().schedule(actor_component);
    int world_ticks = 0;
    ticker(actor_component.world(), minutes{5}, [&](const Event<Tick>&) { ++world_ticks; });
    clock->advance(minutes{5});
    check(now(world) == WorldTime::zero() && get<ActorState>(actor)->alarms == 0,
        "Factory's paused clock advanced");
    set_paused(actor_component.world(), false);
    advance_clock(actor_component.world(), minutes{5});
    check(now(world) == minutes{10} && get<ActorState>(actor)->alarms == 1 && world_ticks == 2
        && now(parent) == WorldTime::zero(), "Component alarm did not use its referenced World clock");

    Entity unrelated = create_entity();
    actor_component.set_world(unrelated);
    check(actor_component.world() == Entity::None,
        "World link rejected an ordinary entity or resolved it as a World");
    World::factory.apply(unrelated, {});
    check(actor_component.world() == unrelated, "World lookup did not recognize a newly installed World Trait");
    destroy_entity(unrelated);
    check(actor_component.world() == Entity::None, "Stale World link did not resolve to null");
    actor.set_world(world);
    check(actor_component.world() == world, "Entity setter did not update its World");
    actor.set_world(Entity::None);
    check(actor.world() == Entity::None, "Null World did not clear association");
    actor_component.set_world(world);
    destroy_entity(world);
    check(actor_component.world() == Entity::None, "Destroyed World link did not resolve to null");
    expect_throw<std::invalid_argument>([&] { timer(actor_component.world(), minutes{1}, [] {}); });
    check(is_alive(actor) && is_alive(parent), "Destroying a World destroyed linked or parent entities");
    destroy_entity(actor);
    destroy_entity(parent);

    Entity existing = create_entity();
    create_payload<Standalone>(existing);
    expect_throw<std::invalid_argument>([&] { World::factory.apply(existing, {.time_scale = -1}); });
    check(!existing.trait<World>() && !existing.trait<WorldClock>(),
        "Invalid World configuration partially populated existing entity");
    check(World::factory.apply(existing, {.time_scale = 3}) == existing && get<Standalone>(existing)
        && existing.trait<World>() && existing.trait<WorldClock>(),
        "World factory application lost existing identity or payload");
    destroy_entity(existing);
}

void wrapper_hierarchy() {
    const auto root = Entity::create();
    const auto wrapper = Entity::create();
    const auto first = Entity::create();
    const auto second = Entity::create();
    wrapper.set_parent(root);
    wrapper.add<WrapperOf>();
    first.set_parent(wrapper);
    check(root.children().size() == 1 && root.children().front() == wrapper
        && wrapper.children().size() == 1 && wrapper.children().front() == first,
        "Mixed hierarchy could not enumerate children");
    check(wrapper.get<Child>()->entity == first && !wrapper.get<Children>()
        && !wrapper.component<ParentOf>(), "Wrapper allocated multi-child storage");
    expect_throw<std::invalid_argument>([&] { second.set_parent(wrapper); });
    expect_throw<std::invalid_argument>([&] { wrapper.set_child(root); });
    check(wrapper.children().front() == first && !second.get<Parent>(), "Failed attachment changed links");

    int events = 0;
    root.listen<int>([&](const Event<int>& event) {
        check(event.emitter == first && event.receiver == root, "Wrong mixed hierarchy event route");
        ++events;
    });
    first.emit(1);
    first.set_parent(wrapper, false);
    first.emit(2);
    check(events == 1, "Wrapper did not honor Parent propagation");

    const auto* parent_link = first.get<Parent>();
    const auto* child_component = first.component<ChildOf>();
    int parent_changes = 0;
    first.observe<Parent>([&](const StateEvent<Parent>&) { ++parent_changes; });
    wrapper.add<ParentOf>();
    check(wrapper.component<ParentOf>() && !wrapper.component<WrapperOf>() && !wrapper.get<Child>()
        && wrapper.get<Children>()->entities == std::vector{first}, "Wrapper expansion failed");
    wrapper.add<WrapperOf>();
    check(wrapper.component<WrapperOf>() && !wrapper.component<ParentOf>() && !wrapper.get<Children>()
        && wrapper.get<Child>()->entity == first, "Single-child parent contraction failed");
    check(first.get<Parent>() == parent_link && parent_link->entity == wrapper && !parent_link->propagate
        && first.component<ChildOf>() == child_component && parent_changes == 0,
        "Changing parent representation modified the child's link");
    first.emit(3);
    check(events == 1, "Changing parent representation altered propagation");

    second.set_parent(root);
    const auto* root_children = root.get<Children>();
    expect_throw<std::invalid_argument>([&] { root.add<WrapperOf>(); });
    check(root.component<ParentOf>() && !root.component<WrapperOf>() && !root.get<Child>()
        && root.get<Children>() == root_children && root_children->entities == std::vector{wrapper, second}
        && wrapper.get<Parent>()->entity == root && second.get<Parent>()->entity == root,
        "Failed wrapper contraction altered the hierarchy");
    wrapper.set_child(second);
    check(!first.get<Parent>()->entity && second.get<Parent>()->entity == wrapper
        && root.children().size() == 1, "Replacing wrapper child left inconsistent links");
    const auto copy = clone_tree(wrapper, root);
    check(copy.component<WrapperOf>() && !copy.get<Children>() && copy.children().size() == 1
        && copy.children().front() != second && copy.children().front().get<Parent>()->entity == copy,
        "Cloning a wrapper lost its hierarchy type or children");
    const auto copied_child = copy.children().front();
    wrapper.destroy();
    check(second.is_alive() && !second.get<Parent>()->entity, "Destroying wrapper did not detach child");
    root.destroy_tree();
    check(!copy.is_alive() && !copied_child.is_alive(), "Mixed hierarchy destruction omitted wrapper descendants");
    first.destroy();
    second.destroy();

    const auto empty = Entity::create();
    empty.add<ParentOf>();
    empty.add<WrapperOf>();
    check(empty.component<WrapperOf>() && !empty.component<ParentOf>() && !empty.get<Children>()
        && empty.children().empty(), "Empty parent contraction failed");
    empty.add<ParentOf>();
    check(empty.component<ParentOf>() && !empty.component<WrapperOf>() && !empty.get<Child>()
        && empty.children().empty(), "Empty wrapper expansion failed");
    empty.destroy();
}

void entity_registries() {
    auto world = World::create();
    auto other_world = World::create();
    auto player = Entity::create(world);
    check(world.trait<EntityRegistry>() && other_world.trait<EntityRegistry>(),
        "World factory omitted the EntityRegistry");
    check(find_entity(world, "player") == Entity::None, "Empty registry returned an entity");
    check(player.is_alive() && player.world() == world && !player.get<Parent>(),
        "Entity creation did not establish the World reference independently of hierarchy");

    const auto registry = world.trait<EntityRegistry>();
    check(registry.has_value(), "World factory omitted the EntityRegistry Trait");
    registry->insert("player", player);
    auto other_player = Entity::create_named(other_world, "player");
    check(other_player.is_alive() && other_player.world() == other_world,
        "Named entity creation omitted its World reference");
    check(registry->find("player") == player && find_entity(other_world, "player") == other_player,
        "Named lookup crossed registry boundaries");
    auto name = std::string{"alias"};
    register_entity(world, name, player);
    name.clear();
    check(find_entity(world, "alias") == player && find_entity(world, "Player") == Entity::None,
        "Registry did not own its names or preserve case");

    World::factory.apply(world, {.time_scale = 2.0});
    check(find_entity(world, "player") == player, "Reapplying World factory discarded registry entries");
    player.destroy();
    auto replacement = Entity::create();
    check(find_entity(world, "player") == Entity::None && find_entity(world, "alias") == Entity::None,
        "Stale entry resolved to a subsequently allocated Entity");
    register_entity(world, "player", replacement);
    register_entity(world, "player", other_player);
    check(find_entity(world, "player") == other_player, "Re-registering a name failed");
    expect_throw<std::invalid_argument>([&] { register_entity(world, "player", player); });
    check(find_entity(world, "player") == other_player, "Invalid registration overwrote a live entry");

    check(find_entity(replacement, "player") == Entity::None && find_entity(Entity::None, "player") == Entity::None,
        "Lookup without a registry failed");
    expect_throw<std::invalid_argument>([&] { register_entity(replacement, "player", other_player); });
    expect_throw<std::invalid_argument>([&] { (void)Entity::create_named(replacement, "player"); });
    expect_throw<std::invalid_argument>([] { (void)Entity::create_named(Entity::None, "player"); });
    (void)EntityRegistry::attach(replacement);
    register_entity(replacement, "player", other_player);
    check(find_entity(replacement, "player") == other_player, "Standalone registry lookup failed");
    EntityRegistry::detach(replacement);
    (void)EntityRegistry::attach(replacement);
    check(find_entity(replacement, "player") == Entity::None, "Recreated registry retained owned entries");

    world.destroy();
    check(find_entity(world, "player") == Entity::None && other_player.is_alive(),
        "Destroying a registry affected a registered Entity");
    other_world.destroy();
    replacement.destroy();
    other_player.destroy();
}

void clone_templates() {
    struct TemplateMarker {};
    struct TemplateData { std::string text; };
    define(ComponentDefinition<TemplateMarker>{
        .shared = {require_payload<TemplateData>()},
        .owned = {require_payload<Owned>([] { return std::make_unique<Owned>(42); })},
    });

    const auto world = World::create();
    const auto source = Entity::create(world);
    source.set_parent(world, false);
    source.add(TemplateData{"original"});
    source.add<TemplateMarker>().get<Owned>()->value = 99;
    const auto child = Entity::create(world);
    child.set_parent(source, false);
    child.add(TemplateData{"child"});

    const auto detached = clone_tree(source);
    check(detached != source && detached.world() == world && !detached.get<Parent>(),
        "Unparented clone did not retain the source World without attaching");
    check(detached.component<TemplateMarker>() && detached.children().size() == 1
        && detached.children().front().world() == world
        && detached.children().front().get<Parent>()->entity == detached,
        "Unparented clone did not rebuild its subtree");
    detached.destroy_tree();

    const auto copy = clone_tree(source, world);
    check(copy != source && copy.world() == world, "Clone lost independent identity or world");
    check(copy.component<TemplateMarker>() && copy.component<TemplateMarker>()->get<Owned>()->value == 42,
          "Clone did not recreate component-owned runtime data");
    check(copy.get<TemplateData>()->text == "original", "Clone lost shared data");
    copy.get<TemplateData>()->text = "changed";
    check(source.get<TemplateData>()->text == "original", "Clone shared its source payload");
    const auto descendants = copy.get<Children>()->entities;
    check(descendants.size() == 1 && descendants.front() != child &&
          descendants.front().get<TemplateData>()->text == "child", "Clone did not copy descendants");
    expect_throw<std::invalid_argument>([&] { (void)clone_tree(source, child); });
    expect_throw<std::invalid_argument>([&] { (void)clone_tree(world); });

    const auto destination = World::create();
    int attachments = 0;
    const auto observer = destination.observe<Children>([&](const StateEvent<Children>& event) {
        ++attachments;
        check(event.data->previous->entities.empty() && event.data->current->entities.size() == 1,
            "Clone attachment did not emit a single insertion");
        const auto attached = event.data->current->entities.front();
        check(attached.world() == destination && attached.component<TemplateMarker>()
            && attached.children().size() == 1 && attached.children().front().world() == destination
            && attached.children().front().get<TemplateData>()->text == "child",
            "Destination observed an incomplete clone");
    });
    const auto transferred = clone_tree(source, destination);
    check(attachments == 1 && transferred.get<Parent>()->entity == destination,
        "Clone did not attach once to its destination");
    destination.unobserve(observer);
    destination.destroy_tree();

    world.destroy_tree();
}

void verify_history() {
    const auto history = Entity::create();
    const auto target = Entity::create();
    const auto access = history.trait<History>();
    check(!access, "Entity unexpectedly started with History");
    const auto attached = History::attach(history);
    int changes = 0;
    history.observe<HistoryState>([&](const StateEvent<HistoryState>& event) {
        check(event.data->current->entries == inspect_history(history).entries, "History event is not committed");
        ++changes;
    });
    pop_history(history);
    check(!attached.current.get() && changes == 0, "Empty history changed");
    attached.replace({"home"});
    attached.push({"details", target});
    check(attached.current.get() == HistoryEntry{"details", target} &&
        attached.state.get() == inspect_history(history), "History push lost entry");
    replace_history(history, {"details", target});
    replace_history(history, {"other"});
    check(inspect_history(history).entries.size() == 2, "Replace changed depth");
    pop_history(history);
    check(inspect_history(history).current() == HistoryEntry{"home"}, "Pop did not restore previous entry");
    pop_history(history);
    check(!inspect_history(history).current() && changes == 5, "History emitted incorrect changes");
    check(History::detach(history) && !attached.is_alive() && history.get<HistoryState>(),
        "Detaching History retained its provider or erased its shared history");
    check(History::attach(history).is_alive() && !attached.is_alive(), "History reused a detached provider");
    history.destroy();
    check(target.is_alive(), "History owned its referenced entity");
    target.destroy();
}

void hierarchy_state_events() {
    const auto child = Entity::create();
    const auto parent = Entity::create();
    const auto wrapper = Entity::create();
    int parents = 0, lists = 0, slots = 0;
    child.observe<Parent>([&](const StateEvent<Parent>& event) {
        const auto& link = *event.data->current;
        check(*child.get<Parent>() == link, "Parent event did not describe committed state");
        if (link.entity) {
            check(std::ranges::find(link.entity->children(), child) != link.entity->children().end(),
                "Parent observer saw an incomplete hierarchy");
        }
        ++parents;
    });
    parent.observe<Children>([&](const StateEvent<Children>& event) {
        check(event.data->current->entities == parent.get<Children>()->entities,
            "Children event did not describe committed state");
        ++lists;
    });
    wrapper.observe<Child>([&](const StateEvent<Child>& event) {
        check(*event.data->current == *wrapper.get<Child>(), "Child event did not describe committed state");
        ++slots;
    });
    child.set_parent(parent);
    child.set_parent(parent);
    check(parents == 1 && lists == 1, "Parenting emitted duplicate or missing events");
    wrapper.set_child(child, false);
    check(parents == 2 && lists == 2 && slots == 1, "Reparenting did not notify both containers and the child");
    child.set_parent(wrapper, true);
    check(parents == 3 && slots == 1, "Changing propagation did not update just Parent");
    child.clear_parent();
    check(parents == 4 && slots == 2, "Detaching did not notify the wrapper and child");
    child.set_parent(parent);
    parent.destroy();
    check(parents == 6 && lists == 3 && !child.get<Parent>()->entity, "Destroying a parent did not notify its surviving child");
    child.destroy();
    wrapper.destroy();
}

}

void verify_localization() {
    using namespace iroha;
    constexpr char english[] = "locale: en\nmessages:\n  inventory.count: |\n    .input {$count :number}\n    .match $count\n    one {{One item}}\n    * {{Many items: {$count}}}\n";
    constexpr unsigned char japanese[] = {'l','o','c','a','l','e',':',' ','j','a','\n',
        'm','e','s','s','a','g','e','s',':',' ','{','t','e','s','t',':',' ','J','P','}','\n'};
    auto catalogs = std::make_shared<Catalogs>();
    catalogs->add_catalog(english);
    catalogs->add_catalog(japanese);
    catalogs->add_catalog_yaml("locale: fr\nmessages:\n  inventory.count: 'Articles : {$count :number}'\n");
    const auto number = "inventory.count"_t(arg("count", 1));
    check(std::holds_alternative<std::int64_t>(number.arguments().at("count")), "Number lost its type");
    const auto singular = resolve_text(number, {{"en"}, catalogs});
    if (singular.value != "One item") {
        for (const auto& diagnostic : singular.diagnostics) std::cerr << diagnostic << '\n';
        throw std::runtime_error("MF2 plural selection failed: " + singular.value);
    }
    check(resolve_text(number, {{"fr-CA"}, catalogs}).value.find("Articles") != std::string::npos,
        "Regional locale did not fall back to French");
    catalogs->add_catalog_yaml("locale: zh-Hant\nmessages: {test: Traditional}\n");
    catalogs->add_catalog_yaml("locale: en\nmessages: {test: English}\n");
    check(resolve_text("test"_t, {{"fr", "zh-Hant-TW", "ja"}, catalogs}).value == "Traditional",
        "Lookup did not exhaust the preferred script before considering the next language");
    check(resolve_text("test"_t, {{"ja", "zh-Hant-TW"}, catalogs}).value == "JP",
        "Reordering the locale list did not change the result");
    check(resolve_text("test"_t, {{"fr", "de"}, catalogs}).value == "English",
        "Configured fallback locale was not used after the preference list");
    const auto invalid_preference = resolve_text("test"_t, {{"invalid!", "ja"}, catalogs});
    check(invalid_preference.value == "JP" && !invalid_preference.diagnostics.empty(),
        "Invalid preference prevented later locale lookup");
    check(resolve_text("test"_t, {{"ja"}, catalogs}).value == "JP", "Length-delimited catalog did not load");
    check(resolve_text(TextLiteral{"{$not_a_pattern}"}).value == "{$not_a_pattern}", "Literal was formatted");
    const auto fallback = "absent"_t(arg("name", "Ada")).fallback("Hello, {$name}!");
    check(resolve_text(fallback).value.find("Ada") != std::string::npos, "Inline fallback did not bind arguments");
    const auto missing = resolve_text("unknown"_t);
    check(!missing.diagnostics.empty() && missing.value != "unknown", "Missing translation appeared resolved");
    const auto broken = resolve_text("broken"_t.fallback("{$unbound}"));
    check(!broken.diagnostics.empty(), "Formatting failure lost its diagnostic");

    const auto directory = std::filesystem::temp_directory_path() /
        ("iroha-catalog-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(directory);
    std::filesystem::create_directory(directory / "combat");
    std::ofstream(directory / "de.yaml") << "locale: de\nmessages: {combat.defeated: Besiegt}\n";
    std::ofstream(directory / "combat" / "de.yaml")
        << "locale: de\nmessages:\n  combat:\n    loot:\n      found: Gefunden\n";
    std::ofstream(directory / "duplicate.yaml")
        << "locale: de\nmessages: {combat.defeated: A, combat: {defeated: B}}\n";
    std::ofstream(directory / "invalid.yaml") << "messages: [";
    std::ofstream(directory / "ignored.txt") << "locale: en\nmessages: {test: ignored}\n";
    auto report = catalogs->add_catalog_directory(directory);
    std::filesystem::remove_all(directory);
    check(report.loaded == 2 && report.diagnostics.size() == 2
        && resolve_text("combat.defeated"_t, {{"de"}, catalogs}).value == "Besiegt"
        && resolve_text("combat.loot.found"_t, {{"de"}, catalogs}).value == "Gefunden",
        "Catalog directory scanning or same-locale merging failed");
}

void verify_system_locales() {
    using namespace iroha;
    auto set_locale_env = [](const char* name, const char* value) {
#ifdef _WIN32
        check(_putenv_s(name, value) == 0, "Could not set locale test environment");
#else
        check((*value ? setenv(name, value, 1) : unsetenv(name)) == 0,
            "Could not set locale test environment");
#endif
    };
    for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG", "LANGUAGE"}) set_locale_env(name, "");
#ifdef _WIN32
    const auto locales = system_locales();
    check(!locales.empty() && !locales.front().empty(), "Windows returned no user locale preferences");
#endif
    set_locale_env("LANGUAGE", "fr_CA:fr_CA:es");
    check(system_locales() == std::vector<std::string>{"fr-CA", "es"},
        "LANGUAGE alone did not override system settings");
    set_locale_env("LC_MESSAGES", "de_DE.UTF-8");
    set_locale_env("LANG", "ja_JP.UTF-8");
    check(system_locales() == std::vector<std::string>{"fr-CA", "es", "de-DE"},
        "Environment locale preferences were not normalized and ordered");
    set_locale_env("LC_ALL", "C.UTF-8");
    check(system_locales().empty(), "The POSIX locale did not suppress translation preferences");
    set_locale_env("LC_ALL", "");
    set_locale_env("LC_MESSAGES", "");
    set_locale_env("LANGUAGE", "");
    check(system_locales() == std::vector<std::string>{"ja-JP"}, "LANG did not override system settings");
}

struct CounterTrait : iroha::Trait<CounterTrait> {
    int read() const { return call<&CounterTrait::read>(); }
    void increment(int amount) { call<&CounterTrait::increment>(amount); }
    void write(int value) { call<&CounterTrait::write>(value); }
    iroha::Property<int, &CounterTrait::read, &CounterTrait::write> value{*this};
    iroha::Property<int, &CounterTrait::read> snapshot{*this};
};

static_assert(!std::is_assignable_v<decltype(CounterTrait::snapshot)&, int>);

template <int Initial>
struct TraitCounter {
    iroha::Behavior<int(const iroha::Component&)> read;
    iroha::Behavior<void(const iroha::Component&, int)> increment;
    iroha::Behavior<void(const iroha::Component&, int)> write;
};

void verify_traits() {
    using namespace iroha;
    auto define_counter = []<int Initial>(Behavior<void(const Component&)> initializer = {}) {
        using Counter = TraitCounter<Initial>;
        define(ComponentDefinition<Counter>{
            .behaviors = {
                .read = [](const Component& self) { return *self.get<int>(); },
                .increment = [](const Component& self, int amount) { *self.get<int>() += amount; },
                .write = [](const Component& self, int value) { *self.get<int>() = value; },
            },
            .owned = {require_payload<int>([] { return std::make_unique<int>(Initial); })},
            .on = {.initialize = std::move(initializer)},
            .implements = {implement<CounterTrait>()
                .bind<&CounterTrait::read, &Counter::read>()
                .template bind<&CounterTrait::increment, &Counter::increment>()
                .template bind<&CounterTrait::write, &Counter::write>()},
        });
    };
    define_counter.operator()<1>();
    define_counter.operator()<10>();
    define_counter.operator()<20>([](const Component&) { throw std::runtime_error("initializer failed"); });

    const auto entity = Entity::create();
    check(!CounterTrait{}.is_alive(), "Unbound Trait was alive");
    check(!entity.trait<CounterTrait>(), "Empty Entity returned a Trait");
    try { entity.add<TraitCounter<20>>(); } catch (const std::runtime_error&) {}
    check(!entity.trait<CounterTrait>(), "Failed initializer left a Trait provider");
    entity.add<TraitCounter<1>>();
    auto counter = entity.trait<CounterTrait>();
    check(counter && counter->is_alive() && counter->read() == 1, "Trait lookup or read failed");
    check(counter->entity() == entity, "Trait did not return its bound Entity");
    counter->increment(3);
    check(counter->read() == 4, "Trait invocation did not update owned state");
    auto property = entity.trait<CounterTrait>()->value;
    property = 9;
    const int snapshot = counter->snapshot;
    check(snapshot == 9 && counter->value.get() == 9, "Property dispatch failed");
    counter->value = 4;
    bool conflict = false;
    try { entity.add<TraitCounter<10>>(); } catch (const std::logic_error&) { conflict = true; }
    check(conflict && !entity.component<TraitCounter<10>>() && counter->read() == 4, "Duplicate Trait provider survived");
    entity.remove<TraitCounter<1>>();
    check(!entity.trait<CounterTrait>(), "Removed provider still resolves");
    check(entity.is_alive() && !counter->is_alive(), "Trait remained alive after provider removal");
    check(counter->entity() == entity, "Expired Trait lost its Entity handle");
    entity.add<TraitCounter<1>>();
    check(!counter->is_alive() && entity.trait<CounterTrait>()->is_alive(), "Replacement revived an old Trait");
    bool stale = false;
    try { (void)property.get(); } catch (const std::logic_error&) { stale = true; }
    check(stale, "Old Trait handle reached a replacement Component");
    entity.remove<TraitCounter<1>>();
    entity.add<TraitCounter<10>>();
    const auto alternate = entity.trait<CounterTrait>();
    check(!counter->is_alive() && alternate && alternate->is_alive() && alternate->read() == 10,
        "Alternative Trait provider failed");
    entity.destroy();
    check(!alternate->is_alive() && !entity.trait<CounterTrait>(), "Destroyed Entity still provides a Trait");
}

int main() {
    try {
        verify_localization();
        verify_system_locales();
        component_lifetimes();
        verify_traits();
        entity_methods();
        failed_creation();
        payload_requirements();
        component_initializers();
        component_lifecycles();
        seeded_owned_payloads();
        observe_owned_payloads();
        observable_hierarchy();
        observable_component();
        general_events();
        observable_failures();
        change_aware_updates();
        factories();
        world_trait_lookup();
        world_clock_time_and_tickers();
        releasable_tickers();
        world_clock_alarms_and_ordering();
        world_clock_lifecycle();
        independent_world_clocks();
        worlds();
        entity_registries();
        wrapper_hierarchy();
        clone_templates();
        handles();
        verify_history();
        hierarchy_state_events();
        std::cout << "CAT tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
