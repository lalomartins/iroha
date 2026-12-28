module;

#include <algorithm>
#include <concepts>
#include <cstdint>
#include <exception>
#include <functional>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

export module parlay;

export import iroha;

export namespace parlay {

using iroha::Entity;

struct Participants {
    Entity player;
    Entity npc;
    Entity world;
    std::map<std::string, Entity, std::less<>> actors;
};

struct Context {
    Entity session;
    Entity world;
    Entity player;
    Entity npc;
    std::map<std::string, Entity, std::less<>> actors;

    [[nodiscard]] Entity actor(std::string_view name) const {
        if (name == "player") return player;
        if (name == "npc") return npc;
        auto binding = actors.find(name);
        return binding == actors.end() ? Entity::None : binding->second;
    }
};

using TextBehavior = iroha::Behavior<std::string(const Context&)>;
using Condition = iroha::Behavior<bool(const Context&)>;
using Effect = iroha::Behavior<void(Context&)>;

class FallbackPattern {
public:
    FallbackPattern(const char* text) : literal_(text) {}
    FallbackPattern(std::string text) : literal_(std::move(text)) {}

    template <typename F>
        requires std::constructible_from<TextBehavior, F>
    FallbackPattern(F&& behavior) : behavior_(std::forward<F>(behavior)) {}

    [[nodiscard]] std::string evaluate(const Context& context) const {
        return behavior_ ? behavior_(context) : literal_;
    }

private:
    std::string literal_;
    TextBehavior behavior_;
};

enum class NodeKind { group, dialogue, narration, action, choice, effect, jump, end, turn };
enum class MessageKind { dialogue, narration, action };

// Values used at authoring time. The interaction factory freezes the tree.
struct Node {
    NodeKind kind = NodeKind::group;
    std::string id;
    std::optional<FallbackPattern> pattern;
    std::vector<iroha::Behavior<iroha::TextArgument(const Context&)>> bindings;
    std::vector<Node> children;
    std::string actor_name;
    std::optional<std::string> category_name;
    std::optional<std::string> anchor_name;
    Condition predicate;
    std::optional<std::string> condition_label;
    std::vector<Effect> effects;
    std::string destination;
    MessageKind choice_kind = MessageKind::action;

    template <typename Self>
    decltype(auto) fallback(this Self&& self, FallbackPattern pattern) {
        self.pattern = std::move(pattern);
        return std::forward<Self>(self);
    }

    template <typename Self, typename T>
    decltype(auto) bind(this Self&& self, std::string name, T value) {
        if constexpr (std::invocable<const T&, const Context&>) {
            self.bindings.emplace_back([name = std::move(name), value = std::move(value)](const Context& ctx) {
                return iroha::arg(name, value(ctx));
            });
        } else {
            self.bindings.emplace_back([argument = iroha::arg(std::move(name), value)](const Context&) {
                return argument;
            });
        }
        return std::forward<Self>(self);
    }

    template <typename Self>
    decltype(auto) then(this Self&& self, std::initializer_list<Node> children) {
        self.children = children;
        return std::forward<Self>(self);
    }

    template <typename Self, typename Child>
        requires std::same_as<std::remove_cvref_t<Child>, Node>
    decltype(auto) then(this Self&& self, Child&& child) {
        self.children.clear();
        self.children.push_back(std::forward<Child>(child));
        return std::forward<Self>(self);
    }

    template <typename Self>
    decltype(auto) needs(this Self&& self, Condition condition, std::optional<std::string> label = {}) {
        self.predicate = std::move(condition);
        self.condition_label = std::move(label);
        return std::forward<Self>(self);
    }

    template <typename Self>
    decltype(auto) needs(this Self&& self, std::string label, Condition condition) {
        return std::forward<Self>(self).needs(std::move(condition), std::move(label));
    }

    template <typename Self>
    decltype(auto) actor(this Self&& self, std::string name) {
        self.actor_name = std::move(name);
        return std::forward<Self>(self);
    }

    template <typename Self>
    decltype(auto) category(this Self&& self, std::string name) {
        self.category_name = std::move(name);
        return std::forward<Self>(self);
    }

    template <typename Self>
    decltype(auto) anchor(this Self&& self, std::string name) {
        self.anchor_name = std::move(name);
        return std::forward<Self>(self);
    }

    template <typename Self>
    decltype(auto) on_enter(this Self&& self, Effect behavior) {
        self.effects.push_back(std::move(behavior));
        return std::forward<Self>(self);
    }
};

inline Node node(std::initializer_list<Node> children) {
    return {.kind = NodeKind::group, .children = children};
}

inline Node node(std::string name, std::initializer_list<Node> children) {
    return node(children).anchor(std::move(name));
}

inline Node line(std::string id, std::initializer_list<Node> children = {}) {
    return {.kind = NodeKind::dialogue, .id = std::move(id), .children = children, .actor_name = "npc"};
}

inline Node say(std::string id, std::string actor = "npc") {
    return line(std::move(id)).actor(std::move(actor));
}

inline Node narration(std::string id, std::initializer_list<Node> children = {}) {
    return {.kind = NodeKind::narration, .id = std::move(id), .children = children, .actor_name = "narrator"};
}

inline Node action(std::string id, std::initializer_list<Node> children = {}) {
    return {.kind = NodeKind::action, .id = std::move(id), .children = children, .actor_name = "player"};
}

inline Node choice(std::string id, std::initializer_list<Node> children = {}) {
    return {.kind = NodeKind::choice, .id = std::move(id), .children = children, .actor_name = "player"};
}

inline Node reply(std::string id, std::initializer_list<Node> children = {}) {
    auto result = choice(std::move(id), children);
    result.choice_kind = MessageKind::dialogue;
    return result;
}

inline Node line(std::string id, FallbackPattern fallback, std::initializer_list<Node> children = {}) {
    return line(std::move(id), children).fallback(std::move(fallback));
}
inline Node narration(std::string id, FallbackPattern fallback, std::initializer_list<Node> children = {}) {
    return narration(std::move(id), children).fallback(std::move(fallback));
}
inline Node action(std::string id, FallbackPattern fallback, std::initializer_list<Node> children = {}) {
    return action(std::move(id), children).fallback(std::move(fallback));
}
inline Node choice(std::string id, FallbackPattern fallback, std::initializer_list<Node> children = {}) {
    return choice(std::move(id), children).fallback(std::move(fallback));
}
inline Node reply(std::string id, FallbackPattern fallback, std::initializer_list<Node> children = {}) {
    return reply(std::move(id), children).fallback(std::move(fallback));
}

inline Node effect(Effect behavior) {
    return {.kind = NodeKind::effect, .effects = {std::move(behavior)}};
}

inline Node jump(std::string anchor) {
    return {.kind = NodeKind::jump, .destination = std::move(anchor)};
}

inline Node end() { return {.kind = NodeKind::end}; }

// Return control to the consumer for a named actor; advance resumes execution.
inline Node yield_turn(std::string actor) {
    return {.kind = NodeKind::turn, .actor_name = std::move(actor)};
}

struct InteractionOptions {
    std::optional<std::string> category;
    Effect setup;
    std::optional<std::string> localization_scope;
};

using ChoiceId = std::uint64_t;

enum class Status { running, awaiting_advance, awaiting_choice, yielded, completed, cancelled, failed };

struct Message {
    MessageKind kind;
    iroha::Text text;
    std::string actor_name;
    Entity actor;
    std::optional<std::string> category;
    bool operator==(const Message&) const = default;
};

struct Choice {
    ChoiceId id;
    Message message;
    bool available;
    std::optional<iroha::Text> condition_label;
    bool operator==(const Choice&) const = default;
};

struct InteractionState {
    Entity definition;
    Status status = Status::running;
    std::optional<Message> message;
    std::vector<Choice> choices;
    std::string turn_actor;
    Entity turn_participant;
    std::string error;
    std::uint64_t revision = 0;
    bool operator==(const InteractionState&) const = default;
};

struct ChoiceSelected {
    Choice choice;
};

struct InteractionFinished {
    Status status;
};

struct InteractionSession {
    iroha::Behavior<bool(const iroha::Component&)> advance;
    iroha::Behavior<bool(const iroha::Component&, ChoiceId)> choose;
    iroha::Behavior<bool(const iroha::Component&)> refresh_choices;
    iroha::Behavior<bool(const iroha::Component&)> cancel;
};

}

namespace parlay::detail {

using Position = std::size_t;
constexpr auto finished = std::numeric_limits<Position>::max();

struct Instruction {
    const Node* node = nullptr;
    Position continuation = finished;
    Position body = finished;
    std::vector<Position> alternatives;
};

struct Program {
    Program() = default;
    Program(const Program&) = delete;
    Program& operator=(const Program&) = delete;

    std::vector<Node> source;
    InteractionOptions options;
    std::string localization_scope;
    std::vector<Instruction> instructions;
    std::map<std::string, Position, std::less<>> anchors;
    Position entry = finished;
};

// Resolve implicit continuation once, including the continuation of each choice
// branch. Runtime cursors only need one position, even when jumping into a group.
class Compiler {
public:
    explicit Compiler(Program& program) : program_(program) {}

    Position sequence(const std::vector<Node>& nodes, Position continuation) {
        bool menu_seen = false;
        for (auto end = nodes.size(); end > 0;) {
            if (nodes[end - 1].kind != NodeKind::choice) {
                continuation = compile_node(nodes[--end], continuation);
                continue;
            }
            if (menu_seen) throw std::invalid_argument("Sibling choices must form one contiguous group");
            menu_seen = true;
            auto begin = end - 1;
            while (begin > 0 && nodes[begin - 1].kind == NodeKind::choice) --begin;
            Instruction menu;
            menu.continuation = continuation;
            for (auto index = begin; index < end; ++index) {
                menu.alternatives.push_back(compile_node(nodes[index], continuation));
            }
            continuation = append(std::move(menu));
            end = begin;
        }
        return continuation;
    }

    void resolve_jumps() {
        for (auto& instruction : program_.instructions) {
            if (!instruction.node || instruction.node->kind != NodeKind::jump) continue;
            auto anchor = program_.anchors.find(instruction.node->destination);
            if (anchor == program_.anchors.end()) {
                throw std::invalid_argument("Unknown interaction anchor: " + instruction.node->destination);
            }
            instruction.body = anchor->second;
        }
    }

private:
    Position append(Instruction instruction) {
        const auto result = program_.instructions.size();
        program_.instructions.push_back(std::move(instruction));
        return result;
    }

    Position compile_node(const Node& node, Position continuation) {
        const auto body = sequence(node.children, continuation);
        const auto position = append({&node, continuation, body});
        if (node.anchor_name) {
            if (node.kind == NodeKind::choice || node.anchor_name->empty()
                || !program_.anchors.emplace(*node.anchor_name, position).second) {
                throw std::invalid_argument("Invalid or duplicate interaction anchor: " + *node.anchor_name);
            }
        }
        return position;
    }

    Program& program_;
};

struct Execution {
    Entity session;
    std::shared_ptr<const Program> program;
    Position cursor = finished;
    Position menu = finished;
    InteractionState view;
    bool busy = false;
    bool entered = false;
    std::size_t effect_index = 0;
    std::size_t instructions_executed = 0;
};

struct Runtime {
    std::shared_ptr<Execution> execution;
};

[[nodiscard]] bool active(const Execution& run) {
    const auto* component = run.session.component<InteractionSession>();
    return component && component->get<Runtime>()->execution.get() == &run;
}

[[nodiscard]] Context context(const Execution& run) {
    const auto& participants = *run.session.get<Participants>();
    return {run.session, run.session.world(), participants.player, participants.npc, participants.actors};
}

[[nodiscard]] bool permitted(const Node& node, const Context& ctx) {
    return !node.predicate || node.predicate(ctx);
}

[[nodiscard]] Message message(const Program& program, const Node& node, MessageKind kind, const Context& ctx) {
    auto text = iroha::Text::catalog(program.localization_scope + "." + node.id);
    if (node.pattern) text = text.fallback(node.pattern->evaluate(ctx));
    for (const auto& bind : node.bindings) text = text(bind(ctx));
    return {kind, std::move(text), node.actor_name, ctx.actor(node.actor_name), node.category_name};
}

void validate_text_ids(const std::vector<Node>& nodes, std::set<std::string>& ids) {
    for (const auto& node : nodes) {
        if (node.kind == NodeKind::dialogue || node.kind == NodeKind::narration
            || node.kind == NodeKind::action || node.kind == NodeKind::choice) {
            if (node.id.empty() || !ids.insert(node.id).second) {
                throw std::invalid_argument("Empty or duplicate interaction text node ID: " + node.id);
            }
        }
        validate_text_ids(node.children, ids);
    }
}

[[nodiscard]] bool terminal(Status status) {
    return status == Status::completed || status == Status::cancelled || status == Status::failed;
}

void publish(Execution& run, InteractionState view) {
    view.revision = run.view.revision + 1;
    run.view = std::move(view);
    run.busy = false;
    if (!active(run)) return;
    run.session.set(run.view);
    if (terminal(run.view.status) && active(run)) {
        run.session.emit(InteractionFinished{run.view.status});
    }
}

void finish(Execution& run, Status status, std::string error = {}) {
    run.cursor = finished;
    run.menu = finished;
    publish(run, {.definition = run.view.definition, .status = status, .error = std::move(error)});
}

// If Iroha discards a queued continuation after an observer throws, the
// execution must not remain permanently marked busy.
struct Pending {
    std::shared_ptr<Execution> run;
    bool invoked = false;
    ~Pending() { if (!invoked) run->busy = false; }
};

template <typename Operation>
void schedule(std::shared_ptr<Execution> run, Operation operation) {
    auto pending = std::make_shared<Pending>();
    pending->run = std::move(run);
    iroha::after_events([pending, operation = std::move(operation)] {
        pending->invoked = true;
        auto run = pending->run;
        if (!active(*run)) {
            run->busy = false;
            return;
        }
        try {
            operation(run);
        } catch (const std::exception& error) {
            if (active(*run)) finish(*run, Status::failed, error.what());
        } catch (...) {
            if (active(*run)) finish(*run, Status::failed, "Unknown interaction behavior error");
        }
    });
}

// Iroha tables are serialized. IDs are unique across menus and sessions, and
// never reused, including when the same anchor is visited again.
ChoiceId allocate_choice_id() {
    static ChoiceId next = 1;
    if (next == std::numeric_limits<ChoiceId>::max()) throw std::overflow_error("Parlay choice IDs exhausted");
    return next++;
}

void present_menu(Execution& run, Position position) {
    auto ctx = context(run);
    const auto& instruction = run.program->instructions[position];
    InteractionState view{.definition = run.view.definition, .status = Status::awaiting_choice};
    for (const auto target : instruction.alternatives) {
        const auto& node = *run.program->instructions[target].node;
        const auto available = permitted(node, ctx);
        if (!active(run)) return;
        std::optional<iroha::Text> condition;
        if (node.condition_label) {
            condition = iroha::Text::catalog(run.program->localization_scope + "." + node.id + ".condition")
                .fallback(*node.condition_label);
        }
        view.choices.push_back({allocate_choice_id(), message(*run.program, node, node.choice_kind, ctx), available, std::move(condition)});
        if (!active(run)) return;
    }
    run.menu = position;
    publish(run, std::move(view));
}

// Only automatic instructions run in this loop. Lines, menus and turns stop at
// a boundary. A cyclic script without an external boundary cannot hang the host.
void run_until_boundary(const std::shared_ptr<Execution>& execution) {
    auto& run = *execution;
    constexpr std::size_t instruction_budget = 10000;
    while (active(run)) {
        if (run.cursor == finished) {
            finish(run, Status::completed);
            return;
        }
        const auto position = run.cursor;
        const auto& instruction = run.program->instructions[position];
        if (!run.entered && ++run.instructions_executed > instruction_budget) {
            throw std::runtime_error("Interaction exceeded automatic instruction budget");
        }
        if (!instruction.alternatives.empty()) {
            present_menu(run, position);
            return;
        }

        const auto& node = *instruction.node;
        auto ctx = context(run);
        if (!run.entered) {
            const auto allowed = permitted(node, ctx);
            if (!active(run)) return;
            if (!allowed) {
                run.cursor = instruction.continuation;
                continue;
            }
            run.entered = true;
            run.effect_index = 0;
        }
        if (run.effect_index < node.effects.size()) {
            node.effects[run.effect_index++](ctx);
            if (active(run)) schedule(execution, run_until_boundary);
            return;
        }
        run.entered = false;
        run.cursor = instruction.body;
        switch (node.kind) {
        case NodeKind::dialogue:
        case NodeKind::narration:
        case NodeKind::action: {
            const auto kind = node.kind == NodeKind::dialogue ? MessageKind::dialogue
                : node.kind == NodeKind::narration ? MessageKind::narration : MessageKind::action;
            auto presented = message(*run.program, node, kind, ctx);
            if (active(run)) publish(run, {.definition = run.view.definition, .status = Status::awaiting_advance,
                .message = std::move(presented)});
            return;
        }
        case NodeKind::turn:
            publish(run, {.definition = run.view.definition, .status = Status::yielded,
                .turn_actor = node.actor_name, .turn_participant = ctx.actor(node.actor_name)});
            return;
        case NodeKind::end:
            finish(run, Status::completed);
            return;
        default:
            break;
        }
    }
}

template <typename Operation>
bool begin(std::shared_ptr<Execution> run, Operation operation) {
    if (!run || run->busy || terminal(run->view.status) || !active(*run)) return false;
    run->busy = true;
    run->instructions_executed = 0;
    try {
        schedule(run, std::move(operation));
    } catch (...) {
        run->busy = false;
        throw;
    }
    return true;
}

bool advance(const iroha::Component& self) {
    auto run = self.get<Runtime>()->execution;
    if (!run || (run->view.status != Status::awaiting_advance && run->view.status != Status::yielded)) return false;
    return begin(std::move(run), run_until_boundary);
}

bool choose(const iroha::Component& self, ChoiceId id) {
    auto run = self.get<Runtime>()->execution;
    if (!run || run->view.status != Status::awaiting_choice || run->menu == finished) return false;
    const auto selection = std::ranges::find(run->view.choices, id, &Choice::id);
    if (selection == run->view.choices.end() || !selection->available) return false;
    const auto index = static_cast<std::size_t>(selection - run->view.choices.begin());
    auto accepted = std::make_shared<bool>(true);
    const auto started = begin(std::move(run), [index, accepted](const std::shared_ptr<Execution>& execution) {
        auto& run = *execution;
        const auto position = run.program->instructions[run.menu].alternatives[index];
        const auto& branch = run.program->instructions[position];
        auto ctx = context(run);
        if (!permitted(*branch.node, ctx)) {
            *accepted = false;
            if (active(run)) present_menu(run, run.menu);
            return;
        }
        if (!active(run)) return;
        run.menu = finished;
        run.cursor = position;
        run.entered = true; // The selected choice's condition was just checked.
        run.effect_index = 0;
        run.session.emit(ChoiceSelected{run.view.choices[index]});
        schedule(execution, run_until_boundary);
    });
    return started && *accepted;
}

bool refresh_choices(const iroha::Component& self) {
    auto run = self.get<Runtime>()->execution;
    if (!run || run->view.status != Status::awaiting_choice || run->menu == finished) return false;
    return begin(std::move(run), [](const std::shared_ptr<Execution>& run) { present_menu(*run, run->menu); });
}

bool cancel(const iroha::Component& self) {
    return begin(self.get<Runtime>()->execution, [](const std::shared_ptr<Execution>& run) {
        finish(*run, Status::cancelled);
    });
}

void ensure_session_type() {
    if (iroha::find_component_definition<InteractionSession>()) return;
    iroha::define(iroha::ComponentDefinition<InteractionSession>{
        .behaviors = {advance, choose, refresh_choices, cancel},
        .shared = {iroha::require_payload<Participants>(), iroha::require_payload<InteractionState>()},
        .owned = {iroha::require_payload<Runtime>()}
    });
}

}

export namespace parlay {

struct InteractionDefinition {
    const std::string name;
    const std::optional<std::string> category;
    const std::shared_ptr<const detail::Program> program;

    [[nodiscard]] const std::vector<Node>& steps() const { return program->source; }
};

[[nodiscard]] Entity interaction(std::string name, std::initializer_list<Node> nodes, InteractionOptions options = {}) {
    if (name.empty()) throw std::invalid_argument("Interaction name cannot be empty");
    auto program = std::make_shared<detail::Program>();
    program->source = nodes;
    program->options = std::move(options);
    program->localization_scope = program->options.localization_scope.value_or("interactions." + name);
    if (program->localization_scope.empty()) throw std::invalid_argument("Localization scope cannot be empty");
    std::set<std::string> ids;
    detail::validate_text_ids(program->source, ids);
    detail::Compiler compiler(*program);
    program->entry = compiler.sequence(program->source, detail::finished);
    compiler.resolve_jumps();
    auto definition = Entity::create();
    try {
        definition.add(InteractionDefinition{std::move(name), program->options.category, program});
        return definition;
    } catch (...) {
        definition.destroy();
        throw;
    }
}

[[nodiscard]] Entity start_interaction(Entity definition, Participants participants = {}) {
    const auto* data = definition.get<InteractionDefinition>();
    if (!data || !data->program) throw std::invalid_argument("Entity is not an interaction definition");
    auto program = data->program;
    if (!participants.world) participants.world = participants.player.world();
    if (!participants.world) participants.world = participants.npc.world();
    detail::ensure_session_type();
    auto session = Entity::create(participants.world);
    try {
        session.add(std::move(participants));
        auto& component = session.add<InteractionSession>();
        auto run = std::make_shared<detail::Execution>();
        run->session = session;
        run->program = std::move(program);
        run->cursor = run->program->entry;
        run->view.definition = definition;
        *session.get<InteractionState>() = run->view;
        component.get<detail::Runtime>()->execution = run;
        // Presentation consumers may subscribe before any later advance.
        detail::begin(run, [](const std::shared_ptr<detail::Execution>& current) {
            if (current->program->options.setup) {
                auto ctx = detail::context(*current);
                current->program->options.setup(ctx);
                if (detail::active(*current)) detail::schedule(current, detail::run_until_boundary);
            } else {
                detail::run_until_boundary(current);
            }
        });
        return session;
    } catch (...) {
        session.destroy();
        throw;
    }
}

[[nodiscard]] bool advance(Entity session) {
    const auto* component = session.component<InteractionSession>();
    return component && iroha::component_behaviors<InteractionSession>().advance(*component);
}

[[nodiscard]] bool choose(Entity session, ChoiceId choice) {
    const auto* component = session.component<InteractionSession>();
    return component && iroha::component_behaviors<InteractionSession>().choose(*component, choice);
}

[[nodiscard]] bool refresh_choices(Entity session) {
    const auto* component = session.component<InteractionSession>();
    return component && iroha::component_behaviors<InteractionSession>().refresh_choices(*component);
}

[[nodiscard]] bool cancel(Entity session) {
    const auto* component = session.component<InteractionSession>();
    return component && iroha::component_behaviors<InteractionSession>().cancel(*component);
}

}
