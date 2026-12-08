if not has_config("clockwork-sdk") then
    add_requires("catch2 3.x")
end

target("clockwork")
    set_kind("static")
    add_files("src/*.cppm", {public = true})

if not has_config("clockwork-sdk") then
    target("clockwork-gallery")
        set_kind("static")
        set_default(false)
        add_files("src/demo/gallery.cppm", {public = true})
        add_deps("clockwork")

    target("clockwork-counter-demo")
        set_kind("static")
        set_default(false)
        add_files("src/demo/counter.cppm", {public = true})
        add_deps("clockwork")

    target("clockwork-tests")
        set_kind("binary")
        set_default(false)
        -- add_files("tests/**.cpp")
        add_deps("clockwork")
        add_packages("catch2")
        add_tests("default")
end
