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

struct Greeting : Trait<Greeting> {
    void greet() const { call<&Greeting::greet>(); }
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
        .on = {
            .initialize = [](const Component& self) {
                self.call<&Greeter::greet>();
            },
        },
        .implements = {implement<Greeting>().bind<&Greeting::greet, &Greeter::greet>()},
    });

    define(ComponentDefinition<Renamer>{
        .behaviors = {
            .rename = [](const Component& self, const std::string& name) {
                self.entity().set(Name{name});
            }
        },
        .shared = {require_payload<Name>()}
    });

    Entity entity = Entity::create();
    entity.add(Name{"world"});

    entity.add<Greeter>();
    const auto& renamer = entity.add<Renamer>();

    entity.observe<Name>([](const StateEvent<Name>& event) {
        if (auto greeting = event.receiver.trait<Greeting>()) {
            greeting->greet();
        }
    });

    component_behaviors<Renamer>().rename(renamer, "Iroha");
    component_behaviors<Renamer>().rename(renamer, "Iroha"); // Unchanged; no greeting.

    // Recreating the Greeter resets its owned count and keeps the shared name.
    entity.remove<Greeter>();
    entity.add<Greeter>();

    entity.destroy();
}
