# Clockwork

## Design commitments

Clockwork is a general interactive interface toolkit, not a desktop-only GUI framework. Desktop/mobile applications, game HUDs and menus, diegetic world interfaces and XR are first-class architectural targets. Applications must be able to express their own design language, including replacing widget presentation, not merely choosing a palette.

Keep these responsibilities distinct:

| Responsibility | Examples |
|---|---|
| Semantic widget | value, enabled state, activation, validation, application events |
| Presentation | geometry, layout, style, animation, visual feedback, interaction mapping |
| Rendering | drawing shapes/text/images; eventually meshes/materials/compositing |
| Platform/interaction integration | windows, device events, input translation, IME, clipboard, DPI, lifecycle |

A button's activation does not depend on SDL, a rectangle, a mouse or a particular color. A presentation can use those mechanisms to implement activation. Geometry, hit testing and transient pointer interaction may live in the presentation or its interaction machinery; do not store renderer-specific objects in the semantic model. Multiple presentations of one semantic control should be possible without duplicating application state.

Customization should eventually span tokens, state-dependent styling, templates and custom presentations. A fantasy lever and a desktop slider may share bounded-value semantics while differing radically in appearance and interaction. The specific styling API is not settled.

Do not assume the interface root is an OS window, a screen or even a plane. A 2D layout is a valid presentation strategy, not a universal model. A rendered UI texture suffices for many game/XR surfaces but not volumetric controls. Keep an extension path for genuinely spatial presentation, hit testing and manipulation. Do not implement a spatial layout engine or XR API in the first milestone.

Separate raw physical events from semantic interaction. Mouse click, touch, keyboard, gamepad and XR activation may ultimately target the same operation. Retain access to lower-level events where meaningful. Test and agent access should use the semantic model rather than rely exclusively on simulated input.

## Composite state

Calling a composite with no arguments creates fresh state on each mount. `Child(context)` and `Child.with(context.state())` mount a child against the parent's state source. `Child(context, Member{})` and `Child.with(context.project(Member{}))` mount a child against a writable projection, where `Member` is a `StateMember` alias for the selected field.

A projected child's `update()` edits that field in the latest parent state when the edit is processed. Its `emit()` replaces the field. Both go through the parent commit queue and preserve sibling fields. Projected children receive updates when their field changes. `State::sub()` continues to expose a read-only projection.
