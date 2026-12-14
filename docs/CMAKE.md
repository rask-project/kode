# The CMake plugin: running, deploying and testing

`rask-project/kode-cmake` configures, builds and runs a CMake project
(`docs/PLUGINS.md`, section 11 and P9). Its Run runs the chosen target's
executable in the build folder, where the folder is (this Mac or the
folder's host), with Kode's environment. That is not enough for:

- a GUI app on a host without a screen of its own in reach: Qt fails to find
  a platform (`QT_QPA_PLATFORM=offscreen` would do, or `vnc`);
- an app built for a device (cross-compiled here or on a host, with a Yocto
  SDK's toolchain file and sysroot) that runs on that device, reached by ssh;
- an Android app: an APK built by Qt's `androiddeployqt`, installed and
  started through `adb`.

This is the plan for those, in stages, each tried before the next.

## 1. What Qt Creator does

- A **kit** joins a toolchain, a Qt and a **device**. Devices: the desktop,
  Remote Linux (ssh: host, port, user, key) and Android (`adb`).
- A **run configuration** per target: executable, arguments, working folder,
  environment (the base one and its changes); "on %{Device:Name}" for a
  device's.
- A **deploy configuration**: steps run before Run. For Remote Linux: connect,
  kill the app still running (`RemoteLinux.KillAppStep`), copy the files
  (`RemoteLinux.RsyncDeployStep`, `rsync -rltv`, or SFTP) that the project's
  `install()` rules name, each to its destination, custom commands.
- Android: the APK made by the `apk` target (`androiddeployqt`), installed
  with `adb install`, its activity started, `logcat` shown.

All of that lives in Qt Creator's `CMakeLists.txt.user`: the person's, not
the project's.

## 2. CMake Presets do not cover it; their `vendor` maps can

Presets are configure, build, test, package and workflow presets: none runs
nor deploys. Each preset (and each file) may carry a `vendor` map,
`{"<domain>/<path>": …}`, which CMake ignores and a tool reads (Qt
Creator's: `qt.io/QtCreator/1.0`). Kode's, in a configure preset:

```json
"vendor": {
  "rask-project.github.io/Kode/1.0": {
    "run": {
      "arguments": ["--verbose"],
      "environment": { "QT_QPA_PLATFORM": "offscreen" },
      "workingDirectory": "${sourceDir}"
    },
    "device": { "type": "ssh", "destination": "root@device.local", "folder": "/opt/app" },
    "deploy": {
      "files": "install",
      "kill": true,
      "before": ["su -c 'systemctl stop my-app'"],
      "after": ["su -c 'chmod 4755 /opt/app/helper'"]
    }
  }
}
```

- `container` (SDK 1.19, `docs/DOCKER.md`): the configuration's commands
  run in a build extension's environment, by its `type` (the Docker
  plugin's `"docker"`).
- Inherited as the plugin resolves a preset's fields: a child's keys over its
  parents'. The presets' macros expanded (`${sourceDir}`, `${presetName}`,
  `$env{…}`…).
- Shared in `CMakePresets.json` (the project's device kind, deploy and run);
  personal in `CMakeUserPresets.json` (this person's device address), as the
  Qt path is (`docs/PLUGINS.md`, CMake).
- The plugin's own settings for a build and target (kept on this Mac with the
  initial configuration) come over the preset's: what Run Settings edits.
- Without Kode, a project may still deploy through CMake alone: an
  `add_custom_target(deploy …)` and a build preset whose `targets` is
  `["deploy"]` (stage D2 runs it).

## 3. Stages

### D1 — Run settings ✅

Arguments, environment (variables set and unset) and working folder per
build and target: a Run section in CMake Settings, the preset's `run` as the
start. Build Output shows the command with what was set. Covers a GUI app on
a host: `QT_QPA_PLATFORM=offscreen`, `DISPLAY=:0` (the host's own screen) or
`QT_QPA_PLATFORM=vnc:port=5900` (seen from the Mac with Screen Sharing).
Tests: the arguments and environment given, from a preset and edited.

### D2 — Build presets and targets ✅

A configuration's build presets (`buildPresets` whose `configurePreset` is
it): Build runs `cmake --build --preset <name>` (its `targets`, `jobs`,
`configuration`, `cleanFirst`); a Build Target menu for a target other than
all. A project's own `deploy` target runs this way. Tests: the presets read,
inherited and run.

### D3 — Devices ✅

Where Run runs: **the folder's machine** (as now), an **SSH device**
(destination, port, deploy folder) or an **Android device** (an `adb`
serial). SSH devices in the plugin's settings (Test Connection: `ssh … uname
-a`); Android ones listed by `adb devices -l`. The device chosen in the
status bar (a Device submenu), the preset's `device` as the start. ssh runs
from the machine the build is on: its keys (BatchMode), Kode's askpass when
that is this Mac. Tests: stand-in `ssh` and `adb` scripts.

### D4 — Deploy to an SSH device ✅

Deploy (Tools) and, on a device, before Run: kill the app still running
(`pkill -x <name>`); copy its files: the executable alone, or what the
install rules name (`cmake --install <build>` into a staging folder through
`DESTDIR`, then copied over keeping their places); `tar` through ssh (`tar
-cf - … | ssh <device> tar -xf - -C <folder>`), which a Yocto image has
even without rsync, else `rsync -rltv` when both sides have it; each step's
lines in Build Output. The preset's `deploy.before` and `deploy.after` — a
list of commands, or a string with them a line — run on the device before
and after the copy, each with a terminal (`su` asks for one); the first that
fails stops the deploy. Tests: stand-ins, then the test host as the device.

### D5 — Run on an SSH device ✅

`ssh -tt <device> 'cd <folder> && exec env K=V ./<app> <arguments>'`, its
output in Build Output; Stop kills it there (`pkill`) and ends ssh; its exit
code told. Run Target's items "on <device>". Tests: the test host as the
device, a GUI app with `QT_QPA_PLATFORM=offscreen`.

### D6 — Android ✅

The project's presets give Qt for Android's toolchain (`QT_HOST_PATH`,
`ANDROID_SDK_ROOT`, `ANDROID_NDK_ROOT`, `ANDROID_ABI`: the project's to say,
as the Qt path is). Build makes the target's APK (Qt's `<target>_make_apk`;
the APK under `<build>/android-build/build/outputs/apk/`); Deploy installs it
(`adb -s <serial> install -r`); Run starts it as its icon does (`adb shell
am start -n` the manifest's launcher activity, `cmd package
resolve-activity`: a splash first; with arguments Qt's own,
`org.qtproject.qt.android.bindings.QtActivity -e applicationArguments "…"`,
which reads them; the package from the build) and shows its log (`adb logcat --pid`); Stop: `am
force-stop`. `adb` from `ANDROID_SDK_ROOT/platform-tools`, else the PATH.
Emulators are listed by `adb` too; starting one comes later. Tests:
stand-in `adb`, then a real device.

### Status

All six in `kode-cmake` (`src/Running`, `src/Presets`, `Project`, CMake
Settings' Run view, the status bar's Device, Build Target and Build Preset
menus, Tools > Deploy, Settings > Plugins > CMake's devices). Tests
(`tst_cmake`): the vendor map down `inherits`, build presets, devices and
adb's list, arguments split and the environment, a run here with its
settings, Android's commands against stand-in `cmake` and `adb`, and with
`KODE_CMAKE_TEST_DEVICE` a Linux host as the SSH device: the program alone
and the install rules' files deployed, run there with its arguments and
environment. An Android app (Qt 6.12, arm64; Metronom, its splash first)
built, deployed and run on a phone and an emulator, its log followed and
stopped; Deploy builds through the build
preset when there is one, and every task of a preset's configuration gets the
configure preset's `environment` (a JDK's `JAVA_HOME` reaches Gradle without a
build preset too; a variable reading another, `$penv{…}`, is left to CMake). New Qt Configuration… > Android (the Configuration menu; the Qt plugin's, D7) finds the Qts for
Android (each ABI, version and the NDK it was built with from its
`qdevice.pri`; its host Qt of the same version, the one beside it first), the
SDKs with their NDKs, and the JDKs with `javac` (17 first): in the folders the
user added (the sheet's field, Settings > Plugins > Qt: a
Qt, an SDK, an NDK, a JDK or a folder holding them; one holding none is told),
Qt Creator's Qt versions and Android settings, the Qt on the PATH
(`qtpaths`/`qmake -query`), an Android project's `local.properties`,
`ANDROID_SDK_ROOT`/`ANDROID_HOME`/`ANDROID_NDK_ROOT`/`JAVA_HOME`,
`java_home -V`, and the usual places (`/opt/Qt`, `~/Qt`, Android Studio's); it adds a configure preset (Qt's toolchain,
`QT_HOST_PATH`, SDK and NDK; `JAVA_HOME` in its environment; Ninja when found)
and its build preset to CMakeUserPresets.json, then chooses it; its This Mac
segment does the same for this machine: the folder, its Qt (found the same
way) and build type, a preset with `binaryDir`, `CMAKE_PREFIX_PATH` and
`CMAKE_BUILD_TYPE`. Not yet: the
environment for an Android app (only its arguments), starting an emulator,
release builds (signing, AAB, several ABIs).

### D7 — CMake apart from Qt ✅

Not everyone building with CMake uses Qt: the CMake plugin is generic, the
Qt support a plugin of its own, `rask-project/kode-qt`, which adds to it
(never the other way: the CMake plugin works without it).

- **CMake's**: New Build Folder… — the folder, the build type, the
  generator and the C and C++ compilers found on the PATH (each left to CMake
  when not chosen), a toolchain file, prefix paths (`CMAKE_PREFIX_PATH`),
  search folders (the preset's `environment.PATH`, `"<folders>:$penv{PATH}"`)
  and cache variables (`NAME=value`, `NAME:TYPE=value`). Settings > Plugins >
  CMake > Search Folders: folders before the PATH for every task
  (`KODE_SEARCH_PATH`, read by the shells tasks and programs run in).
- **How they join**: SDK 1.10's `Builds` (`docs/PLUGINS.md`, section 5),
  in the SDK's library, no type of either plugin crossing. A
  `BuildExtension` adds a "New … Configuration" (its sheet, given the
  project as a `BuildProject`: `buildFolder()`, `addConfiguration()`, which
  writes CMakeUserPresets.json) and `Platform`s, given to `BuildExtensions`.
  A platform claims a build by its targets' names (its apps, run without a
  program here), lists its devices (`"<platform>:<serial>"`; a preset's
  `device` of any type but `ssh` is one) and gives the commands that deploy
  and run there, which the CMake plugin runs as its tasks.
- **The Qt plugin's**: New Qt Configuration… (This Mac, Android; iOS joins
  as a platform once it can be tested here), its folders (Settings > Plugins
  > Qt), Qt for Android as a platform (`<target>_make_apk`, adb).

### T1 — Tests (ctest) ✅

In the same plugin: tests need the configuration chosen, its build and its
output. Listed with `ctest --show-only=json-v1` (the configuration's test
preset, else `--test-dir <build>`) after each configure and build
(`gtest_discover_tests()` finds GoogleTest's cases at build time), each with
its group (GoogleTest's suite, else its first label) and where `add_test()`
named it. Run Tests (⌥⌘U), Run Failed Tests (⌥⇧⌘U) and Run Test at Cursor
(⌃⌥⌘U: the `TEST`/`TEST_F`/`TEST_P`/`TYPED_TEST` above the caret, its
parameterized and disabled cases too) build first (the `buildBeforeTest`
setting), then run `ctest --output-on-failure --output-junit
<build>/.kode-tests.xml` (`-R` for some), `CTEST_PARALLEL_LEVEL` the cores
unless set. Progress lines mark each test as it ends; the JUnit file gives
each its time, its failure and what it wrote. GoogleTest's `file:line:
Failure` (with the lines under it) and QtTest's `FAIL!` with its `Loc:` go
to the documents as errors. The Tests page (bottom panel): the tests by
group, each group's title collapsed until opened (its state, its count and
failures; open while filtering; Collapse and Expand All; ▶ on hover or its
right-click menu runs it), their state and time, a filter, failed only,
Run All, Run Failed, List Again, a test's menu (Run, Go to Failure, Go to
Definition, Copy Name) and the failed test's output. A click on a test
opens its source: a GoogleTest case where its program says
(`--gtest_list_tests --gtest_output=json`, asked of each program after
listing), else its program's first source (CMake's File API), else its
`add_test()`; a double click goes to the failure. A QtTest executable is one test, as ctest runs it.
`tests/projects/hello-ctest` has both kinds, some failing on purpose.

### Later

Debugging (gdb, lldb, `gdbserver` on a device, through DAP) and Qt's
Application Manager packages: after these, outside P9.
