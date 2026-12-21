target("parlay")
    set_kind("static")
    add_files("src/*.cppm", {public = true})
    add_deps("iroha")

if not has_config("clockwork-sdk") then
target("parlay-demo")
    set_kind("binary")
    set_default(false)
    add_files("demo/*.cpp")
    add_deps("parlay")

target("parlay-tests")
    set_kind("binary")
    set_default(false)
    add_files("tests/*.cpp")
    add_deps("parlay")
    add_tests("default")
end
