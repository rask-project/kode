find_package(Qt6 REQUIRED COMPONENTS Network Qml Test)

# The SDK's plain values (Kode/Sdk/LineLook.h), which the editor reads.
include_directories(${PROJECT_SOURCE_DIR}/sdk/src)

# The sources under test are compiled into each test: the app is an
# executable, not a library.
set(editor_sources
    ../src/editor/Commenting.h
    ../src/editor/Commenting.cpp
    ../src/editor/EditorAccessible.h
    ../src/editor/EditorAccessible.cpp
    ../src/editor/EditorView.h
    ../src/editor/EditorView.cpp
    ../src/editor/Decorations.h
    ../src/editor/Decorations.cpp
    ../src/editor/Folding.h
    ../src/editor/Folding.cpp
    ../src/editor/Indentation.h
    ../src/editor/Indentation.cpp
    ../src/editor/LinePresenter.h
    ../src/editor/InlineSuggester.h
    ../src/editor/Matching.h
    ../src/editor/Matching.cpp
    ../src/editor/Minimap.h
    ../src/editor/Minimap.cpp
    ../src/editor/SyntaxHighlighter.h
    ../src/editor/SyntaxHighlighter.cpp
    ../src/editor/TextBuffer.h
    ../src/editor/TextBuffer.cpp
    ../src/editor/TextDocument.h
    ../src/editor/TextDocument.cpp
    ../src/editor/TextSearch.h
    ../src/editor/TextSearch.cpp
    ../src/editor/WrapIndex.h
    ../src/editor/WrapIndex.cpp
)

# Kode's side of remote folders (Document reaches hosts through it).
set(remote_sources
    ../remote/protocol/Frame.h
    ../remote/protocol/Frame.cpp
    ../remote/protocol/Methods.h
    ../src/remote/Connection.h
    ../src/remote/Connection.cpp
    ../src/remote/Files.h
    ../src/remote/Files.cpp
    ../src/remote/Host.h
    ../src/remote/Host.cpp
    ../src/remote/Hosts.h
    ../src/remote/Hosts.cpp
    ../src/remote/RemoteFolder.h
    ../src/remote/RemoteFolder.cpp
    ../src/remote/RemoteProcess.h
    ../src/remote/RemoteProcess.cpp
    ../src/remote/RemoteTree.h
    ../src/remote/RemoteTree.cpp
    ../src/remote/Ssh.h
    ../src/remote/Ssh.cpp
)

set(format_sources
    ../src/format/Formatter.h
    ../src/format/Formatter.cpp
    ../src/format/Formatters.h
    ../src/format/Formatters.cpp
    ../src/format/TextDiff.h
    ../src/format/TextDiff.cpp
)

set(lint_sources
    ../src/lint/LintOutput.h
    ../src/lint/LintOutput.cpp
    ../src/lint/LintProject.h
    ../src/lint/LintProject.cpp
    ../src/lint/Linters.h
    ../src/lint/Linters.cpp
    ../src/lint/LintersHost.cpp
)

set(lsp_sources
    ${lint_sources}
    ../src/lsp/Fixes.h
    ../src/lsp/Fixes.cpp
    ../src/lsp/LanguageServer.h
    ../src/lsp/LanguageServer.cpp
    ../src/lsp/LanguageServers.h
    ../src/lsp/HostInstall.h
    ../src/lsp/HostInstall.cpp
    ../src/lsp/LanguageServers.cpp
    ../src/lsp/Protocol.h
    ../src/lsp/Protocol.cpp
    ../src/lsp/SemanticTokens.h
    ../src/lsp/SemanticTokens.cpp
)

qt_add_executable(tst_document
    tst_document.h
    tst_document.cpp
    ../src/Document.h
    ../src/Document.cpp
    ../src/Comparison.cpp
    ../src/Merge.cpp
    ../src/format/TextDiff.cpp
    ../src/TextCodec.h
    ../src/TextCodec.cpp
    ${editor_sources}
    ${remote_sources}
)
target_include_directories(tst_document PRIVATE ../src ../src/editor)
target_link_libraries(tst_document PRIVATE Qt6::Network Qt6::Quick Qt6::Test KF6::SyntaxHighlighting "-framework CoreFoundation")
target_compile_definitions(tst_document PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
add_test(NAME tst_document COMMAND tst_document)
set_tests_properties(tst_document PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_textbuffer
    tst_textbuffer.h
    tst_textbuffer.cpp
    ../src/editor/TextBuffer.h
    ../src/editor/TextBuffer.cpp
)
target_include_directories(tst_textbuffer PRIVATE ../src/editor)
target_link_libraries(tst_textbuffer PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_textbuffer COMMAND tst_textbuffer)

qt_add_executable(tst_editorview
    tst_editorview.h
    tst_editorview.cpp
    ${editor_sources}
)
target_include_directories(tst_editorview PRIVATE ../src/editor)
target_link_libraries(tst_editorview PRIVATE Qt6::Quick Qt6::Test KF6::SyntaxHighlighting)
add_test(NAME tst_editorview COMMAND tst_editorview)
set_tests_properties(tst_editorview PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_syntaxhighlighter
    tst_syntaxhighlighter.h
    tst_syntaxhighlighter.cpp
    ../src/editor/SyntaxHighlighter.h
    ../src/editor/SyntaxHighlighter.cpp
    ../src/editor/TextBuffer.h
    ../src/editor/TextBuffer.cpp
)
target_include_directories(tst_syntaxhighlighter PRIVATE ../src/editor)
qt_add_resources(tst_syntaxhighlighter syntax_themes
    PREFIX "/kode/syntax"
    BASE ../assets
    FILES
        ../assets/themes/kode-dark.theme
        ../assets/themes/kode-light.theme
)
target_link_libraries(tst_syntaxhighlighter PRIVATE Qt6::Gui Qt6::Test KF6::SyntaxHighlighting)
add_test(NAME tst_syntaxhighlighter COMMAND tst_syntaxhighlighter)
set_tests_properties(tst_syntaxhighlighter PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_matching
    tst_matching.h
    tst_matching.cpp
    ../src/editor/Matching.h
    ../src/editor/Matching.cpp
    ../src/editor/TextBuffer.h
    ../src/editor/TextBuffer.cpp
)
target_include_directories(tst_matching PRIVATE ../src/editor)
target_link_libraries(tst_matching PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_matching COMMAND tst_matching)

qt_add_executable(tst_textsearch
    tst_textsearch.h
    tst_textsearch.cpp
    ../src/editor/TextBuffer.h
    ../src/editor/TextBuffer.cpp
    ../src/editor/TextSearch.h
    ../src/editor/TextSearch.cpp
)
target_include_directories(tst_textsearch PRIVATE ../src/editor)
target_link_libraries(tst_textsearch PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_textsearch COMMAND tst_textsearch)

qt_add_executable(tst_indentation
    tst_indentation.h
    tst_indentation.cpp
    ../src/editor/Indentation.h
    ../src/editor/Indentation.cpp
    ../src/editor/TextBuffer.h
    ../src/editor/TextBuffer.cpp
)
target_include_directories(tst_indentation PRIVATE ../src/editor)
target_link_libraries(tst_indentation PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_indentation COMMAND tst_indentation)

qt_add_executable(tst_wrapindex
    tst_wrapindex.h
    tst_wrapindex.cpp
    ../src/editor/TextBuffer.h
    ../src/editor/TextBuffer.cpp
    ../src/editor/WrapIndex.h
    ../src/editor/WrapIndex.cpp
)
target_include_directories(tst_wrapindex PRIVATE ../src/editor)
target_link_libraries(tst_wrapindex PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_wrapindex COMMAND tst_wrapindex)

qt_add_executable(tst_preferences
    tst_preferences.h
    tst_preferences.cpp
    ../src/Preferences.h
    ../src/Preferences.cpp
    ../src/FontFamilies.h
    ../src/FontFamilies.mm
    ../src/remote/Ssh.h
    ../src/remote/Ssh.cpp
)
set_source_files_properties(../src/FontFamilies.mm TARGET_DIRECTORY tst_preferences PROPERTIES COMPILE_OPTIONS -fobjc-arc)
target_include_directories(tst_preferences PRIVATE ../src)
target_link_libraries(tst_preferences PRIVATE Qt6::Gui Qt6::Qml Qt6::Test "-framework CoreText" "-framework Foundation")
add_test(NAME tst_preferences COMMAND tst_preferences)
set_tests_properties(tst_preferences PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_splits
    tst_splits.h
    tst_splits.cpp
    ../src/Splits.h
    ../src/Splits.cpp
    ../src/OpenDocuments.h
    ../src/OpenDocuments.cpp
    ../src/FileTypes.h
    ../src/FileTypes.mm
    ../src/DocumentHistory.h
    ../src/DocumentHistory.cpp
    ../src/Document.h
    ../src/Document.cpp
    ../src/Comparison.cpp
    ../src/Merge.cpp
    ../src/TextCodec.h
    ../src/TextCodec.cpp
    ${editor_sources}
    ${format_sources}
    ${lsp_sources}
    ${remote_sources}
)
target_include_directories(tst_splits PRIVATE ../src ../src/editor ../src/format ../src/lint ../src/lsp)
target_link_libraries(tst_splits PRIVATE Qt6::Network Qt6::Quick Qt6::Test KF6::SyntaxHighlighting "-framework CoreFoundation" "-framework Foundation" "-framework UniformTypeIdentifiers")
target_compile_definitions(tst_splits PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
set_source_files_properties(../src/FileTypes.mm TARGET_DIRECTORY tst_splits PROPERTIES COMPILE_OPTIONS -fobjc-arc)
add_test(NAME tst_splits COMMAND tst_splits)
set_tests_properties(tst_splits PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_projectsearch
    tst_projectsearch.h
    tst_projectsearch.cpp
    ../src/ProjectSearch.h
    ../src/ProjectSearch.cpp
    ../src/QmlLinks.h
    ../src/QmlLinks.cpp
    ../src/FileSearch.h
    ../src/FileSearch.cpp
    ../src/FileTree.h
    ../src/FileTree.cpp
    ../src/FileOperations.h
    ../src/FileOperations.cpp
    ../src/FileKinds.h
    ../src/FileKinds.cpp
    ../src/OpenDocuments.h
    ../src/OpenDocuments.cpp
    ../src/FileTypes.h
    ../src/FileTypes.mm
    ../src/Document.h
    ../src/Document.cpp
    ../src/Comparison.cpp
    ../src/Merge.cpp
    ../src/TextCodec.h
    ../src/TextCodec.cpp
    ${editor_sources}
    ${format_sources}
    ${lsp_sources}
    ${remote_sources}
)
target_include_directories(tst_projectsearch PRIVATE ../src ../src/editor ../src/format ../src/lint ../src/lsp)
target_link_libraries(tst_projectsearch PRIVATE Qt6::Network Qt6::Quick Qt6::Test KF6::SyntaxHighlighting "-framework CoreFoundation" "-framework Foundation" "-framework UniformTypeIdentifiers")
target_compile_definitions(tst_projectsearch PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
set_source_files_properties(../src/FileTypes.mm TARGET_DIRECTORY tst_projectsearch PROPERTIES COMPILE_OPTIONS -fobjc-arc)
add_test(NAME tst_projectsearch COMMAND tst_projectsearch)
set_tests_properties(tst_projectsearch PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_folding
    tst_folding.h
    tst_folding.cpp
    ../src/editor/Folding.h
    ../src/editor/Folding.cpp
    ../src/editor/TextBuffer.h
    ../src/editor/TextBuffer.cpp
)
target_include_directories(tst_folding PRIVATE ../src/editor)
target_link_libraries(tst_folding PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_folding COMMAND tst_folding)

qt_add_executable(tst_filetree
    tst_filetree.h
    tst_filetree.cpp
    ../src/FileTree.h
    ../src/FileTree.cpp
    ../src/FileSearch.h
    ../src/FileSearch.cpp
    ../src/FileOperations.h
    ../src/FileOperations.cpp
    ../src/FileKinds.h
    ../src/FileKinds.cpp
    ${remote_sources}
)
target_include_directories(tst_filetree PRIVATE ../src)
target_link_libraries(tst_filetree PRIVATE Qt6::Gui Qt6::Network Qt6::Qml Qt6::Test)
target_compile_definitions(tst_filetree PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
add_test(NAME tst_filetree COMMAND tst_filetree)
set_tests_properties(tst_filetree PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_commenting
    tst_commenting.h
    tst_commenting.cpp
    ../src/editor/Commenting.h
    ../src/editor/Commenting.cpp
    ../src/editor/Indentation.h
    ../src/editor/Indentation.cpp
    ../src/editor/TextBuffer.h
    ../src/editor/TextBuffer.cpp
)
target_include_directories(tst_commenting PRIVATE ../src/editor)
target_link_libraries(tst_commenting PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_commenting COMMAND tst_commenting)

qt_add_executable(tst_lsp
    tst_lsp.h
    tst_lsp.cpp
    ../src/Document.h
    ../src/Document.cpp
    ../src/Comparison.cpp
    ../src/Merge.cpp
    ../src/TextCodec.h
    ../src/TextCodec.cpp
    ${editor_sources}
    ${format_sources}
    ${lsp_sources}
    ${remote_sources}
)
target_include_directories(tst_lsp PRIVATE ../src ../src/editor ../src/format ../src/lint ../src/lsp)
target_link_libraries(tst_lsp PRIVATE Qt6::Network Qt6::Quick Qt6::Test KF6::SyntaxHighlighting "-framework CoreFoundation")
target_compile_definitions(tst_lsp PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
add_test(NAME tst_lsp COMMAND tst_lsp)
set_tests_properties(tst_lsp PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_remote
    tst_remote.h
    tst_remote.cpp
    ../src/plugins/Manifest.h
    ../src/plugins/Manifest.cpp
    ../src/plugins/PluginHost.h
    ../src/plugins/PluginHost.cpp
    ../src/FileDecorations.cpp
    ../src/plugins/PluginArchive.h
    ../src/plugins/PluginArchive.cpp
    ../src/plugins/PluginIndex.h
    ../src/plugins/PluginIndex.cpp
    ../src/plugins/PluginProcess.h
    ../src/plugins/PluginProcess.cpp
    ../src/plugins/Plugins.h
    ../src/plugins/Plugins.cpp
    ../src/plugins/PluginViews.h
    ../src/plugins/PluginViews.cpp
    ../src/OpenDocuments.h
    ../src/OpenDocuments.cpp
    ../src/FileTypes.h
    ../src/FileTypes.mm
    ../src/Document.h
    ../src/Document.cpp
    ../src/Comparison.cpp
    ../src/Merge.cpp
    ../src/FileTree.h
    ../src/FileTree.cpp
    ../src/FileSearch.h
    ../src/FileSearch.cpp
    ../src/FileOperations.h
    ../src/FileOperations.cpp
    ../src/FileKinds.h
    ../src/FileKinds.cpp
    ../src/TextCodec.h
    ../src/TextCodec.cpp
    ${editor_sources}
    ${format_sources}
    ${lsp_sources}
    ${remote_sources}
)
target_include_directories(tst_remote PRIVATE ../src ../src/editor ../src/format ../src/lint ../src/lsp ../src/plugins)
target_link_libraries(tst_remote PRIVATE KodeSdk::Sdk monocypher Qt6::Network Qt6::Quick Qt6::Test KF6::SyntaxHighlighting "-framework CoreFoundation" "-framework Foundation" "-framework UniformTypeIdentifiers")
set_source_files_properties(../src/FileTypes.mm TARGET_DIRECTORY tst_remote PROPERTIES COMPILE_OPTIONS -fobjc-arc)
target_compile_definitions(tst_remote PRIVATE
    KODE_VERSION="${KODE_DISPLAY_VERSION}"
    KODE_REMOTE_AGENT="$<TARGET_FILE:kode-remote>"
    KODE_ASKPASS="$<TARGET_FILE:kode-askpass>"
)
add_dependencies(tst_remote kode-remote kode-askpass)
add_test(NAME tst_remote COMMAND tst_remote)
set_tests_properties(tst_remote PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_format
    tst_format.h
    tst_format.cpp
    ../src/Document.h
    ../src/Document.cpp
    ../src/Comparison.cpp
    ../src/Merge.cpp
    ../src/TextCodec.h
    ../src/TextCodec.cpp
    ${editor_sources}
    ${format_sources}
    ${lsp_sources}
    ${remote_sources}
)
target_include_directories(tst_format PRIVATE ../src ../src/editor ../src/format ../src/lint ../src/lsp)
target_link_libraries(tst_format PRIVATE Qt6::Network Qt6::Quick Qt6::Test KF6::SyntaxHighlighting "-framework CoreFoundation")
target_compile_definitions(tst_format PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
add_test(NAME tst_format COMMAND tst_format)
set_tests_properties(tst_format PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_lint
    tst_lint.h
    tst_lint.cpp
    ../src/Document.h
    ../src/Document.cpp
    ../src/Comparison.cpp
    ../src/Merge.cpp
    ../src/TextCodec.h
    ../src/TextCodec.cpp
    ${editor_sources}
    ${format_sources}
    ${lsp_sources}
    ${remote_sources}
)
target_include_directories(tst_lint PRIVATE ../src ../src/editor ../src/format ../src/lint ../src/lsp)
target_link_libraries(tst_lint PRIVATE Qt6::Network Qt6::Quick Qt6::Test KF6::SyntaxHighlighting "-framework CoreFoundation")
target_compile_definitions(tst_lint PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
add_test(NAME tst_lint COMMAND tst_lint)
set_tests_properties(tst_lint PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_sdk
    tst_sdk.h
    tst_sdk.cpp
    ../src/plugins/Manifest.h
    ../src/plugins/Manifest.cpp
    ../src/plugins/PluginHost.h
    ../src/plugins/PluginHost.cpp
    ../src/FileDecorations.cpp
    ../src/plugins/PluginArchive.h
    ../src/plugins/PluginArchive.cpp
    ../src/plugins/PluginIndex.h
    ../src/plugins/PluginIndex.cpp
    ../src/plugins/PluginProcess.h
    ../src/plugins/PluginProcess.cpp
    ../src/plugins/Plugins.h
    ../src/plugins/Plugins.cpp
    ../src/plugins/PluginViews.h
    ../src/plugins/PluginViews.cpp
    ../src/OpenDocuments.h
    ../src/OpenDocuments.cpp
    ../src/FileTypes.h
    ../src/FileTypes.mm
    ../src/Document.h
    ../src/Document.cpp
    ../src/Comparison.cpp
    ../src/Merge.cpp
    ../src/TextCodec.h
    ../src/TextCodec.cpp
    ${editor_sources}
    ${format_sources}
    ${lsp_sources}
    ${remote_sources}
)
target_include_directories(tst_sdk PRIVATE ../src ../src/editor ../src/format ../src/lint ../src/lsp ../src/plugins)
target_link_libraries(tst_sdk PRIVATE KodeSdk::Sdk monocypher Qt6::Network Qt6::Quick Qt6::Test KF6::SyntaxHighlighting "-framework CoreFoundation" "-framework Foundation" "-framework UniformTypeIdentifiers")
target_compile_definitions(tst_sdk PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
set_source_files_properties(../src/FileTypes.mm TARGET_DIRECTORY tst_sdk PROPERTIES COMPILE_OPTIONS -fobjc-arc)
add_test(NAME tst_sdk COMMAND tst_sdk)
set_tests_properties(tst_sdk PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The tests' plugin (tests/plugins/hello), loaded by tst_plugins from its build folder's plugin/.
add_subdirectory(plugins/hello)

qt_add_executable(tst_plugins
    tst_plugins.h
    tst_plugins.cpp
    ../src/plugins/FolderPlaces.h
    ../src/plugins/FolderPlaces.cpp
    ../src/plugins/Manifest.h
    ../src/plugins/Manifest.cpp
    ../src/plugins/PluginHost.h
    ../src/plugins/PluginHost.cpp
    ../src/FileDecorations.cpp
    ../src/plugins/PluginArchive.h
    ../src/plugins/PluginArchive.cpp
    ../src/plugins/PluginIndex.h
    ../src/plugins/PluginIndex.cpp
    ../src/plugins/PluginProcess.h
    ../src/plugins/PluginProcess.cpp
    ../src/plugins/Plugins.h
    ../src/plugins/Plugins.cpp
    ../src/plugins/PluginViews.h
    ../src/plugins/PluginViews.cpp
    ../src/OpenDocuments.h
    ../src/OpenDocuments.cpp
    ../src/FileTypes.h
    ../src/FileTypes.mm
    ../src/Document.h
    ../src/Document.cpp
    ../src/Comparison.cpp
    ../src/Merge.cpp
    ../src/TextCodec.h
    ../src/TextCodec.cpp
    ${editor_sources}
    ${format_sources}
    ${lsp_sources}
    ${remote_sources}
)
target_include_directories(tst_plugins PRIVATE ../src ../src/editor ../src/format ../src/lint ../src/lsp ../src/plugins)
target_link_libraries(tst_plugins PRIVATE KodeSdk::Sdk monocypher Qt6::Network Qt6::Quick Qt6::Test KF6::SyntaxHighlighting "-framework CoreFoundation" "-framework Foundation" "-framework UniformTypeIdentifiers")
target_compile_definitions(tst_plugins PRIVATE
    KODE_VERSION="${KODE_DISPLAY_VERSION}"
    KODE_TEST_PLUGIN="${CMAKE_CURRENT_BINARY_DIR}/plugins/hello/plugin"
)
set_source_files_properties(../src/FileTypes.mm TARGET_DIRECTORY tst_plugins PROPERTIES COMPILE_OPTIONS -fobjc-arc)
add_dependencies(tst_plugins kodeplugin_hello)
add_test(NAME tst_plugins COMMAND tst_plugins)
set_tests_properties(tst_plugins PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
