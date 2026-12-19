#include <iostream>
#include <string>

import iroha;

using namespace iroha;

struct Name {
    std::string value = "world";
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
                auto& name = *get<Name>(self.entity());
                auto& count = *get<GreetingCount>(self.entity(), self.id());

                std::cout << "Hello, " << name.value << "! (greeting "
                          << ++count.value << ")\n";
            }
        },
        .shared = {require_payload<Name>()},
        .owned = {require_payload<GreetingCount>()}
    });

    define(ComponentDefinition<Renamer>{
        .behaviors = {
            .rename = [](const Component& self, const std::string& name) {
                get<Name>(self.entity())->value = name;
            }
        },
        .shared = {require_payload<Name>()}
    });

    Entity entity = create_entity();
    create_payload<Name>(entity, "world");

    const auto& greeter = create_component<Greeter>(entity);
    const auto& renamer = create_component<Renamer>(entity);

    const auto& greetings = component_behaviors<Greeter>();
    greetings.greet(greeter);

    component_behaviors<Renamer>().rename(renamer, "Iroha");
    greetings.greet(greeter);

    // Recreating the Greeter resets its owned count and keeps the shared name.
    destroy_component<Greeter>(entity);
    create_component<Greeter>(entity);

    if (const auto* recreated = find_component<Greeter>(entity)) {
        greetings.greet(*recreated);
    }

    destroy_entity(entity);
}
