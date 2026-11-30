# Surak

Future game engine, not an initial Clockwork dependency. Code-first, modular, testable, DSL-friendly; prevent spaghetti without imposing a monolithic engine architecture. The original goal is the efficiency/flexibility of ECS-oriented engines without their cognitive overhead.

## Planes, not layers

Planes are largely independent, unordered cooperating systems. The game plane owns domain rules, semantic attributes and game outcomes. Rendering owns visual representations; physics owns physical simulation; input translates physical input to game intent; other planes may handle AI, audio and navigation as required. Each plane can choose its own internal representation, including ECS where appropriate.

A stable entity identity associates representations across planes. Do not equate an entity with a mesh, a rigid body or a mandatory shared component bag. A plane can be absent, replaced or independently exercised when the application permits it. A headless game test should not need graphics hardware.

Use explicit events, commands and queries or other well-defined contracts across planes; avoid one plane directly mutating another's internal state. E.g. physics reports contact, the game plane decides damage/outcomes; rendering can observe physical poses; game intent may request movement. Exact event ordering, lifecycle, consistency, ownership and synchronization mechanisms are unresolved design work. Do not assume networking, deterministic simulation or universal event sourcing.

## Rendering and native integrations

Filament is the selected first 3D renderer direction, especially for mobile and puzzle/casual applications. Wicked is a candidate for a more feature-rich desktop/console renderer; OGRE-Next is another candidate. Integrate one first, without letting its API or ECS dictate Surak's public semantics. Do not implement two rendering backends before validating the first. Later backend selection is a separate task.

Native integrations expose general capabilities at Iroha level; Surak adapters supply game meaning. Jolt, Recast/Detour and MeshOptimizer are candidates, not mandates. Do not expose backend-specific handles as universal entity identities. Keep the boundary concrete rather than preemptively designing a lowest-common-denominator API.

Clockwork shares the semantic/presentation separation and must support in-game visual styles, diegetic and spatial UI. A physical lever could participate in both Surak and Clockwork, but common machinery is not yet specified. Do not force shared implementation solely because the architectures rhyme.

A parallel mobile game/renderer experiment can inform early Filament work. It is not a prerequisite for the Clockwork demo or an instruction to bring the whole Surak milestone forward.
