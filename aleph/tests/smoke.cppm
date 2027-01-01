module;

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

export module aleph.smoke;

export import :types;
import iroha;
import objects;
import parlay;

namespace aleph::smoke {

void implement_module() {
    using namespace iroha;
    if (!is_payload_registered<EntryContent>() || !find_component_definition<::objects::Catalog>()
        || !is_payload_registered<parlay::InteractionState>()) {
        throw std::logic_error("journal dependencies were not initialized before its Behaviors");
    }
    implement<Entry::Component>({
        .Entry = {
            .behaviors = {
                .replace_path = [](const Component& self, std::span<const std::string> values) {
                    self.get<EntryContent>()->tree_path.assign(values.begin(), values.end());
                },
                .some_method = [](const Component& self, const Text& value, const std::string& expected) {
                    return self.get<EntryContent>()->unlocked && value.source() == expected;
                },
                .other_method = [](const Component& self) { ++self.get<EntryContent>()->calls; },
                .absorb = [](const Component& self, EntryContent content) {
                    return self.get<EntryContent>()->unlocked == content.unlocked;
                },
            },
            .get = {
                .name = [](const Component& self) { return Text{TextLiteral{self.shared<::objects::Name>()->value}}; },
                .content = [](const Component& self) { return self.get<EntryContent>()->content; },
                .unlocked = [](const Component& self) { return self.get<EntryContent>()->unlocked; },
                .tree_path = [](const Component& self) -> const std::vector<std::string>& {
                    return self.get<EntryContent>()->tree_path;
                },
            },
            .set = {
                .unlocked = [](const Component& self, bool value) { self.get<EntryContent>()->unlocked = value; },
            },
        },
        .Counts = {
            .behaviors = {
                .score = [](const Component&, float base, double scale) { return base * scale; },
                .copy_from = [](const Component&, Entity source) { return std::int64_t{source.value()}; },
            },
            .get = {
                .count = [](const Component& self) { return self.get<EntryContent>()->calls; },
            },
        },
        .Tagged = {
            .get = {
                .tag = [](const Component& self) { return self.shared<::objects::Name>()->value; },
            },
        },
        .behaviors = {
            .additional_method = [](const Component& self) { return self.get<EntryContent>()->stats.score; },
        },
        .factories = {
            .create = [](Entity self, Entity parent, std::string name, EntryContent content) {
                self.add<::objects::Name>(::objects::Name{std::move(name)});
                self.set_parent(parent);
                self.add<Entry::Component>(owned(std::move(content)));
            },
        },
        .on = {
            .initialize = [](const Component& self) {
                self.get<EntryContent>()->counts.emplace("initial", 1);
            },
            .destroy = [](const Component& self) {
                self.get<EntryContent>()->calls += 100;
            },
        },
    });
}

}

export namespace aleph::smoke {

bool partition_loaded() {
    return true;
}

}
