# The plugins' SDK (docs/PLUGINS.md, section 4): libKodeSdk.<major>.dylib
# backing the QML module Kode.Sdk, embedded in Kode.app. Versioned on its
# own: plugins load in any Kode with the same major and a later minor.
set(KODE_SDK_VERSION_MAJOR 1)
set(KODE_SDK_VERSION_MINOR 18)
set(KODE_SDK_VERSION "${KODE_SDK_VERSION_MAJOR}.${KODE_SDK_VERSION_MINOR}.0")
set(KODE_SDK_VERSION_MAJOR ${KODE_SDK_VERSION_MAJOR} PARENT_SCOPE)
set(KODE_SDK_VERSION_MINOR ${KODE_SDK_VERSION_MINOR} PARENT_SCOPE)

include(GenerateExportHeader)

set(public_headers
    src/Kode/Sdk/Builds.h
    src/Kode/Sdk/Diagnostics.h
    src/Kode/Sdk/Diff.h
    src/Kode/Sdk/DocumentRef.h
    src/Kode/Sdk/FileWatch.h
    src/Kode/Sdk/Files.h
    src/Kode/Sdk/Host.h
    src/Kode/Sdk/Http.h
    src/Kode/Sdk/JsonRpc.h
    src/Kode/Sdk/LineLook.h
    src/Kode/Sdk/Notification.h
    src/Kode/Sdk/Plugin.h
    src/Kode/Sdk/Presenter.h
    src/Kode/Sdk/Process.h
    src/Kode/Sdk/Secrets.h
    src/Kode/Sdk/Suggester.h
    src/Kode/Sdk/Types.h
    src/Kode/Sdk/ViewRef.h
    src/Kode/Sdk/ViewerRef.h
    src/Kode/Sdk/Workspace.h
)
set(sources
    src/Kode/Sdk/Builds.cpp
    src/Kode/Sdk/Diagnostics.cpp
    src/Kode/Sdk/Diff.cpp
    src/Kode/Sdk/DocumentRef.cpp
    src/Kode/Sdk/FileWatch.cpp
    src/Kode/Sdk/Files.cpp
    src/Kode/Sdk/Host.h
    src/Kode/Sdk/Host.cpp
    src/Kode/Sdk/Http.mm
    src/Kode/Sdk/JsonRpc.cpp
    src/Kode/Sdk/Notification.cpp
    src/Kode/Sdk/Plugin.cpp
    src/Kode/Sdk/Presenter.cpp
    src/Kode/Sdk/Process.cpp
    src/Kode/Sdk/Secrets.mm
    src/Kode/Sdk/Suggester.cpp
    src/Kode/Sdk/ViewRef.cpp
    src/Kode/Sdk/ViewerRef.cpp
    src/Kode/Sdk/Workspace.cpp
)

qt_add_library(kode_sdk SHARED)
add_library(KodeSdk::Sdk ALIAS kode_sdk)
qt_add_qml_module(kode_sdk
    URI Kode.Sdk
    VERSION ${KODE_SDK_VERSION_MAJOR}.${KODE_SDK_VERSION_MINOR}
    # Where Kode's qmllint and the plugins' builds find it.
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/qml/Kode/Sdk"
    SOURCES ${public_headers} ${sources}
)

generate_export_header(kode_sdk
    BASE_NAME KODE_SDK
    EXPORT_FILE_NAME "${CMAKE_CURRENT_BINARY_DIR}/src/Kode/Sdk/kodesdk_export.h"
)

set_target_properties(kode_sdk PROPERTIES
    OUTPUT_NAME KodeSdk
    VERSION ${KODE_SDK_VERSION}
    SOVERSION ${KODE_SDK_VERSION_MAJOR}
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

# <Kode/Sdk/Header.h> for users; the bare name for the generated registrations.
target_include_directories(kode_sdk
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/src>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Kode/Sdk
)
target_link_libraries(kode_sdk PUBLIC Qt6::Core Qt6::Qml Qt6::QmlIntegration PRIVATE "-framework Foundation" "-framework Security")
# What a plugin is built against; Kode checks a manifest's "sdk" with them.
target_compile_definitions(kode_sdk PUBLIC
    KODE_SDK_VERSION_MAJOR=${KODE_SDK_VERSION_MAJOR}
    KODE_SDK_VERSION_MINOR=${KODE_SDK_VERSION_MINOR}
)
target_compile_options(kode_sdk PRIVATE -fno-exceptions)
set_source_files_properties(src/Kode/Sdk/Http.mm src/Kode/Sdk/Secrets.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)

foreach(source IN LISTS sources)
    if(source MATCHES "\\.(cpp|mm)$")
        set_property(SOURCE ${source} APPEND PROPERTY COMPILE_OPTIONS $<$<CONFIG:Debug>:-Wpadded>)
    endif()
endforeach()

# --- For plugins' builds (docs/PLUGINS.md, "Getting it") ---------------------
# find_package(KodeSdk) from this build tree (-DKodeSdk_DIR=<build>/sdk) or
# from the installed "sdk" component, which package-sdk tars as
# dist/KodeSdk-<version>-macos-<arch>.tar.xz.
include(CMakePackageConfigHelpers)
set(sdk_cmake_files cmake/KodePlugin.cmake cmake/KodePluginPackage.cmake)
foreach(file IN LISTS sdk_cmake_files)
    configure_file(${file} "${CMAKE_CURRENT_BINARY_DIR}" COPYONLY)
endforeach()

set(KODE_SDK_RELATIVE_PREFIX ".")
set(KODE_SDK_LIBRARY "${CMAKE_CURRENT_BINARY_DIR}/libKodeSdk.${KODE_SDK_VERSION_MAJOR}.dylib")
set(KODE_SDK_INCLUDE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src;${CMAKE_CURRENT_BINARY_DIR}/src")
set(KODE_SDK_LIBRARY_DIR "${CMAKE_CURRENT_BINARY_DIR}")
set(KODE_SDK_QML_DIRS "\"${CMAKE_CURRENT_BINARY_DIR}/qml\" \"${PROJECT_BINARY_DIR}/external/rask/qml\"")
configure_file(cmake/KodeSdkConfig.cmake.in "${CMAKE_CURRENT_BINARY_DIR}/KodeSdkConfig.cmake" @ONLY)

set(KODE_SDK_RELATIVE_PREFIX "../../..")
set(KODE_SDK_LIBRARY "\${_KodeSdk_prefix}/lib/libKodeSdk.${KODE_SDK_VERSION_MAJOR}.dylib")
set(KODE_SDK_INCLUDE_DIRS "\${_KodeSdk_prefix}/include")
set(KODE_SDK_LIBRARY_DIR "\${_KodeSdk_prefix}/lib")
set(KODE_SDK_QML_DIRS "\"\${_KodeSdk_prefix}/qml\"")
configure_file(cmake/KodeSdkConfig.cmake.in "${CMAKE_CURRENT_BINARY_DIR}/install/KodeSdkConfig.cmake" @ONLY)

write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/KodeSdkConfigVersion.cmake"
    VERSION ${KODE_SDK_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(TARGETS kode_sdk LIBRARY DESTINATION lib COMPONENT sdk EXCLUDE_FROM_ALL)
install(FILES ${public_headers} "${CMAKE_CURRENT_BINARY_DIR}/src/Kode/Sdk/kodesdk_export.h"
    DESTINATION include/Kode/Sdk COMPONENT sdk EXCLUDE_FROM_ALL
)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/qml/Kode/Sdk/qmldir" "${CMAKE_CURRENT_BINARY_DIR}/qml/Kode/Sdk/kode_sdk.qmltypes"
    DESTINATION qml/Kode/Sdk COMPONENT sdk EXCLUDE_FROM_ALL
)
# Rask's modules, which plugins' QML imports: their types, for qmllint and qmlcachegen.
install(DIRECTORY "${PROJECT_BINARY_DIR}/external/rask/qml/Rask"
    DESTINATION qml COMPONENT sdk EXCLUDE_FROM_ALL
    FILES_MATCHING PATTERN "qmldir" PATTERN "*.qmltypes" PATTERN "*.qml"
)
install(FILES
        "${CMAKE_CURRENT_BINARY_DIR}/install/KodeSdkConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/KodeSdkConfigVersion.cmake"
        ${sdk_cmake_files}
    DESTINATION lib/cmake/KodeSdk COMPONENT sdk EXCLUDE_FROM_ALL
)

set(sdk_package "KodeSdk-${KODE_SDK_VERSION}-macos-${CMAKE_OSX_ARCHITECTURES}")
set(sdk_stage "${PROJECT_BINARY_DIR}/sdk-package")
add_custom_target(package-sdk
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "${sdk_stage}"
    COMMAND "${CMAKE_COMMAND}" --install "${PROJECT_BINARY_DIR}" --component sdk --prefix "${sdk_stage}/${sdk_package}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${PROJECT_BINARY_DIR}/dist"
    COMMAND tar -C "${sdk_stage}" -cJf "${PROJECT_BINARY_DIR}/dist/${sdk_package}.tar.xz" "${sdk_package}"
    COMMENT "Packaging dist/${sdk_package}.tar.xz"
    VERBATIM
)
# Rask's modules' types are made with the app.
add_dependencies(package-sdk kode_sdk kode)
