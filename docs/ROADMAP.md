# Development roadmap

This is the intended order of capabilities, not a claim that any particular step has been completed. The initial implementation focus is the Clockwork vertical slice in [CLOCKWORK.md](CLOCKWORK.md). Build useful intermediate applications. Add Axiom incrementally, not as a prerequisite for all other work.

| Stage | Deliverable | Done |
|---|---|---|
| 1 | Clockwork: minimal C++ GUI toolkit, beginning with clickable Hello World; grow widgets/text/input through real usage. | 2026-12-01 |
| 2 | Ogma: Arabic vocabulary catalog and notes, useful for actual study. | |
| 3 | Interim storage: simple persistence and identities/relationships for Ogma, with review history separate from derived scheduling. Cloud backup and restore. | |
| 4 | Ogma: spaced repetition over knowledge items, exercises and mastery tracking. | |
| 5 | Iroha runtime, first pass: persistent object environment, identities/references/services, restore across sessions; migrate Ogma. Cloud backup and restore. | |
| 6 | AI integration: general Iroha services and Ogma learning assistance. | |
| 7 | Japanese learning intelligence: knowledge dependencies, progressive introduction, implicit review, Anki import and separate learner data/export for Mary. | |
| 8 | Iroha runtime, second pass: load native C/C++ behaviors; structural declarations, generated headers, world API, stdlib, hot replacement, migration and introspection. Expand Axiom doubles/observation/assertions. | |
| 9 | Sync subtrees/collections of objects between instances via cloud backup, with conflict resolution and optional user review. | |
| 10 | Agatha: integrate persistent assistant/agent and tiered memory, introspection, authorized world interaction. | |
| 11 | Audio/video: Iroha services, Clockwork widgets and Ogma listening/multimedia exercises. | |
| 12 | Aleph/Roji: formalize structural declarations and behavior language; native compilation from Iroha, FFI, sandboxing and explicit elevation; idiomatic Axiom APIs. | |
| 13 | Packaging: fork a world by manifest, select/reset/exclude state, distribute apps; explore test worlds. | |
| 14 | Filament for Iroha: integrate basic 3D rendering, assets, materials, cameras; validate mobile and isolate backend-specific details. | |
| 15 | Puzzle game library and actual games: use 3D rendering even for mechanically 2D games, validate real-time use, packaging and distribution. No mandatory standalone 2D game engine detour. | |
| 16 | Surak: mature rendering, evaluate second backend, integrate physics/navigation as needed, implement cooperating planes and build substantial games (current game priority is a separate product decision). | |

Clockwork's eventual game/XR needs and parallel renderer experiments may justify bringing a narrow renderer experiment forward, but the main roadmap is not permission to implement all later systems now. Conversely, do not violate settled architectural boundaries for a shortcut. Keep the implementation minimal, not the architecture shortsighted.
