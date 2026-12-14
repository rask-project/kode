# The Docker plugin: building in a container

A project whose SDK lives in an image (a cross toolchain, a Qt, the
libraries it links) is configured, built, tested and run inside a container
of that image, from Kode, on this Mac or on an ssh:// folder's host. The
plugin is `rask-project/kode-docker`; it adds to the CMake plugin as the Qt
plugin does (`docs/CMAKE.md`, D7): the CMake plugin knows nothing of Docker.

## 1. What others do

- **Qt Creator's Docker device**: an image as a device; a container started
  from it for the session (`docker create` + `start`, the user's uid, its
  own entry point kept or not), the project and chosen folders mounted at
  their own paths, every build step and run through `docker exec`; the
  kits' compilers, CMake and Qt detected in the image; clangd run there.
- **VS Code's Dev Containers**: `.devcontainer/devcontainer.json` (an
  `image`, or `build.dockerfile`; `mounts`, `containerEnv`, `remoteUser`,
  `runArgs`) describes the container; the editor's tools run inside it.

Kode takes Qt Creator's model (the project at its own path, one container
kept, `docker exec` per command) and reads devcontainer.json later (K4).

## 2. How it works

- **A configuration's container**: Kode's vendor map of a configure preset
  (`docs/CMAKE.md`, section 2) gains `container`, inherited as the rest:

  ```json
  "vendor": {
    "rask-project.github.io/Kode/1.0": {
      "container": {
        "type": "docker",
        "image": "registry.example.com/sdk/qt:6.8",
        "platform": "linux/amd64",
        "mounts": ["$env{HOME}/.ccache", "/data/cache:/cache:ro"],
        "options": ["--network=host"]
      }
    }
  }
  ```

  `type` names a build extension's environment (`BuildEnvironment::id()`),
  the rest is that environment's. Shared in CMakePresets.json (the image),
  personal in CMakeUserPresets.json.
- **Same paths**: the project's folder (and a build folder outside it, and
  each `mounts` entry) mounted at its own path, the working folder the
  task's: errors, `compile_commands.json` and CMake's File API name the
  files as Kode sees them; nothing translates paths.
- **One container per project and settings**: named `kode-<hash of what
  makes it>`, labelled with the folder, made by the first command (`docker
  run -d --init`, an idle `/bin/sh` as its entry point; the user's uid and
  gid with `HOME=/tmp` unless `user` says), started again when stopped (a
  Docker restart), kept idle for the next commands; each command a `docker
  exec -i -w <folder>` (`docker exec` never runs the image's entry point:
  its `ENV` is what commands get). The shell `wrap()` gives does it all,
  `docker inspect` first: two commands at once make one container. Tools >
  Remove Docker Containers removes the project's (by the label).
- **The preset's environment** goes in as `--env NAME=value` on each exec
  (a Process' environment reaches this Mac's programs only; so it works on a
  host too).
- **Where**: the `docker` command where the project is (Kode's `Process`):
  this Mac's (Colima, Docker Desktop, OrbStack) for a local folder, the
  host's for an ssh:// one (its login shell's PATH; the user in the
  `docker` group or a rootless Docker). The image is pulled there.
- **Run**: on the "here" device the program runs in the container (a Linux
  program: a console one, or a Qt one with `QT_QPA_PLATFORM=offscreen`).
- **Deploy** to an SSH device: the install rules' files staged in the
  container (`cmake --install` with `DESTDIR` the build's `.kode-deploy`:
  rules may copy the SDK's own files, a library of its sysroot bundled with
  the app, which only the container has), then `before`, the kill, the
  copy (tar through ssh) and `after` from here. A platform's (Android) is
  unchanged.
- **Tests**: ctest, its listing and GoogleTest's in the container.

## 3. SDK 1.19: `BuildEnvironment`

In `Builds.h`, as `Platform`: an extension's environments, the build plugin
reading them, neither seeing the other's types.

```cpp
struct EnvironmentRun {
    QUrl folder;              // the project's (file:// or ssh://)
    QString root;             // its path where it is
    QString build;            // the build folder
    QVariantMap settings;     // the preset's `container`
    QVariantMap environment;  // the preset's environment
};

class BuildEnvironment : public QObject {
    virtual QString id() const = 0;  // "docker"
    // `command` (a program and its arguments) run inside it, as a program
    // and its arguments where the project is; empty: settings refused.
    virtual QStringList wrap(const EnvironmentRun &run, const QStringList &command) const = 0;
};

// BuildExtensions::addEnvironment()/removeEnvironment(), environments(), environment(id):
// on the singleton (the SDK's alone), never a virtual added to BuildExtension, which plugins
// built against an older SDK subclass with the older vtable.
```

The CMake plugin: a configuration whose preset has `container` resolves its
`BuildEnvironment` by `type` (none found: told, nothing runs); every command
of that configuration (configure, build, clean, ctest and its listing,
GoogleTest's, Run on "here", a deploy's staging) goes through `wrap()`; the
rest of a deploy (ssh, tar) runs here.

## 4. Stages

### K1 — The SDK and the CMake plugin ✅

SDK 1.19's `BuildEnvironment`; the vendor map's `container`; the CMake
plugin's commands wrapped, its title, a missing environment told.
`tst_cmake` with a stand-in environment (a `wrap()` that prefixes a
script recording the command).

### K2 — The Docker plugin ✅

`kode-docker` from `kode-plugin-template`: `DockerSupport` (a
`BuildExtension`) and `DockerEnvironment` (the script `wrap()` gives:
the container made or started, then `docker exec`); New Docker
Configuration… (the images `docker image ls` lists, or typed; the
platform; the build folder and type; the C++ compilers, Qts — a
`lib/cmake/Qt6` with its version —, CMake and Ninja found by running the
image once; a toolchain file) writing the preset through `BuildProject`;
Tools > Remove Docker Containers; the setting `command` (`docker`, or
`podman`). `tst_docker` with a stand-in `docker` script, and against the
real one when it runs.

### K2b — Around the container ✅

A preset's `dockerfile` (and `context`) in place of `image`: built by the
script when its tag (`kode-image-<path hash>:<cksum>`) is missing, its
output on stderr, the container of an older image replaced. The
Containers page (bottom panel: `docker ps -a` by the folder's label; a
terminal, Start/Stop, Remove, Remove All; Docker not answering told) and
Tools > Open Terminal in Container (a script through the login shell, or
ssh to the folder's host, run by the Konsoll plugin's `konsoll.run`
through `Workspace.runCommand()`, else in Terminal). hadolint for
Dockerfiles, a manifest `linters` entry (its GNU output turned into a
compiler's by sed). The CMake plugin reads the presets again when they
change (`FileWatch`).

### K3 — The editor's tools in the container ✅ (language servers)

`Workspace.setToolCommand(folder, prefix)` (SDK 1.19, `Host::setToolCommand()`
with a default): the CMake plugin gives the chosen configuration's `wrap()`
with no command (empty without a container), with the build folder and again
when an environment comes or goes. `LanguageServers` looks each server's
program up in it once (`command -v`, by name: the server chosen as here, its
path there), runs it through it (`LanguageServer`'s `launcher`, the server's
stderr dropped there: the Docker plugin joins it to stdout), else here; the
documents waiting for the lookup are bound when it answers. The image brings
the tools (clangd, qmlls on its PATH); the plugin brings none. A file the
server names outside the mounts (the SDK's headers under `/opt`) does not
open from here yet. Not yet: the linters (clang-tidy, qmllint) and the
formatters, and an ssh:// folder's servers in its host's container.

clangd (and qmlls, the linters, the formatters) for a folder built in a
container run in it: SDK `Workspace.setToolCommand(folder, prefix)`, read
by Kode's `LanguageServers`, `Formatters` and `Linters` when they start a
program for a document under that folder (found there with `command -v`,
not on this Mac's PATH); the CMake plugin sets it with the build folder
(`Workspace.setBuildFolder()`).

### K4 — Dev Containers

`.devcontainer/devcontainer.json` as a configuration: `image`, or
`build.dockerfile` (built with `docker build`, the image named by the
file's hash), `mounts`, `containerEnv`, `runArgs`, `remoteUser`.
