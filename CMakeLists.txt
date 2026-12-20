cmake_minimum_required(VERSION 3.21.1)

# Qt's tools that run while configuring (qmlimportscanner, qtpaths…) print
# "Detected locale "C" … which is not UTF-8" when CMake starts without a
# locale, as IDEs and `env -i` do. They read LC_ALL, LC_CTYPE, then LANG:
# give them a UTF-8 one. Builds started the same way still warn
# (Ninja runs the tools with the IDE's environment).
foreach(locale_variable LC_ALL LC_CTYPE LANG)
    if(NOT "$ENV{${locale_variable}}" STREQUAL "")
        set(kode_locale "$ENV{${locale_variable}}")
        break()
    endif()
endforeach()
if(NOT kode_locale MATCHES "[Uu][Tt][Ff]-?8")
    set(ENV{LC_ALL} "en_US.UTF-8")
endif()
unset(kode_locale)

set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "macOS target architecture")
set(CMAKE_OSX_DEPLOYMENT_TARGET "14.4" CACHE STRING "Minimum supported macOS version")

project(Kode VERSION 1.5.0 LANGUAGES C CXX OBJCXX)

execute_process(
    COMMAND git rev-parse --short=7 HEAD
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE KODE_GIT_COMMIT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(NOT KODE_GIT_COMMIT)
    set(KODE_GIT_COMMIT "unknown")
endif()

execute_process(
    COMMAND git describe --tags --abbrev=0
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE KODE_DISPLAY_VERSION
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(KODE_DISPLAY_VERSION)
    string(REGEX REPLACE "^v" "" KODE_DISPLAY_VERSION "${KODE_DISPLAY_VERSION}")
else()
    set(KODE_DISPLAY_VERSION ${PROJECT_VERSION})
endif()

# CFBundleVersion: the tag's version plus a fourth number that orders its
# pre-releases before it (0.2.0-alpha.2 -> 0.2.0.2, -beta.2 -> 0.2.0.102,
# -rc.2 -> 0.2.0.502, 0.2.0 -> 0.2.0.1000).
set(KODE_BUNDLE_VERSION "${PROJECT_VERSION}.1000")
if(KODE_DISPLAY_VERSION MATCHES "^([0-9]+\\.[0-9]+\\.[0-9]+)(-(alpha|beta|rc)\\.([0-9]+))?$")
    set(release_base "${CMAKE_MATCH_1}")
    set(prerelease_kind "${CMAKE_MATCH_3}")
    set(prerelease_number "${CMAKE_MATCH_4}")
    if(prerelease_kind STREQUAL "alpha")
        set(release_build "${prerelease_number}")
    elseif(prerelease_kind STREQUAL "beta")
        math(EXPR release_build "100 + ${prerelease_number}")
    elseif(prerelease_kind STREQUAL "rc")
        math(EXPR release_build "500 + ${prerelease_number}")
    else()
        set(release_build 1000)
    endif()
    set(KODE_BUNDLE_VERSION "${release_base}.${release_build}")
endif()

if(APPLE AND CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(CMAKE_INSTALL_PREFIX "${CMAKE_BINARY_DIR}/dist" CACHE PATH
        "Directory for the installed macOS application bundle" FORCE)
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.12 REQUIRED COMPONENTS Network Quick QuickControls2 QuickDialogs2 Svg)
include(cmake/KSyntaxHighlighting.cmake)

qt_standard_project_setup(REQUIRES 6.12)

include(cmake/AppIcons.cmake)

# The shared Rask modules (git submodule): native window, dialogs, appearance.
set(RASK_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(RASK_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(external/rask)

# The plugins' SDK (docs/PLUGINS.md): libKodeSdk and Kode.Sdk, embedded in Kode.app.
add_subdirectory(sdk)

# kode-remote (the agent) and kode-askpass, both bundled in Kode.app.
add_subdirectory(remote)

# Monocypher's Ed25519 (git submodule): the plugins' index's signature.
set(monocypher_dir ${CMAKE_CURRENT_SOURCE_DIR}/external/monocypher/src)
add_library(monocypher STATIC ${monocypher_dir}/monocypher.c ${monocypher_dir}/optional/monocypher-ed25519.c)
target_include_directories(monocypher SYSTEM PUBLIC ${monocypher_dir} ${monocypher_dir}/optional)

qt_add_executable(kode
    main.cpp
    bin/kode
    ${KODE_APP_ICON_FILES}
)

# The `kode` command (Settings ▸ Files links it into /usr/local/bin).
set_source_files_properties(bin/kode PROPERTIES MACOSX_PACKAGE_LOCATION Resources/bin)

qt_add_qml_module(kode
    URI Kode
    VERSION 1.0
    # For qmllint and qmlcachegen: where rask's modules are built.
    IMPORT_PATH "${CMAKE_CURRENT_BINARY_DIR}/external/rask/qml" "${CMAKE_CURRENT_BINARY_DIR}/sdk/qml"
    DEPENDENCIES Kode.Sdk
    QML_FILES
        ConnectToServer.qml
        ApplyFixes.qml
        Panel.qml
        PanelEdge.qml
        WindowStatusBar.qml
        DiagnosticTip.qml
        LabelTip.qml
        DividerHandle.qml
        DocumentSwitcher.qml
        FindFile.qml
        EditorPane.qml
        DiffView.qml
        MergeView.qml
        TitleBarDrag.qml
        EditorWindow.qml
        GoToLine.qml
        Main.qml
        PaneLayout.qml
        PageMenuItem.qml
        PluginMenuItem.qml
        SettingsWindow.qml
        Sidebar.qml
        SearchPage.qml
        StartPage.qml
        StatusBar.qml
        TextEditor.qml
    SOURCES
        src/Document.h
        src/Document.cpp
        src/DocumentHistory.h
        src/DocumentHistory.cpp
        src/WindowDocuments.h
        src/WindowDocuments.cpp
        src/FileDecorations.h
        src/FileDecorations.cpp
        src/FileIcons.h
        src/FileIcons.cpp
        src/FileKinds.h
        src/FileKinds.cpp
        src/FileOperations.h
        src/FileOperations.cpp
        src/FileSearch.h
        src/FileSearch.cpp
        src/ProjectSearch.h
        src/ProjectSearch.cpp
        src/QmlLinks.h
        src/QmlLinks.cpp
        src/FileTree.h
        src/FileTree.cpp
        src/FileTypes.h
        src/FileTypes.mm
        src/TypeIcons.h
        src/TypeIcons.mm
        src/FontFamilies.h
        src/FontFamilies.mm
        src/Comparison.h
        src/Comparison.cpp
        src/Merge.h
        src/Merge.cpp
        src/plugins/FolderPlaces.h
        src/plugins/FolderPlaces.cpp
        src/plugins/Manifest.h
        src/plugins/Manifest.cpp
        src/plugins/PluginArchive.h
        src/plugins/PluginArchive.cpp
        src/plugins/PluginIndex.h
        src/plugins/PluginIndex.cpp
        src/plugins/PluginProcess.h
        src/plugins/PluginProcess.cpp
        src/plugins/PluginHost.h
        src/plugins/PluginHost.cpp
        src/plugins/Plugins.h
        src/plugins/Plugins.cpp
        src/plugins/PluginViews.h
        src/plugins/PluginViews.cpp
        src/Preferences.h
        src/Preferences.cpp
        src/Session.h
        src/Session.cpp
        src/HeldModifiers.h
        src/HeldModifiers.cpp
        src/Syntaxes.h
        src/Syntaxes.cpp
        src/OpenDocuments.h
        src/OpenDocuments.cpp
        src/Splits.h
        src/Splits.cpp
        src/TextCodec.h
        src/TextCodec.cpp
        src/editor/EditorAccessible.h
        src/editor/EditorAccessible.cpp
        src/editor/Commenting.h
        src/editor/Commenting.cpp
        src/editor/EditorView.h
        src/editor/EditorView.cpp
        src/editor/Decorations.h
        src/editor/Decorations.cpp
        src/editor/Folding.h
        src/editor/Folding.cpp
        src/editor/Indentation.h
        src/editor/Indentation.cpp
        src/editor/LinePresenter.h
        src/editor/InlineSuggester.h
        src/editor/Matching.h
        src/editor/Matching.cpp
        src/editor/Minimap.h
        src/editor/Minimap.cpp
        src/format/Formatter.h
        src/format/Formatter.cpp
        src/format/Formatters.h
        src/format/Formatters.cpp
        src/format/TextDiff.h
        src/format/TextDiff.cpp
        src/lint/LintOutput.h
        src/lint/LintProject.cpp
        src/lint/LintProject.h
        src/lint/LintOutput.cpp
        src/lint/Linters.h
        src/lint/Linters.cpp
        src/lint/LintersHost.cpp
       
        src/lsp/Completion.h
        src/lsp/Completion.cpp
        src/lsp/Fixes.h
        src/lsp/Fixes.cpp
        src/lsp/LanguageServer.h
        src/lsp/LanguageServer.cpp
        src/lsp/LanguageServers.h
        src/lsp/HostInstall.h
        src/lsp/HostInstall.cpp
        src/lsp/LanguageServers.cpp
        src/lsp/Protocol.h
        src/lsp/Protocol.cpp
        src/lsp/SemanticTokens.h
        src/lsp/SemanticTokens.cpp
        remote/protocol/Frame.h
        remote/protocol/Frame.cpp
        remote/protocol/Methods.h
        src/remote/Connection.h
        src/remote/Connection.cpp
        src/remote/Files.h
        src/remote/Files.cpp
        src/remote/Host.h
        src/remote/Host.cpp
        src/remote/Hosts.h
        src/remote/Hosts.cpp
        src/remote/RemoteFolder.h
        src/remote/RemoteFolder.cpp
        src/remote/SshKey.h
        src/remote/SshKey.cpp
        src/remote/RemoteProcess.h
        src/remote/RemoteProcess.cpp
        src/remote/RemoteTree.h
        src/remote/RemoteTree.cpp
        src/remote/Ssh.h
        src/remote/Ssh.cpp
        src/editor/SemanticStyle.h
        src/editor/SyntaxHighlighter.h
        src/editor/SyntaxHighlighter.cpp
        src/editor/TextBuffer.h
        src/editor/TextBuffer.cpp
        src/editor/TextDocument.h
        src/editor/TextDocument.cpp
        src/editor/WrapIndex.h
        src/editor/WrapIndex.cpp
        src/editor/TextSearch.h
        src/editor/TextSearch.cpp
    RESOURCES
        assets/settings/appearance.svg
        assets/settings/editor.svg
        assets/settings/files.svg
        assets/settings/formatters.svg
        assets/settings/linters.svg
        assets/settings/plugins.svg
        assets/settings/languageservers.svg
        assets/settings/remote.svg
        assets/settings/updates.svg
)

# Kode's highlighting themes (generated by tools/make-syntax-themes.py),
# where SyntaxHighlighter's repository looks for them.
qt_add_resources(kode syntax_themes
    PREFIX "/kode/syntax"
    BASE assets
    FILES
        assets/themes/kode-dark.theme
        assets/themes/kode-light.theme
)

# The generated QML type registrations include the headers by their bare name.
target_include_directories(kode PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/src/editor ${CMAKE_CURRENT_SOURCE_DIR}/src/format ${CMAKE_CURRENT_SOURCE_DIR}/src/lint ${CMAKE_CURRENT_SOURCE_DIR}/src/lsp ${CMAKE_CURRENT_SOURCE_DIR}/src/plugins ${CMAKE_CURRENT_SOURCE_DIR}/src/remote)

# No exceptions (AGENTS.md), as Qt itself: errors are returned, running out of memory ends the app.
target_compile_options(kode PRIVATE -fno-exceptions)

# Flag padded class layouts in Debug (the member ordering rule in AGENTS.md),
# on our sources only: Qt's generated code and rask's trip it.
set_property(SOURCE
    main.cpp
    # The documents and the files around them.
    src/Comparison.cpp
    src/Merge.cpp
    src/Document.cpp
    src/DocumentHistory.cpp
    src/WindowDocuments.cpp
    src/FileDecorations.cpp
    src/FileIcons.cpp
    src/FileKinds.cpp
    src/FileOperations.cpp
    src/FileSearch.cpp
    src/ProjectSearch.cpp
    src/QmlLinks.cpp
    src/FileTree.cpp
    src/Preferences.cpp
    src/Session.cpp
    src/Syntaxes.cpp
    src/OpenDocuments.cpp
    src/Splits.cpp
    src/TextCodec.cpp
    # The plugins' host.
    src/plugins/FolderPlaces.cpp
    src/plugins/Manifest.cpp
    src/plugins/PluginArchive.cpp
    src/plugins/PluginIndex.cpp
    src/plugins/PluginProcess.cpp
    src/plugins/PluginHost.cpp
    src/plugins/Plugins.cpp
    src/plugins/PluginViews.cpp
    # The editing surface.
    src/editor/TextBuffer.cpp
    src/editor/TextDocument.cpp
    src/editor/EditorView.cpp
    src/editor/Commenting.cpp
    src/editor/Folding.cpp
    src/editor/Decorations.cpp
    src/editor/EditorAccessible.cpp
    src/editor/SyntaxHighlighter.cpp
    src/editor/Matching.cpp
    src/editor/Minimap.cpp
    src/editor/TextSearch.cpp
    src/editor/Indentation.cpp
    src/editor/WrapIndex.cpp
    # Formatting and linting.
    src/format/Formatter.cpp
    src/format/Formatters.cpp
    src/format/TextDiff.cpp
    src/lint/LintOutput.cpp
    src/lint/LintProject.cpp
    src/lint/Linters.cpp
    src/lint/LintersHost.cpp
    # The language servers.
    src/lsp/Completion.cpp
    src/lsp/Fixes.cpp
    src/lsp/LanguageServer.cpp
    src/lsp/LanguageServers.cpp
    src/lsp/HostInstall.cpp
    src/lsp/Protocol.cpp
    src/lsp/SemanticTokens.cpp
    # Kode's side of remote folders.
    remote/protocol/Frame.cpp
    src/remote/Connection.cpp
    src/remote/Files.cpp
    src/remote/Host.cpp
    src/remote/Hosts.cpp
    src/remote/RemoteFolder.cpp
    src/remote/RemoteProcess.cpp
    src/remote/RemoteTree.cpp
    src/remote/Ssh.cpp
    src/remote/SshKey.cpp
    APPEND PROPERTY COMPILE_OPTIONS $<$<CONFIG:Debug>:-Wpadded>)

# Debug builds get a bundle id of their own, so they don't share macOS
# permissions and Launch Services entries with the installed app.
set(KODE_BUNDLE_ID com.github.rask-project.kode)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    string(APPEND KODE_BUNDLE_ID ".debug")
endif()

# Updates (Sparkle, Rask.Updater). The appcast lists every release; the
# release workflow adds each tag to it (tools/update-appcast.py). Debug
# builds do not update themselves: without a feed URL the updater stays off.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(default_feed_url "")
else()
    set(default_feed_url "https://raw.githubusercontent.com/rask-project/kode/appcast/appcast.xml")
endif()
set(KODE_UPDATE_FEED_URL "${default_feed_url}" CACHE STRING
    "Sparkle appcast URL (empty turns the updater off)")
# The EdDSA public key matching the private key the release workflow signs
# updates with (Sparkle's generate_keys, the SPARKLE_ED_PRIVATE_KEY secret);
# the rask-project apps share it.
set(KODE_UPDATE_PUBLIC_KEY "hb9+LAm6J+NKJX6j3LRQL/G4iV4h1/eJOwS/lYJPDto=" CACHE STRING
    "Sparkle EdDSA public key (empty turns the updater off)")
rask_sparkle_plist_keys(KODE_SPARKLE_PLIST_KEYS FEED_URL "${KODE_UPDATE_FEED_URL}" PUBLIC_KEY "${KODE_UPDATE_PUBLIC_KEY}")

# What the bundle offers the Finder: the document types (Open With, Make
# Default) and "Open in Kode" (cmake/FinderKeys.plist.in). Launch Services
# lists every copy of an app it has seen, so Debug builds leave them out: a
# development build next to the installed app would duplicate them.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(default_finder_integration OFF)
else()
    set(default_finder_integration ON)
endif()
set(KODE_FINDER_INTEGRATION ${default_finder_integration} CACHE BOOL
    "Declare the document types and the Finder Service in the bundle")
set(KODE_FINDER_PLIST_KEYS "")
if(KODE_FINDER_INTEGRATION)
    file(READ cmake/FinderKeys.plist.in KODE_FINDER_PLIST_KEYS)
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS cmake/FinderKeys.plist.in)

set_target_properties(kode PROPERTIES
    OUTPUT_NAME "Kode"
    MACOSX_BUNDLE_BUNDLE_NAME "Kode"
    MACOSX_BUNDLE_GUI_IDENTIFIER ${KODE_BUNDLE_ID}
    MACOSX_BUNDLE_BUNDLE_VERSION ${KODE_BUNDLE_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${KODE_DISPLAY_VERSION}
    MACOSX_BUNDLE_COPYRIGHT "Copyright (c) 2026 Rask Project"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in"
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

# The plugins' index (docs/PLUGINS.md, "The registry"): rask-project/kode-plugins'
# Pages, signed by its workflow with the key whose public half is here.
set(KODE_PLUGINS_INDEX_URL "https://rask-project.github.io/kode-plugins/index.json" CACHE STRING
    "The plugins' index (empty: none, only Install from File…)")
set(KODE_PLUGINS_PUBLIC_KEY "milKroIxpnWRhPS21iwZnpSlSskvsNkMFc8p2TYiqFA=" CACHE STRING
    "The Ed25519 public key the plugins' index is signed for (base64)")

target_compile_definitions(kode PRIVATE
    KODE_VERSION="${KODE_DISPLAY_VERSION}"
    KODE_GIT_COMMIT="${KODE_GIT_COMMIT}"
    KODE_PLUGINS_INDEX_URL="${KODE_PLUGINS_INDEX_URL}"
    KODE_PLUGINS_PUBLIC_KEY="${KODE_PLUGINS_PUBLIC_KEY}"
)

target_link_libraries(kode
    PRIVATE
        Qt6::Network
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::QuickDialogs2
        # The SVG image plugin, for the Settings icons: deployed with it.
        Qt6::Svg
        KF6::SyntaxHighlighting
        KodeSdk::Sdk
        monocypher
        Rask::Application
        Rask::Controls
        Rask::Platform
        Rask::Window
        Rask::Dialogs
        Rask::Updater
        "-framework CoreFoundation"
        "-framework Foundation"
        "-framework UniformTypeIdentifiers"
        "-framework CoreText"
        "-framework AppKit"
)
set_source_files_properties(src/FileTypes.mm src/TypeIcons.mm src/FontFamilies.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)

# Before the bundle is signed below: its signature covers the libraries.
rask_embed_libraries(kode LIBRARIES KF6::SyntaxHighlighting KodeSdk::Sdk Rask::Application Rask::Controls Rask::Platform Rask::Window Rask::Dialogs Rask::Updater)

install(TARGETS kode
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# The agents Kode installs on hosts, by <os>-<arch>: this Mac's, built here,
# and those KODE_REMOTE_AGENTS_DIR holds (the Linux ones, built by CI:
# .github/workflows; laid out as linux-x86_64/kode-remote…). And the askpass
# helper ssh runs, beside the app's executable.
set(KODE_REMOTE_AGENTS_DIR "" CACHE PATH "Folder of prebuilt kode-remote agents (<os>-<arch>/kode-remote)")
add_dependencies(kode kode-remote kode-askpass)
add_custom_command(TARGET kode POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:kode-askpass>" "$<TARGET_BUNDLE_CONTENT_DIR:kode>/MacOS/kode-askpass"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:kode>/Resources/remote/darwin-arm64"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:kode-remote>" "$<TARGET_BUNDLE_CONTENT_DIR:kode>/Resources/remote/darwin-arm64/kode-remote"
    COMMENT "Bundling kode-remote and kode-askpass"
    VERBATIM
)
if(KODE_REMOTE_AGENTS_DIR)
    add_custom_command(TARGET kode POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${KODE_REMOTE_AGENTS_DIR}" "$<TARGET_BUNDLE_CONTENT_DIR:kode>/Resources/remote"
        COMMENT "Bundling the agents in ${KODE_REMOTE_AGENTS_DIR}"
        VERBATIM
    )
endif()

if(APPLE)
    # The linker signs the executable alone, leaving Info.plist unbound;
    # sign the build tree's bundle ad hoc.
    add_custom_command(TARGET kode POST_BUILD
        COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:kode>"
        COMMENT "Signing Kode.app ad hoc"
        VERBATIM
    )

    # A Developer ID for a notarizable release (docs/RELEASE.md); empty: ad hoc.
    set(KODE_CODESIGN_IDENTITY "" CACHE STRING "Developer ID Application identity for the installed bundle")
    set(deploy_tool_options_arg)
    if(KODE_CODESIGN_IDENTITY)
        qt_policy(SET QTP0007 NEW)
        list(APPEND deploy_tool_options_arg "-sign-for-notarization=${KODE_CODESIGN_IDENTITY}")
    endif()

    # The self-contained bundle (Qt, its plugins and QML modules) in
    # ${CMAKE_INSTALL_PREFIX}: `cmake --build … --target package-macos`.
    qt_generate_deploy_qml_app_script(
        TARGET kode
        OUTPUT_SCRIPT deploy_script
        DEPLOY_TOOL_OPTIONS ${deploy_tool_options_arg}
    )
    install(SCRIPT ${deploy_script})
    install(CODE "
        set(APP_BUNDLE \"\${CMAKE_INSTALL_PREFIX}/Kode.app\")
        set(CODESIGN_IDENTITY \"${KODE_CODESIGN_IDENTITY}\")
        include(\"${CMAKE_CURRENT_SOURCE_DIR}/cmake/PruneBundle.cmake\")
    ")

    add_custom_target(package-macos
        COMMAND ${CMAKE_COMMAND} --install ${CMAKE_BINARY_DIR} --config $<CONFIG>
        DEPENDS kode
        COMMENT "Deploying the self-contained Kode bundle to ${CMAKE_INSTALL_PREFIX}"
        VERBATIM
    )
endif()

# The sources the tests' and the benchmark's targets share, as one static
# library: each compiles once for them instead of once per target (TextBuffer
# alone was compiled 21 times). One library and not several: the groups reach
# into each other in cycles — the core owns the formatters, the linters and the
# language servers, which reach back into the documents — and a static library
# resolves its own members to a fixed point whatever the order, while separate
# ones would depend on the link order. The app keeps compiling its own copy:
# its QML module's registration scans those very sources, so it cannot link
# them. Built only when something links it.
add_library(kode_shared STATIC EXCLUDE_FROM_ALL
    # The editing surface.
    src/editor/Commenting.h
    src/editor/Commenting.cpp
    src/editor/Decorations.h
    src/editor/Decorations.cpp
    src/editor/EditorAccessible.h
    src/editor/EditorAccessible.cpp
    src/editor/EditorView.h
    src/editor/EditorView.cpp
    src/editor/Folding.h
    src/editor/Folding.cpp
    src/editor/Indentation.h
    src/editor/Indentation.cpp
    src/editor/InlineSuggester.h
    src/editor/LinePresenter.h
    src/editor/Matching.h
    src/editor/Matching.cpp
    src/editor/Minimap.h
    src/editor/Minimap.cpp
    src/editor/SemanticStyle.h
    src/editor/SyntaxHighlighter.h
    src/editor/SyntaxHighlighter.cpp
    src/editor/TextBuffer.h
    src/editor/TextBuffer.cpp
    src/editor/TextDocument.h
    src/editor/TextDocument.cpp
    src/editor/TextSearch.h
    src/editor/TextSearch.cpp
    src/editor/WrapIndex.h
    src/editor/WrapIndex.cpp
    # Kode's side of remote folders (Document reaches hosts through it).
    remote/protocol/Frame.h
    remote/protocol/Frame.cpp
    remote/protocol/Methods.h
    src/remote/Connection.h
    src/remote/Connection.cpp
    src/remote/Files.h
    src/remote/Files.cpp
    src/remote/Host.h
    src/remote/Host.cpp
    src/remote/Hosts.h
    src/remote/Hosts.cpp
    src/remote/RemoteFolder.h
    src/remote/RemoteFolder.cpp
    src/remote/RemoteProcess.h
    src/remote/RemoteProcess.cpp
    src/remote/RemoteTree.h
    src/remote/RemoteTree.cpp
    src/remote/Ssh.h
    src/remote/Ssh.cpp
    # Formatting, linting and the language servers.
    src/format/Formatter.h
    src/format/Formatter.cpp
    src/format/Formatters.h
    src/format/Formatters.cpp
    src/format/TextDiff.h
    src/format/TextDiff.cpp
    src/lint/LintOutput.h
    src/lint/LintOutput.cpp
    src/lint/LintProject.h
    src/lint/LintProject.cpp
    src/lint/Linters.h
    src/lint/Linters.cpp
    src/lint/LintersHost.cpp
    src/lsp/Completion.h
    src/lsp/Completion.cpp
    src/lsp/Fixes.h
    src/lsp/Fixes.cpp
    src/lsp/HostInstall.h
    src/lsp/HostInstall.cpp
    src/lsp/LanguageServer.h
    src/lsp/LanguageServer.cpp
    src/lsp/LanguageServers.h
    src/lsp/LanguageServers.cpp
    src/lsp/Protocol.h
    src/lsp/Protocol.cpp
    src/lsp/SemanticTokens.h
    src/lsp/SemanticTokens.cpp
    # The documents and the files around them.
    src/Comparison.h
    src/Comparison.cpp
    src/Document.h
    src/Document.cpp
    src/FileDecorations.h
    src/FileDecorations.cpp
    src/FileKinds.h
    src/FileKinds.cpp
    src/FileOperations.h
    src/FileOperations.cpp
    src/FileSearch.h
    src/FileSearch.cpp
    src/FileTree.h
    src/FileTree.cpp
    src/FileTypes.h
    src/FileTypes.mm
    src/Merge.h
    src/Merge.cpp
    src/OpenDocuments.h
    src/OpenDocuments.cpp
    src/QmlLinks.h
    src/QmlLinks.cpp
    src/TextCodec.h
    src/TextCodec.cpp
    # The plugins' host.
    src/plugins/FolderPlaces.h
    src/plugins/FolderPlaces.cpp
    src/plugins/Manifest.h
    src/plugins/Manifest.cpp
    src/plugins/PluginArchive.h
    src/plugins/PluginArchive.cpp
    src/plugins/PluginHost.h
    src/plugins/PluginHost.cpp
    src/plugins/PluginIndex.h
    src/plugins/PluginIndex.cpp
    src/plugins/PluginProcess.h
    src/plugins/PluginProcess.cpp
    src/plugins/PluginViews.h
    src/plugins/PluginViews.cpp
    src/plugins/Plugins.h
    src/plugins/Plugins.cpp
)
set_target_properties(kode_shared PROPERTIES AUTOMOC ON)
target_include_directories(kode_shared PUBLIC
    src
    src/editor
    src/format
    src/lint
    src/lsp
    src/plugins
    src/remote
    remote/protocol
    sdk/src)
target_link_libraries(kode_shared PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::Qml
    Qt6::Quick
    KF6::SyntaxHighlighting
    KodeSdk::Sdk
    monocypher
    "-framework CoreFoundation"
    "-framework Foundation"
    "-framework UniformTypeIdentifiers")
# Hosts.cpp and Connection.cpp read the version.
target_compile_definitions(kode_shared PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")

option(KODE_BUILD_TOOLS "Build the Kode tools (editor benchmark)" ${PROJECT_IS_TOP_LEVEL})
if(KODE_BUILD_TOOLS)
    add_subdirectory(tools/editor-bench)
endif()

option(KODE_BUILD_TESTS "Build the Kode tests" ${PROJECT_IS_TOP_LEVEL})
if(KODE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
