#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

import aleph;
import iroha;
import objects;
import aleph.smoke;

using aleph::smoke::Entry;
using aleph::smoke::Counts;
using aleph::smoke::Cache;
using aleph::smoke::EntryComp;
using aleph::smoke::EntryContent;
using aleph::smoke::Qualification;
using namespace iroha;

static_assert(!std::is_assignable_v<decltype(Entry::content)&, Text>);
static_assert(std::is_assignable_v<decltype(Entry::unlocked)&, bool>);
static_assert(std::is_same_v<decltype(EntryContent::tree_path), std::vector<std::string>>);
static_assert(std::is_same_v<decltype(EntryContent::counts), std::map<std::string, std::int32_t>>);
static_assert(std::is_same_v<decltype(std::declval<Entry>().tree_path.get()), std::span<const std::string>>);
static_assert(std::is_same_v<decltype(std::declval<Qualification>().imported.get()), objects::Name>);
static_assert(std::is_same_v<decltype(std::declval<Qualification>().sibling.get()), aleph::objects::Name>);
static_assert(std::is_same_v<decltype(std::declval<Qualification>().explicit_root.get()), aleph::objects::Name>);
static_assert(std::is_same_v<decltype(std::declval<Qualification>().inferred.get()), aleph::shared::Name>);
static_assert(std::is_same_v<decltype(std::declval<Qualification>().forced.get()), aleph::shared::Name>);
static_assert(std::is_same_v<decltype(std::declval<Qualification>().mixed.get()),
    std::pair<objects::Name, std::pair<aleph::objects::Name, iroha::Children>>>);
static_assert(std::is_same_v<decltype(&Qualification::qualify),
    objects::Name (Qualification::*)(aleph::objects::Name) const>);

int main() {
    define(EntryComp::definition({
        .Entry = {
            .get_name = [](const Component& self) { return Text{TextLiteral{self.shared<objects::Name>()->value}}; },
            .get_content = [](const Component& self) { return self.get<EntryContent>()->content; },
            .get_unlocked = [](const Component& self) { return self.get<EntryContent>()->unlocked; },
            .set_unlocked = [](const Component& self, bool value) { self.get<EntryContent>()->unlocked = value; },
            .get_tree_path = [](const Component& self) -> const std::vector<std::string>& {
                return self.get<EntryContent>()->tree_path;
            },
            .replace_path = [](const Component& self, std::span<const std::string> values) {
                self.get<EntryContent>()->tree_path.assign(values.begin(), values.end());
            },
            .some_method = [](const Component& self, Text value, std::string expected) {
                return self.get<EntryContent>()->unlocked && value.source() == expected;
            },
            .other_method = [](const Component& self) { ++self.get<EntryContent>()->calls; },
        },
        .Counts = {
            .get_count = [](const Component& self) { return self.get<EntryContent>()->calls; },
            .score = [](const Component&, float base, double scale) { return base * scale; },
            .copy_from = [](const Component&, Entity source) { return std::int64_t{source.value()}; },
        },
        .Tagged = {
            .get_tag = [](const Component& self) { return self.shared<objects::Name>()->value; },
        },
        .additional_method = [](const Component& self) { return self.get<EntryContent>()->stats.score; },
    }, [](const Component& self) {
        self.get<EntryContent>()->counts.emplace("initial", 1);
    }));

    const auto entity = Entity::create();
    const auto& component = entity.add<EntryComp>();
    const auto entry = entity.trait<Entry>();
    const auto counts = entity.trait<Counts>();
    const auto tagged = entity.trait<objects::Tagged>();
    if (!entry || !counts || !tagged || entry->unlocked || entry->name.get().source() != "Journal"
        || entry->content.get().source() != "An entry" || !entity.get<Cache>()->enabled
        || entity.get<EntryContent>() || component.get<EntryContent>()->revision != 5
        || component.get<EntryContent>()->counts.at("initial") != 1) return 1;
    entry->unlocked = true;
    entry->other_method();
    const std::vector<std::string> path{"journal", "entry"};
    entry->replace_path(path);
    const auto view = entry->tree_path.get();
    const bool passed = aleph::smoke::partition_loaded() && entry->unlocked
        && entry->some_method(TextLiteral{"hello"}, "hello") && counts->count == 1
        && counts->score(2.f, 3.) == 6. && counts->copy_from(entity) == entity.value()
        && tagged->tag.get() == "Journal" && component.call<&EntryComp::additional_method>() == 1.25f
        && view.size() == 2 && view[1] == "entry";
    entity.remove<EntryComp>();
    const bool lifetimes = !entry->is_alive() && entity.get<objects::Name>() && entity.get<Cache>();
    entity.destroy();
    return passed && lifetimes ? 0 : 1;
}
