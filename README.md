# Iroha

Iroha is an ecosystem of C++23 libraries and demos, including the Clockwork UI prototype and [Parlay](docs/PARLAY.md) for game interactions and branching dialogue. The project uses xmake and Qt Widgets for its desktop and Android UI demo.

## Requirements

- Git
- [xmake](https://xmake.io/)
- A C++23-capable compiler supported by xmake
- Qt 6 with the Widgets module, built for the compiler and platform you are targeting (for the Qt UI targets)

For Android builds, also install the Android SDK, Android NDK, JDK, and a Qt for Android kit matching the target ABI. Qt and xmake must use a compatible NDK. Qt's Android kit includes the host tools needed to package the app.

## Configure for your desktop

From the repository root, clear any previous platform configuration and let xmake select the current computer's native platform and architecture:

```sh
xmake f -c
```

This is also how to switch back to native Windows/Linux after configuring for Android. On desktop, xmake will select the host OS and architecture. If you want to state them explicitly, use:

```powershell
xmake f -c -p linux -a x64
xmake f -c -p windows -a x64
```

If Qt is not detected automatically, point xmake at the Qt kit for that platform:

```sh
xmake f --qt="/path/to/Qt/<version>/<platform-kit>"
```

Use a Qt kit built for the same compiler/toolchain xmake is using. After changing the Qt path or toolchain, clear and configure again with `xmake f -c`.

## Build and run the desktop demo

The Qt demo target is excluded from default builds, so name it explicitly:

```sh
xmake clockwork-qt-demo
xmake run clockwork-qt-demo
```

The demo opens the Clockwork widget gallery. A normal `xmake` build builds the default targets, including the core library.

## Configure and build for Android

Choose the ABI matching the device or emulator. Common values are `arm64-v8a` for most physical Android devices and `x86_64` for many desktop emulators. Configure with paths to the installed Android SDK, NDK, and matching Qt Android kit:

```powershell
xmake f -c -p android -a arm64-v8a -m debug `
  --qt="C:/Qt/<version>/android_arm64_v8a" `
  --android_sdk="C:/Users/<you>/AppData/Local/Android/Sdk" `
  --ndk="C:/Users/<you>/AppData/Local/Android/Sdk/ndk/<ndk-version>"
```

Set `JAVA_HOME` to the JDK used by the Qt Android kit before building. In PowerShell, for example:

```powershell
$env:JAVA_HOME = "C:/Path/To/JDK"
```

Use the equivalent paths for macOS or Linux. For an x86-64 emulator, use `-a x86_64` and the matching Qt kit. Then build the Qt app target:

```sh
xmake clockwork-qt-demo
```

xmake invokes Qt's Android deployment tools to package the APK. Find the generated APK with:

```powershell
Get-ChildItem build -Recurse -Filter *.apk
```

Connect a device with USB debugging enabled, or start an emulator, then install the APK. Replace the path and serial with the values on your machine:

```powershell
adb devices
adb -s <device-serial> install -r <path-to-apk>
```

Open the installed app from the launcher. To return to the desktop build afterward, clear the Android configuration with `xmake f -c` and build again.

### Android packaging note

The current xmake Qt rule can generate deployment settings that do not package the Android platform plugin correctly. A manual workaround was verified with Qt 6.12.1 on Windows. In the generated `android-deployment-settings.json`, remove the `deployment-dependencies` entry and set `qt` to a map containing only the selected ABI, plus `qtHostDir` pointing to the host Qt kit. For example:

```json
"qt": {
  "arm64-v8a": "C:/Path/To/Qt/6.12.1/android_arm64_v8a"
},
"qtHostDir": "C:/Path/To/Qt/6.12.1/mingw_64"
```

Use the actual Qt install paths and ABI on your machine. This workaround applies to the generated deployment settings for that build. The xmake rule has not yet been updated to generate this layout automatically.

## Tests

Test targets are currently opt-in and the test source files are not yet wired into the build scripts. Catch2 is declared as a dependency for the test targets.
