# Prototype toolchain

## Current direction

Use Xmake for the C++ monorepo, with Xrepo and external package-manager integration where needed. The initial environment is Windows; maintain a path to Linux and eventual mobile builds. C++23 is the proposed initial standard, subject to actual compiler/library support. MSVC or Clang are candidates; inspect the configured toolchain rather than assuming either. Zed + clangd is the intended editor workflow, supported by a compilation database. No dependency on an IDE-specific project format.

The root build includes module-local `xmake.lua` files. Initial modules are `clockwork/` (library), `ogma/` (application when started), and a playground/demo target for exercising Clockwork. Add projects when needed, not empty scaffolding for the roadmap. `iroha` as the repository name does not imply that a runtime target already exists. Static Clockwork linking is an initial choice, not a permanent ABI decision.

Use named targets and `add_deps` for internal dependencies; export public include paths deliberately. Keep external dependencies with their consumers where practical. Explicit root `includes` are preferred over recursive automatic discovery. Use Xmake's lockfile policy and commit its generated dependency lockfile when supported by the actual setup. Generate `compile_commands.json` for clangd, and keep generated build products and local configuration out of version control.

Typical root commands (verify target names against the checkout):

```sh
xmake
xmake build clockwork
xmake build clockwork-demo
xmake run clockwork-demo
xmake test
xmake f -m debug
xmake project -k compile_commands
```

Do not migrate the repository to CMake just because a third-party library uses CMake internally. A package can use its upstream build system. Prefer reliable upstream libraries for hard infrastructure problems; do not reimplement Unicode algorithms or OS integration as an exercise.

## Publishing Clockwork for local consumers

From Iroha, run `./publish-clockwork.ps1` in PowerShell to build and install
Clockwork and its Qt adapter under `build/sdk`. Repeat after changing either
library. The script uses a separate Xmake configuration and defaults to Windows
x64 release. Use `-Platform`, `-Architecture`, `-Mode`, or
`-ConfigureOptions` to select a different build or Qt kit.

Consumers include `clockwork-packages.lua` from the SDK directory and use
`add_requires` and `add_packages` for the installed libraries. Xmake compiles
the published module interfaces with the consumer's compiler. Build the SDK
and consumer with compatible toolchains, runtime libraries, and Qt kits.
Yordai looks for the default SDK in the sibling Iroha checkout and accepts an
absolute `IROHA_SDK` override.

## Provisional dependencies

- Qt for a first proof of concept Clockwork UIKit implementation. Do not assume that Qt is a permanent dependency; it is a temporary expedient for prototyping. The Qt build is a known pain point; do not introduce additional complexity or obscure the actual build requirements.
- Catch2 was suggested for interim unit tests; adopt it if useful, without designing a new test framework before actual needs emerge.
- Filament is the first intended 3D backend. A 2D drawing library (e.g. Skia or Blend2D) is a candidate for later evaluation, not a selected dependency. Wicked is a candidate for a second renderer, not an initial requirement.

## Filament packaging caveat

An unofficial Conan recipe exists: https://github.com/existedinnettw/conan-recipes/pull/59 (merged, Filament 1.77.3 in the reviewed PR). The supplied main-branch recipe requires Conan >= 2.20, rejects cross-building and non-Linux/non-Windows hosts, and restricts Windows to MSVC. It includes native build/asset tools. This is a promising desktop integration, not proof of Android support or of successful Xmake consumption. Pin and inspect the actual recipe revision when using it. Verify build-context tools versus target-context libraries, especially `matc` and `resgen`. Official Android binaries or extending the recipe are possible later paths; do not quietly remove validation checks.

## Validation beyond compilation

For a graphical milestone, record what was actually observed (window opens, button visible, activation changes state, cancellation behaves correctly). A headless assertion proves semantics, not rendered appearance or real input routing. Use the available desktop/device interaction tools where feasible, and explicitly distinguish observations from unexecuted checks. Do not introduce an emulator or GUI automation framework solely for the first desktop button.
