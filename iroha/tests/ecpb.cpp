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

}

int main() {
    try {
        component_lifetimes();
        failed_creation();
        payload_requirements();
        handles();
        std::cout << "ECPB tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
