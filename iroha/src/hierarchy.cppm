module;

#include <algorithm>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <typeindex>
#include <vector>

export module iroha:hierarchy;

import :core;

namespace iroha::detail {

void unlink_parent(Entity child) {
    auto* link = get<Parent>(child);
    if (!link || !link->entity) return;
    auto parent = *link->entity;
    if (auto* wrapped = get<Child>(parent); wrapped && wrapped->entity == child) {
        wrapped->entity = Entity::None;
    } else if (auto* children = get<Children>(parent)) {
        std::erase(children->entities, child);
    }
    link->entity.reset();
}

void detach_hierarchy(Entity entity) {
    unlink_parent(entity);
    for (auto child : children_of(entity)) {
        auto* link = get<Parent>(child);
        if (link && link->entity == entity) link->entity.reset();
    }
}

std::optional<Entity> propagated_parent(Entity entity) {
    const auto* link = get<Parent>(entity);
    return link && link->propagate ? link->entity : std::nullopt;
}

void register_hierarchy() {
    define(ComponentDefinition<ChildOf>{.shared = {require_payload<Parent>()}});
    define(ComponentDefinition<ParentOf>{
        .shared = {require_payload<Children>()},
        .initializer = [](const Component& self) {
            if (const auto* wrapped = self.shared<Child>()) {
                // Allocate storage before removing the previous representation.
                if (wrapped->entity) self.shared<Children>()->entities.push_back(wrapped->entity);
                self.entity().remove<WrapperOf>();
                erase_shared_payload(self.entity(), typeid(Child));
            }
        }
    });
    define(ComponentDefinition<WrapperOf>{
        .shared = {require_payload<Child>()},
        .initializer = [](const Component& self) {
            if (const auto* children = self.shared<Children>()) {
                if (children->entities.size() > 1) {
                    throw std::invalid_argument("A wrapper can have at most one child");
                }
                self.shared<Child>()->entity = children->entities.empty()
                    ? Entity::None : children->entities.front();
                self.entity().remove<ParentOf>();
                erase_shared_payload(self.entity(), typeid(Children));
            }
        }
    });
}

void validate_parent(Entity child, Entity parent) {
    if (!child.is_alive() || !parent.is_alive()) throw std::invalid_argument("Entity is not alive");
    std::set<Entity> visited;
    for (auto ancestor = std::optional<Entity>{parent}; ancestor;) {
        if (*ancestor == child || !visited.insert(*ancestor).second) {
            throw std::invalid_argument("Parent relationship would create a cycle");
        }
        const auto* link = get<Parent>(*ancestor);
        ancestor = link ? link->entity : std::nullopt;
    }
}

Parent& ensure_parent_link(Entity child) {
    if (!child.component<ChildOf>()) child.add<ChildOf>();
    return *child.get<Parent>();
}

}

namespace iroha {

std::span<const Entity> children_of(Entity parent) {
    if (const auto* wrapped = get<Child>(parent)) {
        if (wrapped->entity) return {&wrapped->entity, 1};
    } else if (const auto* children = get<Children>(parent)) {
        return children->entities;
    }
    return {};
}

void set_parent(Entity child, Entity parent, bool propagate) {
    detail::validate_parent(child, parent);
    if (auto* wrapped = parent.get<Child>()) {
        if (wrapped->entity && wrapped->entity != child) {
            throw std::invalid_argument("Wrapper already has a child");
        }
        set_child(parent, child, propagate);
        return;
    }
    if (!parent.component<ParentOf>()) parent.add<ParentOf>();
    auto& link = detail::ensure_parent_link(child);
    if (link.entity != parent) {
        parent.get<Children>()->entities.push_back(child);
        detail::unlink_parent(child);
        link.entity = parent;
    }
    link.propagate = propagate;
}

void set_child(Entity wrapper, Entity child, bool propagate) {
    if (!wrapper.is_alive()) throw std::invalid_argument("Entity is not alive");
    if (child) detail::validate_parent(child, wrapper);
    if (!wrapper.component<WrapperOf>()) wrapper.add<WrapperOf>();
    auto& wrapped = *wrapper.get<Child>();
    if (!child) {
        if (wrapped.entity) detail::unlink_parent(wrapped.entity);
        return;
    }
    auto& link = detail::ensure_parent_link(child);
    if (wrapped.entity != child) {
        detail::unlink_parent(child);
        if (wrapped.entity) detail::unlink_parent(wrapped.entity);
        wrapped.entity = child;
        link.entity = wrapper;
    }
    link.propagate = propagate;
}

void clear_parent(Entity child) {
    if (!child.is_alive()) throw std::invalid_argument("Entity is not alive");
    detail::unlink_parent(child);
}

bool destroy_tree(Entity root) {
    if (!root.is_alive()) return false;
    auto children = children_of(root);
    const std::vector<Entity> descendants(children.begin(), children.end());
    for (auto child : descendants) destroy_tree(child);
    return root.destroy();
}

bool Entity::destroy_tree() const {
    return iroha::destroy_tree(*this);
}

void Entity::set_parent(Entity parent, bool propagate) const {
    iroha::set_parent(*this, parent, propagate);
}

void Entity::clear_parent() const {
    iroha::clear_parent(*this);
}

void Entity::set_child(Entity child, bool propagate) const {
    iroha::set_child(*this, child, propagate);
}

std::span<const Entity> Entity::children() const {
    return children_of(*this);
}

}
