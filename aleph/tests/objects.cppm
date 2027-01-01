module;

#include <cstdint>
#include <stdexcept>

export module objects;

export import :types;

import iroha;

namespace objects {

void implement_module() {
    if (!iroha::is_payload_registered<Stamp>()) {
        throw std::logic_error("objects Payload registration was skipped");
    }
    iroha::implement<Catalog>({
        .factories = {
            .create = [](iroha::Entity self, std::int32_t visits) {
                self.add<Catalog>(iroha::owned(Stamp{visits}));
            },
        },
        .on = {
            .initialize = [](const iroha::Component& self) { ++self.get<Stamp>()->visits; },
        },
    });
}

}
