target("iroha")
    set_kind("static")
    add_files("src/*.cppm", {public = true})

if not has_config("clockwork-sdk") then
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
