local localization_configs = is_plat("windows") and {toolchains = "msvc"} or {}
-- The Windows ICU recipe otherwise installs a stub data DLL without locale resources.
local icu_configs = is_plat("windows") and {toolchains = "msvc", tools = true} or {}
add_requires("icu4c 77.1", {system = false, configs = icu_configs})
add_requires("yaml-cpp 0.8.0", {system = false, configs = localization_configs})

target("iroha")
    set_kind("static")
    add_files("src/*.cppm", {public = true})
    add_files("src/localization.cpp")
    add_packages("icu4c", "yaml-cpp", {public = true})

if not has_config("iroha-sdk") then
target("iroha-helloworld")
    set_kind("binary")
    set_default(false)
    add_files("demo/helloworld.cpp")
    add_deps("iroha")

target("iroha-tests")
    set_kind("binary")
    set_default(false)
    add_files("tests/*.cpp")
    add_deps("iroha")
    add_tests("default")
end
