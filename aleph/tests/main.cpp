#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

import aleph;
import app.generated;
import iroha;
import objects;
import aleph.smoke;
import aleph.reports;

using aleph::smoke::Entry;
using aleph::smoke::Counts;
using aleph::smoke::Cache;
using aleph::smoke::EntryContent;
using aleph::smoke::Qualification;
using namespace iroha;

static_assert(std::is_base_of_v<WorldTrait<Counts>, Counts>);
static_assert(!std::is_assignable_v<decltype(Entry::content)&, Text>);
static_assert(std::is_assignable_v<decltype(Entry::unlocked)&, bool>);
static_assert(std::is_same_v<decltype(EntryContent::tree_path), std::vector<std::string>>);
static_assert(std::is_same_v<decltype(EntryContent::counts), std::map<std::string, std::int32_t>>);
static_assert(std::is_same_v<decltype(EntryContent::groups), std::multimap<std::string, std::int32_t>>);
static_assert(std::is_same_v<decltype(EntryContent::optional_foo), std::optional<std::int32_t>>);
static_assert(std::is_same_v<decltype(EntryContent::optional_bar), std::optional<std::vector<Text>>>);
static_assert(std::is_same_v<decltype(EntryContent::optional_qux), std::vector<std::optional<Text>>>);
static_assert(std::is_same_v<decltype(EntryContent::elapsed), std::chrono::duration<double, std::milli>>);
static_assert(std::is_same_v<decltype(EntryContent::moment),
    std::chrono::sys_time<std::chrono::duration<double, std::milli>>>);
static_assert(std::is_same_v<decltype(EntryContent::cursor), std::size_t>);
static_assert(std::is_same_v<decltype(EntryContent::world_elapsed), WorldTime>);
static_assert(std::is_same_v<decltype(EntryContent::world_moment), WorldTimestamp>);
static_assert(std::is_same_v<decltype(EntryContent::ticker_id), TickerId>);
static_assert(std::is_same_v<decltype(EntryContent::observer_id), ObserverId>);
static_assert(std::is_same_v<decltype(std::declval<Qualification>().optional_text.get()), std::optional<Text>>);
static_assert(std::is_same_v<decltype(std::declval<Qualification>().optional_list.get()),
    std::optional<std::span<const Text>>>);
static_assert(std::is_same_v<decltype(std::declval<Qualification>().optional_elements.get()),
    std::span<const std::optional<Text>>>);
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
static_assert(std::is_same_v<decltype(&Entry::absorb),
    bool (Entry::*)(EntryContent) const>);
static_assert(std::is_same_v<decltype(Entry::create),
    Factory<Entity, std::string, EntryContent>>);
static_assert(std::equality_comparable<EntryContent>);
static_assert(std::equality_comparable<aleph::smoke::RecursiveReport>);
static_assert(std::equality_comparable<aleph::smoke::EmptyReport>);
static_assert(!std::equality_comparable<aleph::smoke::OpaqueReport>);
static_assert(!std::equality_comparable<aleph::smoke::OpaqueReports>);

bool verify_payload_equality() {
    using aleph::reports::DefeatReport;
    using aleph::smoke::OpaqueReports;
    using aleph::smoke::RecursiveReport;
    EntryContent content;
    content.groups.emplace("intro", 1);
    auto changed_content = content;
    if (content != changed_content) return false;
    changed_content.groups.emplace("intro", 2);
    if (content == changed_content) return false;

    const RecursiveReport report{.count = 1, .branches = {{.count = 2}}, .report = DefeatReport{3}};
    auto copy = report;
    if (report != copy) return false;
    copy.branches.front().count = 4;
    if (report == copy) return false;

    const auto entity = Entity::create();
    entity.add(report);
    entity.add(OpaqueReports{});
    int changes = 0;
    int opaque_changes = 0;
    entity.observe<RecursiveReport>([&](const StateEvent<RecursiveReport>&) { ++changes; });
    entity.observe<OpaqueReports>([&](const StateEvent<OpaqueReports>&) { ++opaque_changes; });
    entity.set(report);
    entity.set(copy);
    entity.set(OpaqueReports{});
    entity.destroy();
    return changes == 1 && opaque_changes == 1;
}

int main() {
    if (find_component_definition<Entry::Component>() || is_payload_registered<EntryContent>()) return 1;
    init_iroha();
    init_iroha();
    if (!verify_payload_equality()) return 1;

    const auto catalog = Entity::create();
    if (catalog.add<objects::Catalog>().get<objects::Stamp>()->visits != 1) return 1;
    const auto created_catalog = objects::Catalog::create(7);
    const auto* created_catalog_component = created_catalog.component<objects::Catalog>();
    if (!created_catalog.is_alive() || !created_catalog_component
        || created_catalog_component->get<objects::Stamp>()->visits != 8) return 1;
    created_catalog.destroy();
    catalog.destroy();

    const auto entity = Entity::create();
    const auto& component = entity.add<Entry::Component>();
    if (!component.shared<aleph::reports::DefeatReport>()
        || component.shared<aleph::reports::DefeatReport>()->count != 3) return 1;
    if (entity.trait<Counts>() || component.trait<Counts>()) return 1;
    const auto world = World::create();
    world.add<Entry::Component>();
    entity.set_world(world);
    const auto entry = entity.trait<Entry>();
    const auto counts = component.trait<Counts>();
    const auto tagged = entity.trait<objects::Tagged>();
    if (!entry || !counts || counts->entity() != world || !tagged
        || entry->unlocked || entry->name.get().source() != "Journal"
        || entry->content.get().source() != "An entry" || !entity.get<Cache>()->enabled
        || entity.get<EntryContent>() || component.get<EntryContent>()->revision != 5
        || component.get<EntryContent>()->optional_foo || component.get<EntryContent>()->optional_bar
        || !component.get<EntryContent>()->optional_qux.empty()
        || component.get<EntryContent>()->optional_default != 7
        || component.get<EntryContent>()->optional_text->source() != "Note"
        || component.get<EntryContent>()->counts.at("initial") != 1) return 1;
    entry->unlocked = true;
    entry->other_method();
    if (counts->count != 0) return 1;
    world.trait<Entry>()->other_method();
    const std::vector<std::string> path{"journal", "entry"};
    entry->replace_path(path);
    const auto view = entry->tree_path.get();
    EntryContent incoming;
    incoming.unlocked = true;
    const bool absorbed = entry->absorb(std::move(incoming));
    const bool passed = aleph::smoke::partition_loaded() && entry->unlocked && absorbed
        && entry->some_method(TextLiteral{"hello"}, "hello") && counts->count == 1
        && counts->score(2.f, 3.) == 6. && counts->copy_from(entity) == entity.value()
        && tagged->tag.get() == "Journal" && component.call<&Entry::Component::additional_method>() == 1.25f
        && view.size() == 2 && view[1] == "entry";
    entity.remove<Entry::Component>();
    const bool lifetimes = !entry->is_alive() && entity.get<objects::Name>() && entity.get<Cache>();
    entity.destroy();
    const auto parent = Entity::create();
    EntryContent content;
    content.unlocked = true;
    const auto created = Entry::create(parent, "Created", std::move(content));
    const auto* created_component = created.component<Entry::Component>();
    const bool factory = created.is_alive() && created_component
        && created_component->get<EntryContent>()->unlocked && created.get<objects::Name>()->value == "Created"
        && created.get<Parent>()->entity == parent;
    const auto target = Entity::create();
    EntryContent applied_content;
    applied_content.unlocked = true;
    Entry::create.apply(target, parent, "Applied", std::move(applied_content));
    const auto* applied_component = target.component<Entry::Component>();
    const bool applied = target.is_alive() && applied_component
        && applied_component->get<EntryContent>()->unlocked && target.get<objects::Name>()->value == "Applied"
        && target.get<Parent>()->entity == parent;
    target.destroy();
    created.destroy();
    parent.destroy();
    world.destroy();
    return passed && lifetimes && factory && applied ? 0 : 1;
}
