rule("iroha.qt.android.apk")
    add_deps("qt.shared")

    on_load(function (target)
        target:add("frameworks", "QtWidgets", "QtGui", "QtCore")
    end)

    after_build(function (target)
        import("core.base.json")
            import("core.tool.toolchain")

            local abi = target:arch()
            local triples = {
                ["arm64-v8a"] = "aarch64-linux-android",
                ["x86_64"] = "x86_64-linux-android"
            }
            local triple = assert(triples[abi], "Unsupported Android ABI: " .. abi)

            local qt = assert(target:data("qt"), "Qt kit not found")
            local host_bin = assert(qt.bindir_host, "Qt host kit not found")
            local ndk = assert(toolchain.load("ndk", {
                plat = target:plat(),
                arch = abi
            }), "Android NDK toolchain not found")
            local java_home = assert(os.getenv("JAVA_HOME"), "Set JAVA_HOME first")

            local name = target:basename()
            local workdir = path.absolute(path.join(target:targetdir(), "qt-package", target:name()))
            local output = path.join(workdir, "android-build")
            local libs = path.join(output, "libs", abi)
            local settings = path.join(workdir, "android-deployment-settings.json")
            local apk = path.absolute(path.join(target:targetdir(), name .. ".apk"))

            os.mkdir(libs)
            os.cp(target:targetfile(), path.join(libs, "lib" .. name .. "_" .. abi .. ".so"))

            json.savefile(settings, {
                qt = {[abi] = qt.sdkdir},
                qtHostDir = path.directory(host_bin),
                sdk = ndk:config("android_sdk"),
                ndk = ndk:config("ndk"),
                sdkBuildToolsRevision = ndk:config("build_toolver"),
                ["ndk-host"] = "windows-x86_64",
                ["tool-prefix"] = "llvm",
                ["toolchain-prefix"] = "llvm",
                ["stdcpp-path"] = path.join(ndk:config("ndk_sysroot"), "usr", "lib"),
                architectures = {[abi] = triple},
                ["application-binary"] = name,
                ["qml-root-path"] = os.projectdir(),
                ["qml-importscanner-binary"] = path.join(host_bin, "qmlimportscanner.exe"),
                ["rcc-binary"] = path.join(host_bin, "rcc.exe"),
                useLLVM = true
            })

            os.vrunv(path.join(host_bin, "androiddeployqt.exe"), {
                "--input", settings,
                "--output", output,
                "--jdk", java_home,
                "--apk", apk
            })
    end)
