# Development roadmap

This is the intended order of capabilities, not a claim that any particular step has been completed. The initial implementation focus is the Clockwork vertical slice in [CLOCKWORK.md](CLOCKWORK.md). Build useful intermediate applications. Add Axiom incrementally, not as a prerequisite for all other work.

| Stage | Deliverable | Done |
|---|---|---|
| 1 | Clockwork: minimal C++ GUI toolkit, beginning with clickable Hello World; grow widgets/text/input through real usage. | 2026-12-01 |
| 2 | Yordai: minimum interesting prototype with simulation and GUI reports, planning. | |
| 3 | Interim storage: simple persistence and identities/relationships for the game, with logs and event scheduling. Cloud backup and restore. | |
| 4 | Yordai: progression, missions, locations. | |
| 5 | Iroha runtime, first pass: persistent object environment, identities/references/services, restore across sessions; migrate Yordai. Cloud backup and restore. | |
| 6 | Yorday F&F demo and evolution based on feedback. Standing orders, “automation”, economy, more lore. | |
| 7 | Audio/video: Iroha services, Clockwork widgets and Yordai audio cues. | |
| 8 | Iroha runtime, second pass: load native C/C++ behaviors; structural declarations, generated headers, world API, stdlib, hot replacement, migration and introspection. Expand Axiom doubles/observation/assertions. | |
| 9 | Filament for Iroha: integrate basic 3D rendering, assets, materials, cameras; validate mobile and isolate backend-specific details. | |
| 10 | Yorday 3D visualizations, character customization. | |
| 11 | Sync subtrees/collections of objects between instances via cloud backup, with conflict resolution and optional user review. | |
| 12 | AI integration: general Iroha services and introspection. | |
| 13 | Aleph/Roji: formalize structural declarations and behavior language; native compilation from Iroha, FFI, sandboxing and explicit elevation; idiomatic Axiom APIs. | |
| 14 | Iroha development environment: Aleph, Roji, and data editing, debugger, sandboxed change simulation. | |
| 15 | Packaging: fork a world by manifest, select/reset/exclude state, distribute apps; explore test worlds. | |
| 16 | Surak: mature rendering, evaluate second backend, integrate physics/navigation as needed, implement cooperating planes and build substantial games. | |

## Future considerations

### Clockwork input handling

Clockwork has general key and pointer input handling. For a mature implementation, it's missing at least:

- Controller and motion events.
- prevent_default() — independently cancel native behavior associated with an event.
- Pointer capture and cancellation — essential for dragging and handling interrupted gestures.
- Text composition events — particularly for IMEs, where keystrokes and entered text have distinct lifecycles.
- Coordinate spaces — define host-relative, node-local, and eventually world-space coordinates explicitly for MR.

## Potential side projects

### Ogma: language learning tool

| 1 | Arabic vocabulary catalog and notes, useful for actual study. | |
| 2 | spaced repetition over knowledge items, exercises and mastery tracking. | |
| 3 | AI integration: smart learning assistance. | |
| 4 | Japanese learning intelligence: knowledge dependencies, progressive introduction, implicit review, Anki import and separate learner data/export for Mary. | |
| 5 | Audio/video: Ogma listening/multimedia exercises. | |

### Customizable (vibeable) mobile puzzles

* Basic color matching puzzles
  * water sort
  * loop parking
  * sushi conveyor
* Level generator
* Customize and experiment with rules using the AI

### Other

* Agatha: integrate persistent assistant/agent and tiered memory, introspection, authorized world interaction.
