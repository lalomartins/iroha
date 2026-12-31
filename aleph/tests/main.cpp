#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>

import aleph;
import iroha;
import objects;
import aleph.smoke;

using aleph::smoke::Entry;
using aleph::smoke::Counts;
using aleph::smoke::Qualification;
using namespace iroha;

struct EntryData {
    bool unlocked = false;
    int calls = 0;
};

struct EntryComponent {
    Behavior<Text(const Component&)> name;
    Behavior<Text(const Component&)> content;
    Behavior<bool(const Component&)> unlocked;
    Behavior<void(const Component&, bool)> set_unlocked;
    Behavior<bool(const Component&, Text, std::string)> some_method;
    Behavior<void(const Component&)> other_method;
    Behavior<std::int32_t(const Component&)> count;
    Behavior<double(const Component&, float, double)> score;
    Behavior<std::int64_t(const Component&, Entity)> copy_from;
};

static_assert(!std::is_assignable_v<decltype(Entry::content)&, Text>);
static_assert(std::is_assignable_v<decltype(Entry::unlocked)&, bool>);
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
    define(ComponentDefinition<EntryComponent>{
        .behaviors = {
            .name = [](const Component&) { return Text{TextLiteral{"Journal"}}; },
            .content = [](const Component&) { return Text{TextLiteral{"An entry"}}; },
            .unlocked = [](const Component& self) { return self.get<EntryData>()->unlocked; },
            .set_unlocked = [](const Component& self, bool value) { self.get<EntryData>()->unlocked = value; },
            .some_method = [](const Component& self, Text value, std::string expected) {
                return self.get<EntryData>()->unlocked && value.source() == expected;
            },
            .other_method = [](const Component& self) { ++self.get<EntryData>()->calls; },
            .count = [](const Component& self) { return std::int32_t{self.get<EntryData>()->calls}; },
            .score = [](const Component&, float base, double scale) { return base * scale; },
            .copy_from = [](const Component&, Entity source) { return std::int64_t{source.value()}; },
        },
        .owned = {require_payload<EntryData>()},
        .implements = {
            implement<Entry>()
                .bind<&Entry::get_name, &EntryComponent::name>()
                .bind<&Entry::get_content, &EntryComponent::content>()
                .bind<&Entry::get_unlocked, &EntryComponent::unlocked>()
                .bind<&Entry::set_unlocked, &EntryComponent::set_unlocked>()
                .bind<&Entry::some_method, &EntryComponent::some_method>()
                .bind<&Entry::other_method, &EntryComponent::other_method>(),
            implement<Counts>()
                .bind<&Counts::get_count, &EntryComponent::count>()
                .bind<&Counts::score, &EntryComponent::score>()
                .bind<&Counts::copy_from, &EntryComponent::copy_from>(),
        },
    });

    const auto entity = Entity::create();
    entity.add<EntryComponent>();
    const auto entry = entity.trait<Entry>();
    const auto counts = entity.trait<Counts>();
    if (!entry || !counts || entry->unlocked || entry->name.get().source() != "Journal"
        || entry->content.get().source() != "An entry") return 1;
    entry->unlocked = true;
    entry->other_method();
    const bool passed = aleph::smoke::partition_loaded() && entry->unlocked
        && entry->some_method(TextLiteral{"hello"}, "hello") && counts->count == 1
        && counts->score(2.f, 3.) == 6. && counts->copy_from(entity) == entity.value();
    entity.destroy();
    return passed ? 0 : 1;
}
