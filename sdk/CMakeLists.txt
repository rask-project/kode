# The plugins' SDK (docs/PLUGINS.md, section 4): libKodeSdk.<major>.dylib
# backing the QML module Kode.Sdk, embedded in Kode.app. Versioned on its
# own: plugins load in any Kode with the same major and a later minor.
set(KODE_SDK_VERSION_MAJOR 1)
set(KODE_SDK_VERSION_MINOR 1)
set(KODE_SDK_VERSION "${KODE_SDK_VERSION_MAJOR}.${KODE_SDK_VERSION_MINOR}.0")
set(KODE_SDK_VERSION_MAJOR ${KODE_SDK_VERSION_MAJOR} PARENT_SCOPE)
set(KODE_SDK_VERSION_MINOR ${KODE_SDK_VERSION_MINOR} PARENT_SCOPE)

include(GenerateExportHeader)

set(public_headers
    src/Kode/Sdk/DocumentRef.h
    src/Kode/Sdk/Files.h
    src/Kode/Sdk/LineLook.h
    src/Kode/Sdk/Plugin.h
    src/Kode/Sdk/Presenter.h
    src/Kode/Sdk/Types.h
    src/Kode/Sdk/ViewRef.h
    src/Kode/Sdk/Workspace.h
)
set(sources
    src/Kode/Sdk/DocumentRef.cpp
    src/Kode/Sdk/Files.cpp
    src/Kode/Sdk/Host.h
    src/Kode/Sdk/Host.cpp
    src/Kode/Sdk/Plugin.cpp
    src/Kode/Sdk/Presenter.cpp
    src/Kode/Sdk/ViewRef.cpp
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
target_link_libraries(kode_sdk PUBLIC Qt6::Core Qt6::Qml Qt6::QmlIntegration)
# What a plugin is built against; Kode checks a manifest's "sdk" with them.
target_compile_definitions(kode_sdk PUBLIC
    KODE_SDK_VERSION_MAJOR=${KODE_SDK_VERSION_MAJOR}
    KODE_SDK_VERSION_MINOR=${KODE_SDK_VERSION_MINOR}
)
target_compile_options(kode_sdk PRIVATE -fno-exceptions)

foreach(source IN LISTS sources)
    if(source MATCHES "\\.cpp$")
        set_property(SOURCE ${source} APPEND PROPERTY COMPILE_OPTIONS $<$<CONFIG:Debug>:-Wpadded>)
    endif()
endforeach()
