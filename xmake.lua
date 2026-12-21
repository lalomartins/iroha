set_project("iroha-ecosystem")
set_languages("cxx23")

add_rules("mode.debug", "mode.release")
add_rules("plugin.compile_commands.autoupdate")

set_policy("package.requires_lock", true)

option("clockwork-sdk")
    set_default(false)
    set_showmenu(true)
    set_description("Configure the Iroha, Clockwork and Parlay libraries for SDK publishing")
option_end()

if is_plat("android") then
    add_cxxflags("-fPIC")
end

includes("build-rules/qt-android-apk.lua")
includes("iroha", "clockwork", "clockwork-qt", "parlay")
if not has_config("clockwork-sdk") then
    includes("playground")
end
