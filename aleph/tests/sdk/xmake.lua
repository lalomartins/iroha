set_project("aleph-sdk-test")
set_languages("cxx23")
add_rules("mode.debug", "mode.release")

local sdk = os.getenv("IROHA_SDK") or "../../../build/sdk"
includes(path.join(sdk, "sdk-packages.lua"))
includes(path.join(sdk, "aleph"))
add_requires("iroha", {system = false, configs = {debug = is_mode("debug")}})

target("aleph-sdk-test")
    set_kind("binary")
    add_packages("iroha")
    add_rules("aleph")
    add_files("../smoke.aleph", "../smoke.cppm", "../root.cppm", "../objects.aleph", "../objects.cppm", "../main.cpp")
    add_tests("default")
target_end()
