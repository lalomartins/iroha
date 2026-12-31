module;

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
        .initializer = [](const iroha::Component& self) { ++self.get<Stamp>()->visits; },
    });
}

}
