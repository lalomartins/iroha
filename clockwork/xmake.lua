target("clockwork")
    set_kind("static")
    add_files("src/*.cppm", {public = true})
    add_deps("iroha")

if not has_config("clockwork-sdk") then
    target("clockwork-gallery")
        set_kind("static")
        set_default(false)
        add_files("src/demo/gallery.cppm", {public = true})
        add_deps("clockwork", "clockwork-counter-demo")

    target("clockwork-counter-demo")
        set_kind("static")
        set_default(false)
        add_files("src/demo/counter.cppm", {public = true})
        add_deps("clockwork")

    target("clockwork-tests")
        set_kind("binary")
        set_default(false)
        add_files("tests/**.cpp")
        add_deps("clockwork")
        add_tests("default")
end
