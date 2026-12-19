#include <algorithm>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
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
    component_behaviors<First>().increment(first);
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
    for (auto entity : allocated) {
        check(destroy_entity(entity), "Concurrent allocation produced invalid handle");
    }
}

struct Initialized {};
struct BadInitializer {};

void component_initializers() {
    define(ComponentDefinition<Initialized>{
        .shared = {require_payload<Shared>()},
        .owned = {require_payload<Owned>([] { return std::make_unique<Owned>(5); })},
        .initializer = [](const Component& self) {
            check(find_component<Initialized>(self.entity()) == &self, "Initializer cannot find its instance");
            check(self.get<Owned>() && self.shared<Shared>(), "Initializer ran before payload construction");
            self.get<Owned>()->value++;
            self.shared<Shared>()->text += "init";
        }
    });
    define(ComponentDefinition<BadInitializer>{
        .shared = {require_payload<Shared>(), require_payload<NewShared>()},
        .owned = {require_payload<Owned>([] { return std::make_unique<Owned>(1); })},
        .initializer = [](const Component&) { throw std::runtime_error("initializer failed"); }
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
    component_behaviors<Attacker>().attack(attacker, 5);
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

}

int main() {
    try {
        component_lifetimes();
        failed_creation();
        payload_requirements();
        component_initializers();
        observable_hierarchy();
        observable_component();
        general_events();
        observable_failures();
        change_aware_updates();
        factories();
        handles();
        std::cout << "ECPB tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
