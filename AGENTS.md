# Iroha ecosystem — agent instructions

This repository develops a whole experimental technology ecosystem. Iroha is both the umbrella name and the name of the eventual persistent runtime; the latter is not a prerequisite for the initial C++ applications.

## Working relationship

- The maintainer owns architecture, product semantics and significant design decisions; agents handle implementation and mechanical work. Make routine implementation choices independently. Investigate factual uncertainties rather than asking the maintainer to do the research. Raise consequential unresolved design/API decisions before committing to them.
- Prefer small, direct, idiomatic implementations. Add abstraction when it earns its keep in a current use case or protects an already established architectural boundary. Avoid speculative frameworks, unrelated refactoring and dependencies without a concrete purpose.
- Prefer code-first, type-safe APIs and small domain-specific DSLs to opaque configuration blobs, stringly typed dispatch and elaborate meta-frameworks. Tooling should produce inspectable source where appropriate. Aleph declarations and Iroha's eventual dynamic runtime are deliberate exceptions, not reasons to introduce ad hoc reflection today.
- Do not invent library APIs, tool behavior or verification results. For UI work, distinguish a successful build or headless test from observing an actual running interface. When feasible, launch and interact with the application and verify the resulting state.
- Keep handoffs concise and concrete: what changed, consequential decisions or deviations, observed results, unresolved issues and any genuinely necessary manual steps. Treat the maintainer as technically competent.
- If the API changed in a significant way, check if it's relevant to update the agent skill in `skills/iroha-apps`.

## Architectural guardrails

- Model meaning before mechanism. Preserve semantic identity independently of presentation, backend and physical interaction.
- Favor cooperating, largely independent systems over mandatory layered hierarchies. Separate domain meaning from general infrastructure; do not force unrelated products into a universal abstraction.
- Keep state, behavior and interaction inspectable and testable without physical devices where practical. Do not make agents or tests simulate screen coordinates to perform semantic operations.
- Follow the current milestone, not the entire eventual ecosystem. Build real vertical slices; preserve known boundaries without implementing hypothetical future machinery.
- The initial projects are ordinary C++ libraries and applications. Do not introduce a fake Iroha runtime, Roji parser, custom ECS or full Axiom framework merely to anticipate the roadmap.

## Read only the relevant context

| Document | Scope |
|---|---|
| [ARCHITECTURE](docs/ARCHITECTURE.md) | Product names, shared principles, future runtime and tooling boundaries |
| [TOOLCHAIN](docs/TOOLCHAIN.md) | Xmake monorepo, C++, native dependencies and validation |
| [CLOCKWORK](docs/CLOCKWORK.md) | Widget architecture, presentation, input, international text, current first slice |
| [OGMA](docs/OGMA.md) | Learning model, persistence and exercise scheduling |
| [SURAK](docs/SURAK.md) | Game planes, renderer neutrality and integration boundaries |
| [ROADMAP](docs/ROADMAP.md) | Milestone order and explicit deferrals |

The docs distinguish design commitments from provisional implementation choices. Inspect the actual repository before assuming any milestone is complete. Update affected documentation when an architectural decision changes; do not silently promote an experiment into a permanent constraint.
