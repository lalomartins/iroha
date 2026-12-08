package("clockwork")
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
