if not has_config("iroha-sdk") then
    add_requires("catch2 3.x")
end

target("clockwork-qt")
    add_rules("qt.static")
    add_defines("QT_NO_KEYWORDS", {public = true})
    add_files("src/qt.cppm", {public = true})
    add_files("src/qt.cpp")
    add_deps("clockwork")
    add_frameworks("QtWidgets", "QtGui", "QtCore")

if not has_config("iroha-sdk") then
target("clockwork-qt-tests")
    add_rules("qt.console")
    set_default(false)
    add_files("tests/**.cpp")
    add_frameworks("QtWidgets", "QtGui", "QtCore")
    add_deps("clockwork")
    add_deps("clockwork-gallery")
    add_deps("clockwork-qt")
    add_packages("catch2")
    add_tests("default")

target("clockwork-qt-demo")
    if is_plat("android") then
        add_rules("iroha.qt.android.apk")
    else
        add_rules("qt.widgetapp")
    end
    -- Xmake's Qt rule selects mainCRTStartup for the native linker, but
    -- omits it when the Windows linker is invoked through Clang's driver.
    if is_plat("windows") and is_config("toolchain", "clang") then
        add_ldflags("-Wl,/ENTRY:mainCRTStartup", {force = true})
    end
    set_default(false)
    add_files("demo/**.cpp")
    add_deps("clockwork-gallery", "clockwork-counter-demo")
    add_deps("clockwork-qt")
end
