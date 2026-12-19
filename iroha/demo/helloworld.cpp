#include <iostream>
#include <string>

import iroha;

using namespace iroha;

struct Name {
    std::string value = "world";
    bool operator==(const Name&) const = default;
};

struct GreetingCount {
    int value = 0;
};

struct Greeter {
    Behavior<void(const Component&)> greet;
};

struct Renamer {
    Behavior<void(const Component&, const std::string&)> rename;
};

int main() {
    define(ComponentDefinition<Greeter>{
        .behaviors = {
            .greet = [](const Component& self) {
                auto& name = *self.shared<Name>();
                auto& count = *self.get<GreetingCount>();

                std::cout << "Hello, " << name.value << "! (greeting "
                          << ++count.value << ")\n";
            }
        },
        .shared = {require_payload<Name>()},
        .owned = {require_payload<GreetingCount>()},
        .initializer = [](const Component& self) {
            component_behaviors<Greeter>().greet(self);
        }
    });

    define(ComponentDefinition<Renamer>{
        .behaviors = {
            .rename = [](const Component& self, const std::string& name) {
                set<Name>(self.entity(), Name{name});
            }
        },
        .shared = {require_payload<Name>()}
    });

    Entity entity = create_entity();
    create_payload<Name>(entity, "world");

    create_component<Greeter>(entity);
    const auto& renamer = create_component<Renamer>(entity);

    observe<Name>(entity, [](const StateEvent<Name>& event) {
        if (const auto* greeter = find_component<Greeter>(event.receiver)) {
            component_behaviors<Greeter>().greet(*greeter);
        }
    });

    component_behaviors<Renamer>().rename(renamer, "Iroha");
    component_behaviors<Renamer>().rename(renamer, "Iroha"); // Unchanged; no greeting.

    // Recreating the Greeter resets its owned count and keeps the shared name.
    destroy_component<Greeter>(entity);
    create_component<Greeter>(entity);

    destroy_entity(entity);
}
