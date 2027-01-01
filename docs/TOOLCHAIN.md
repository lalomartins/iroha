# Prototype toolchain

## Current direction

Use Xmake for the C++ monorepo, with Xrepo and external package-manager integration where needed. The initial environment is Windows; maintain a path to Linux and eventual mobile builds. C++23 is the proposed initial standard, subject to actual compiler/library support. MSVC or Clang are candidates; inspect the configured toolchain rather than assuming either. Zed + clangd is the intended editor workflow, supported by a compilation database. No dependency on an IDE-specific project format.

The root build includes module-local `xmake.lua` files. Current targets include the `iroha/` core library implementing [CAT](CAT.md), the `clockwork/` library and a playground/demo target for exercising Clockwork. Add projects when needed, not empty scaffolding for the roadmap. Static library linking is an initial choice, not a permanent ABI decision.

Use named targets and `add_deps` for internal dependencies; export public include paths deliberately. Keep external dependencies with their consumers where practical. Explicit root `includes` are preferred over recursive automatic discovery. Use Xmake's lockfile policy and commit its generated dependency lockfile when supported by the actual setup. Generate `compile_commands.json` for clangd, and keep generated build products and local configuration out of version control.

Typical root commands (verify target names against the checkout):

```sh
xmake
xmake build iroha
xmake test iroha-tests/default
xmake build clockwork
xmake build clockwork-demo
xmake run clockwork-demo
xmake test
xmake f -m debug
xmake project -k compile_commands
```

Do not migrate the repository to CMake just because a third-party library uses CMake internally. A package can use its upstream build system. Prefer reliable upstream libraries for hard infrastructure problems; do not reimplement Unicode algorithms or OS integration as an exercise.

### Aleph module partitions

An Aleph source starts with a header such as `module isekai::journal` and can declare [Traits, Payloads, and Components](ALEPH.md). It generates the C++ partition `isekai.journal:types`. The handwritten primary module re-exports it with `export import :types;`.

Use the `aleph` rule and list the `.aleph` file with the target's other sources. An SDK consumer includes the rule from the same SDK directory as its package definitions.

```lua
local sdk = os.getenv("IROHA_SDK") or "./iroha-sdk"
includes(path.join(sdk, "sdk-packages.lua"))
includes(path.join(sdk, "aleph"))
add_requires("iroha")

target("journal")
    set_kind("static")
    add_packages("iroha")
    add_rules("aleph")
    add_files("src/journal.cppm", "src/journal.aleph")
target_end()
```

Xmake generates the partition under the target's generated-source directory during preparation. The module scanner and `xmake project -k compile_commands` use that generated `.cppm`. A normal build also creates the module binaries used by the compilation database.

Add `add_rules("aleph.app", {namespace = "isekai"})` to the application target to generate `app.generated` in the same preparation stage. It collects Aleph files from the application and its Xmake target dependencies. See [application initialization](ALEPH.md#application-initialization) for the C++ entry point and module hooks.

When switching build output directories, use a separate `XMAKE_CONFIGDIR` for each one. Xmake 3.1.2 can otherwise retain module paths from the previous directory in the compilation database.

The transformer runs on the host using Xmake's Lua interpreter. To run it separately from a build, use `xmake lua aleph/rules/aleph/transform.lua input.aleph output.cppm`. It discovers sibling modules from source files next to the input. Supply any module source files in other directories as additional arguments. In a published SDK, the script is `aleph/transform.lua`. The transformer has no dependency on the Iroha runtime or the target toolchain.

Run `xmake test aleph-test/default` for the in-tree smoke app. To exercise the same sources through the published SDK, change to `aleph/tests/sdk`, configure the matching toolchain and mode, and run `xmake test aleph-sdk-test/default`.

### Clang on Windows

Use `xmake f -c --toolchain=clang` and regenerate the compilation database by building the targets you are editing. When using the MSVC-built Qt kit, the native Clang driver targets `x86_64-pc-windows-msvc` and uses the Microsoft C++ standard library and runtime. This preserves compatibility with the installed Qt binaries. Clang remains the compiler for the project sources.

For editor support, use the clangd executable from the same LLVM installation as the compiler shown in `compile_commands.json`. Standalone LLVM includes both `clang++.exe` and `clangd.exe`. Zed can select an explicit clangd executable through its `lsp.clangd.binary.path` setting in a local `.zed/settings.json`. Switching compilers requires rebuilding module interfaces because their binary format is compiler-specific. Regenerate the compilation database with `xmake project -k compile_commands` if it still references the previous compiler.

## Publishing the Iroha SDK for local consumers

From Iroha, run `./publish-local.sh` on Linux or `./publish-local.ps1` in
PowerShell to build and install Iroha, Clockwork, its Qt adapter, and Parlay
under `build/sdk`. Repeat after changing any of these libraries. Both scripts
use a separate Xmake configuration.

The Bash script defaults to a native Linux release build with Clang. Use
`-p`, `-a`, and `-m` to set the platform, architecture, and mode. Pass extra
Xmake configure options after `--`, for example
`./publish-local.sh -m debug -- --qt=/path/to/qt`.

The PowerShell script defaults to Windows x64 release. Use `-Platform`,
`-Architecture`, `-Mode`, or `-ConfigureOptions` to select a different build
or Qt kit.

Consumers include `sdk-packages.lua` from the SDK directory and use
`add_requires` and `add_packages` for the installed libraries. Xmake compiles
the published module interfaces with the consumer's compiler. Build the SDK
and consumer with compatible toolchains, runtime libraries, and Qt kits.
On Linux, configure the consumer with `xmake f --toolchain=clang -m release`
and match the mode to the published SDK. For consumers that support it, set
`IROHA_SDK` to the absolute path to Iroha's `build/sdk` directory.
Yordai looks for the default SDK in the sibling Iroha checkout and accepts an
absolute `IROHA_SDK` override.

## Provisional dependencies

- Iroha uses ICU4C 77.1 for MessageFormat 2 and yaml-cpp for catalog parsing. The Windows ICU package builds locale data along with the libraries. Building that dependency from scratch requires a Python 3 launcher available as `py -3`.

- Qt for a first proof of concept Clockwork UIKit implementation. Do not assume that Qt is a permanent dependency; it is a temporary expedient for prototyping. The Qt build is a known pain point; do not introduce additional complexity or obscure the actual build requirements.
- Catch2 was suggested for interim unit tests; adopt it if useful, without designing a new test framework before actual needs emerge.
- Filament is the first intended 3D backend. A 2D drawing library (e.g. Skia or Blend2D) is a candidate for later evaluation, not a selected dependency. Wicked is a candidate for a second renderer, not an initial requirement.

## Filament packaging caveat

An unofficial Conan recipe exists: https://github.com/existedinnettw/conan-recipes/pull/59 (merged, Filament 1.77.3 in the reviewed PR). The supplied main-branch recipe requires Conan >= 2.20, rejects cross-building and non-Linux/non-Windows hosts, and restricts Windows to MSVC. It includes native build/asset tools. This is a promising desktop integration, not proof of Android support or of successful Xmake consumption. Pin and inspect the actual recipe revision when using it. Verify build-context tools versus target-context libraries, especially `matc` and `resgen`. Official Android binaries or extending the recipe are possible later paths; do not quietly remove validation checks.

## Validation beyond compilation

For a graphical milestone, record what was actually observed (window opens, button visible, activation changes state, cancellation behaves correctly). A headless assertion proves semantics, not rendered appearance or real input routing. Use the available desktop/device interaction tools where feasible, and explicitly distinguish observations from unexecuted checks. Do not introduce an emulator or GUI automation framework solely for the first desktop button.
