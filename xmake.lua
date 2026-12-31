set_project("iroha-ecosystem")
set_languages("cxx23")

add_rules("mode.debug", "mode.release")

set_policy("package.requires_lock", true)

option("iroha-sdk")
    set_default(false)
    set_showmenu(true)
    set_description("Configure the Iroha, Clockwork and Parlay libraries for SDK publishing")
option_end()

-- SDK builds use a separate cache; keep the editor's compilation database
-- pointed at the regular development build.
if not has_config("iroha-sdk") then
    add_rules("plugin.compile_commands.autoupdate")
end

if is_plat("android") then
    add_cxxflags("-fPIC")
end

includes("build-rules/qt-android-apk.lua")
includes("iroha", "clockwork", "clockwork-qt", "parlay", "aleph")
if not has_config("iroha-sdk") then
    includes("playground")
end
