# Ecosystem architecture

## Identity and scope

| Name | Responsibility |
|---|---|
| Iroha | Persistent object world, runtime and integrated development environment; successor in spirit to Smalltalk/Squeak |
| Clockwork | Interactive interface toolkit, including games and XR |
| Ogma | Language learning, knowledge modelling and spaced repetition |
| Axiom | Testing, mocking, spying, assertions and behavior verification infrastructure |
| Agatha | Integrated AI assistant and agent with persistent, tiered memory |
| Aleph | Declarative structure and configuration language |
| Roji | Native-compiled behavior programming language |
| Surak | Game engine organized around cooperating planes |
| Parlay | Authoring and execution of game interactions, dialogue and narrative sequences |

Agatha is a name, not an acronym. Native library integrations retain upstream names (e.g. Filament for Iroha, Jolt for Iroha).

## Shared philosophy

Semantic identity comes first: a game entity is not a mesh, a widget is not a rectangle, a knowledge item is not a flashcard. Multiple representations or mechanisms may serve one identity. A mechanism can be replaced without redefining the thing it serves.

Prefer orthogonality, explicit contracts and composition. A plane is not a layer: systems need not form a fixed stack. Clockwork and Surak share this philosophy, but should develop their own concrete machinery until genuinely common requirements emerge.

Provide meaningful operations and inspectable state, rather than requiring tools to reconstruct intent from opaque representations. Axiom and Agatha should benefit from the same runtime capabilities used by the applications. Keep the general mechanism separate from domain-specific policy.

## Iroha's core object model

The `iroha` C++ library implements the [Composite Architecture of Types (CAT)](CAT.md), Iroha's core object model. An entity has a 32-bit generational handle and may exist independently of components or payloads. Handles are invalidated on destruction, and exhausted generations are retired. Each component type has a registered definition containing its behavior contract and payload requirements. An entity can have one instance of each component type. Components can implement Traits, typed behavior contracts that callers look up on an entity.

Payloads are stored in per-type tables keyed by the entity and an optional component ID. Shared payloads belong to the entity and may be created independently or by a component's requirements. A component instance with owned payloads receives a unique ID. Component destruction removes only its owned payloads, while entity destruction removes all its components and payloads. Failed component construction removes any payloads created by that attempt.

Only handle and component ID allocation are synchronized in this first slice. Component and payload tables require serialized access.

Built-in hierarchy components maintain parent links and either a sequence of children (`ParentOf`) or a single child (`WrapperOf`). Both representations are traversed through the same hierarchy API. The built-in Observable component enables event delivery using its entity's shared Observers payload. General `emit` delivers immutable typed event data to local listeners and ancestors along propagating parent links. Observable Payload replacements emit a typed `PayloadChanged<T>` event through the same machinery. Change-aware `set` and copy-and-edit `update` suppress identity and equality no-ops, while `emit_state` always commits a replacement and emits its state change. Nested operations are processed in order. Component definitions can additionally provide an initializer that runs after their required payloads are created.

A typed Factory runs a construction Behavior against either a newly allocated Entity or an existing Entity. Clockwork uses Factories to realize its UI recipes into entities, giving every widget and composite a live identity while allowing state and observation to cross UI hierarchy boundaries.

Parlay is a standalone Iroha library for declarative interactions. Each immutable definition is reusable across Entity-backed sessions with independent execution and participant bindings. The runner exposes observable presentation state and waits at dialogue, choice and turn boundaries. Game effects operate on ordinary Entity Payloads, and presentation remains independent of execution. See [Parlay](PARLAY.md).

World marks an Entity as a world without requiring any Payloads. Entities may explicitly link to a world using `set_world`, independently of their parent relationships. `World::create` uses its static Factory to construct a World, configure its WorldClock and install an EntityRegistry for named Entity lookup. WorldClock is a built-in Component for advancing scaled world time, independent of any particular game or presentation. Its owned state and schedules support a calendar reference, recurring tick events and one-shot alarms. The application supplies elapsed wall time on the owning thread, and deadlines are processed through the Iroha event queue in chronological order.

## Future Iroha runtime

Iroha is a living environment, not just a launcher or an application framework. A world persists across sessions. Objects have stable identities, persistent references, structure and behavior. Classes, traits, services (including singletons) and their behavior associations are declared separately from executable behavior.

The first runtime implementation addresses persistence and actual Ogma migration. The second introduces dynamically loadable compiled C/C++ behaviors, APIs for interacting with the world, generated native bindings/headers, introspection and hot behavior replacement. Keep schema evolution and behavior replacement distinct. Do not use C++ object addresses, raw memory dumps or a compiler-specific ABI as the durable identity/schema model. Exact storage, ABI, migration, concurrency and reload mechanisms remain design tasks.

Agatha eventually participates in the environment through meaningful introspection and authorized operations. Persistent memory and conversations are part of its design. Do not treat the AI as a mandatory intermediary for deterministic operations.

Axiom is inspired by MockK and Strikt: composable assertions, doubles, spying, interception, argument matching/capture and interaction verification, not merely a test runner. Grow it alongside actual needs. General interception, observation and substitution mechanisms that also serve Agatha belong in the runtime where appropriate. Early tests can use ordinary C++ tools; no reason to block development on Axiom.

World distribution eventually forks an existing world using a manifest that selects included objects/services/behaviors/resources and specifies reset or exclusion of state. Personal information, credentials and development-only capabilities must not leak into distributed worlds. The same model may support isolated test worlds, but exact mechanics are open.

## Aleph and Roji — direction, not a language specification

Separate descriptions of what exists from implementations of what it does. Aleph handles declarations, structure and configuration. Roji handles executable behavior. The current Aleph tool recognizes a module header and generates an empty C++ partition, establishing the build integration before type declarations are designed. See [Aleph module partitions](TOOLCHAIN.md#aleph-module-partitions).

Roji's intended inspirations: Kotlin's trailing lambdas and DSL readiness (including possible multiple named lambda arguments), properties, delegation and coroutine communication; Rust's separation of traits, structs and implementations; Rust/Swift-quality pattern matching; destructuring and construction; native compilation rather than JVM/CLR. Async/suspend and useful coordination primitives are expected. Native FFI, sandboxing and explicit unsafe/elevation mechanisms matter. These are design goals, not instructions to implement speculative language features now.

## Native library boundaries

Expose useful general capabilities at Iroha level where practical; implement game semantics in Surak adapters. A renderer or physics library can be useful for non-game applications too. Do not invent a complete generalized FFI or universal plugin API while merely integrating the first dependency. Establish concrete boundaries first.
