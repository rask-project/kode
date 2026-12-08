find_package(Qt6 REQUIRED COMPONENTS Network Qml Test)

# The SDK's plain values (Kode/Sdk/LineLook.h), which the editor reads.
include_directories(${PROJECT_SOURCE_DIR}/sdk/src)

# The sources under test are the kode_shared static library of the root
# CMakeLists (the app compiles its own copy: its QML module's registration
# scans those sources). Each test links it and compiles only what is its own.

qt_add_executable(tst_document
    tst_document.h
    tst_document.cpp
)
target_include_directories(tst_document PRIVATE ../src ../src/editor)
target_link_libraries(tst_document PRIVATE kode_shared Qt6::Test)
target_compile_definitions(tst_document PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
add_test(NAME tst_document COMMAND tst_document)
set_tests_properties(tst_document PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_textbuffer
    tst_textbuffer.h
    tst_textbuffer.cpp
)
target_include_directories(tst_textbuffer PRIVATE ../src/editor)
target_link_libraries(tst_textbuffer PRIVATE kode_shared Qt6::Test)
add_test(NAME tst_textbuffer COMMAND tst_textbuffer)

qt_add_executable(tst_editorview
    tst_editorview.h
    tst_editorview.cpp
)
target_include_directories(tst_editorview PRIVATE ../src/editor)
target_link_libraries(tst_editorview PRIVATE kode_shared Qt6::Test)
add_test(NAME tst_editorview COMMAND tst_editorview)
set_tests_properties(tst_editorview PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_syntaxhighlighter
    tst_syntaxhighlighter.h
    tst_syntaxhighlighter.cpp
)
target_include_directories(tst_syntaxhighlighter PRIVATE ../src/editor)
qt_add_resources(tst_syntaxhighlighter syntax_themes
    PREFIX "/kode/syntax"
    BASE ../assets
    FILES
        ../assets/themes/kode-dark.theme
        ../assets/themes/kode-light.theme
)
target_link_libraries(tst_syntaxhighlighter PRIVATE kode_shared Qt6::Test)
add_test(NAME tst_syntaxhighlighter COMMAND tst_syntaxhighlighter)
set_tests_properties(tst_syntaxhighlighter PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_matching
    tst_matching.h
    tst_matching.cpp
)
target_include_directories(tst_matching PRIVATE ../src/editor)
target_link_libraries(tst_matching PRIVATE kode_shared Qt6::Test)
add_test(NAME tst_matching COMMAND tst_matching)

qt_add_executable(tst_textsearch
    tst_textsearch.h
    tst_textsearch.cpp
)
target_include_directories(tst_textsearch PRIVATE ../src/editor)
target_link_libraries(tst_textsearch PRIVATE kode_shared Qt6::Test)
add_test(NAME tst_textsearch COMMAND tst_textsearch)

qt_add_executable(tst_indentation
    tst_indentation.h
    tst_indentation.cpp
)
target_include_directories(tst_indentation PRIVATE ../src/editor)
target_link_libraries(tst_indentation PRIVATE kode_shared Qt6::Test)
add_test(NAME tst_indentation COMMAND tst_indentation)

qt_add_executable(tst_wrapindex
    tst_wrapindex.h
    tst_wrapindex.cpp
)
target_include_directories(tst_wrapindex PRIVATE ../src/editor)
target_link_libraries(tst_wrapindex PRIVATE kode_shared Qt6::Test)
add_test(NAME tst_wrapindex COMMAND tst_wrapindex)

qt_add_executable(tst_preferences
    tst_preferences.h
    tst_preferences.cpp
    ../src/Preferences.h
    ../src/Preferences.cpp
    ../src/FontFamilies.h
    ../src/FontFamilies.mm
)
set_source_files_properties(../src/FontFamilies.mm TARGET_DIRECTORY tst_preferences PROPERTIES COMPILE_OPTIONS -fobjc-arc)
target_include_directories(tst_preferences PRIVATE ../src)
target_link_libraries(tst_preferences PRIVATE kode_shared Qt6::Test)
add_test(NAME tst_preferences COMMAND tst_preferences)
set_tests_properties(tst_preferences PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" RESOURCE_LOCK settings)

qt_add_executable(tst_splits
    tst_splits.h
    tst_splits.cpp
    ../src/Splits.h
    ../src/Splits.cpp
    ../src/DocumentHistory.h
    ../src/DocumentHistory.cpp
)
target_include_directories(tst_splits PRIVATE ../src ../src/editor)
target_link_libraries(tst_splits PRIVATE kode_shared Qt6::Test)
target_compile_definitions(tst_splits PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
add_test(NAME tst_splits COMMAND tst_splits)
set_tests_properties(tst_splits PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_projectsearch
    tst_projectsearch.h
    tst_projectsearch.cpp
    ../src/ProjectSearch.h
    ../src/ProjectSearch.cpp
)
target_include_directories(tst_projectsearch PRIVATE ../src ../src/editor)
target_link_libraries(tst_projectsearch PRIVATE kode_shared Qt6::Test)
target_compile_definitions(tst_projectsearch PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
add_test(NAME tst_projectsearch COMMAND tst_projectsearch)
set_tests_properties(tst_projectsearch PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_folding
    tst_folding.h
    tst_folding.cpp
)
target_include_directories(tst_folding PRIVATE ../src/editor)
target_link_libraries(tst_folding PRIVATE kode_shared Qt6::Test)
add_test(NAME tst_folding COMMAND tst_folding)

qt_add_executable(tst_filetree
    tst_filetree.h
    tst_filetree.cpp
)
target_include_directories(tst_filetree PRIVATE ../src)
target_link_libraries(tst_filetree PRIVATE kode_shared Qt6::Test)
target_compile_definitions(tst_filetree PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
add_test(NAME tst_filetree COMMAND tst_filetree)
set_tests_properties(tst_filetree PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_commenting
    tst_commenting.h
    tst_commenting.cpp
)
target_include_directories(tst_commenting PRIVATE ../src/editor)
target_link_libraries(tst_commenting PRIVATE kode_shared Qt6::Test)
add_test(NAME tst_commenting COMMAND tst_commenting)

qt_add_executable(tst_lsp
    tst_lsp.h
    tst_lsp.cpp
)
target_include_directories(tst_lsp PRIVATE ../src ../src/editor)
target_link_libraries(tst_lsp PRIVATE kode_shared Qt6::Test)
target_compile_definitions(tst_lsp PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
add_test(NAME tst_lsp COMMAND tst_lsp)
set_tests_properties(tst_lsp PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_remote
    tst_remote.h
    tst_remote.cpp
)
target_include_directories(tst_remote PRIVATE ../src ../src/plugins)
target_link_libraries(tst_remote PRIVATE kode_shared Qt6::Test)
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
)
target_include_directories(tst_format PRIVATE ../src ../src/format)
target_link_libraries(tst_format PRIVATE kode_shared Qt6::Test)
target_compile_definitions(tst_format PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
add_test(NAME tst_format COMMAND tst_format)
set_tests_properties(tst_format PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_lint
    tst_lint.h
    tst_lint.cpp
)
target_include_directories(tst_lint PRIVATE ../src ../src/lint)
target_link_libraries(tst_lint PRIVATE kode_shared Qt6::Test)
target_compile_definitions(tst_lint PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
add_test(NAME tst_lint COMMAND tst_lint)
set_tests_properties(tst_lint PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_sdk
    tst_sdk.h
    tst_sdk.cpp
)
target_include_directories(tst_sdk PRIVATE ../src ../src/plugins)
target_link_libraries(tst_sdk PRIVATE kode_shared Qt6::Test)
target_compile_definitions(tst_sdk PRIVATE KODE_VERSION="${KODE_DISPLAY_VERSION}")
add_test(NAME tst_sdk COMMAND tst_sdk)
set_tests_properties(tst_sdk PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The tests' plugin (tests/plugins/hello), loaded by tst_plugins from its build folder's plugin/.
add_subdirectory(plugins/hello)

qt_add_executable(tst_plugins
    tst_plugins.h
    tst_plugins.cpp
)
target_include_directories(tst_plugins PRIVATE ../src ../src/plugins)
target_link_libraries(tst_plugins PRIVATE kode_shared Qt6::Test)
target_compile_definitions(tst_plugins PRIVATE
    KODE_VERSION="${KODE_DISPLAY_VERSION}"
    KODE_TEST_PLUGIN="${CMAKE_CURRENT_BINARY_DIR}/plugins/hello/plugin"
)
add_dependencies(tst_plugins kodeplugin_hello)
add_test(NAME tst_plugins COMMAND tst_plugins)
set_tests_properties(tst_plugins PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" RESOURCE_LOCK settings)