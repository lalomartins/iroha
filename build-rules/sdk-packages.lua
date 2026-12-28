package("iroha")
    local localization_configs = is_plat("windows") and {toolchains = "msvc"} or {}
    local icu_configs = is_plat("windows") and {toolchains = "msvc", tools = true} or {}
    add_deps("icu4c 77.1", {system = false, configs = icu_configs})
    add_deps("yaml-cpp 0.8.0", {system = false, configs = localization_configs})
    on_load(function (package)
        package:set("installdir", path.join(os.scriptdir(), package:plat(), package:arch(), package:mode(), "iroha"))
    end)
    on_fetch(function (package)
        local libdir = package:installdir("lib")
        if os.isdir(package:installdir("modules")) then
            return {links = "iroha", linkdirs = libdir}
        end
    end)
package_end()

package("parlay")
    add_deps("iroha")
    on_load(function (package)
        package:set("installdir", path.join(os.scriptdir(), package:plat(), package:arch(), package:mode(), "parlay"))
    end)
    on_fetch(function (package)
        local libdir = package:installdir("lib")
        if os.isdir(package:installdir("modules")) then
            return {links = "parlay", linkdirs = libdir}
        end
    end)
package_end()

package("clockwork")
    add_deps("iroha")
    on_load(function (package)
        package:set("installdir", path.join(os.scriptdir(), package:plat(), package:arch(), package:mode(), "clockwork"))
    end)
    on_fetch(function (package)
        local libdir = package:installdir("lib")
        if os.isdir(package:installdir("modules")) then
            return {links = "clockwork", linkdirs = libdir}
        end
    end)
package_end()

package("clockwork-qt")
    add_deps("clockwork")
    on_load(function (package)
        package:set("installdir", path.join(os.scriptdir(), package:plat(), package:arch(), package:mode(), "clockwork-qt"))
    end)
    on_fetch(function (package)
        local libdir = package:installdir("lib")
        if os.isdir(package:installdir("modules")) then
            return {links = "clockwork-qt", linkdirs = libdir, defines = "QT_NO_KEYWORDS"}
        end
    end)
package_end()
