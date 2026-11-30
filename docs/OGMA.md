# Ogma

Ogma is a language learning application, initially serving the maintainer's Arabic vocabulary study. It is also the first real consumer of Clockwork and Iroha. Build useful everyday functionality rather than a showcase application.

## Model

The unit of learning and scheduling is a **knowledge item**, not a flashcard. An exercise is one way to practice or assess an item, not its identity. A single item can produce recognition, recall, reading and eventually listening/other exercises. The exact scheduling algorithm and mastery representation are open.

Preserve durable knowledge-item identities, relationships and raw review observations separately from derived scheduling state. Model mastery in more than one dimension where actual requirements justify it. Keep deterministic scheduling logic inspectable and independently testable. Avoid hardcoding assumptions specific to one language into the common model.

## Progression

1. Start with an Arabic vocabulary catalog and study notes; practical entry, organization and retrieval.
2. Add spaced repetition over items and selectable/generated exercises. Use real study experience to evaluate scheduling.
3. Migrate interim persistence to Iroha when it exists. Do not implement the full persistent world to support the initial catalog.
4. Introduce AI-supported vocabulary acquisition, explanations, exercises and assessment; AI should be a service, not the authoritative scheduler or sole source of review history.
5. Develop Japanese-specific knowledge relationships: kanji, readings, compounds, vocabulary and grammatical constructions. Introduce material progressively, considering existing knowledge and prerequisites. Composite reviews can supply evidence about constituent items; sufficient implicit review can graduate/suspend explicit review. Do not equate one successful composite response with proof of every constituent skill.
6. Import the maintainer's existing Japanese Anki data, support a separate learning database for Mary, and establish usable import/export or early distribution for external testing. These precede general Iroha world packaging.

International text input and presentation are core functional requirements. Do not confuse vocabulary storage or glyph drawing with correct multilingual editing.
