set_project("iroha-ecosystem")
set_languages("cxx23")

add_rules("mode.debug", "mode.release")
add_rules("plugin.compile_commands.autoupdate")

set_policy("package.requires_lock", true)

includes("clockwork", "clockwork-qt", "ogma", "playground")
