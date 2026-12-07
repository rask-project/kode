# kode_add_plugin(<target> MANIFEST kode-plugin.json
#                 [QML_FILES …] [SOURCES …] [RESOURCES …])
#
# A Kode plugin (docs/PLUGINS.md): the manifest's "module" as a QML plugin
# library linked to KodeSdk::Sdk, laid out in <build dir>/plugin as Kode
# loads it (kode --plugin-folder <build dir>/plugin), the manifest checked.
# The target package-plugin makes kode-plugin-<id>-<version>-macos-<arch>.zip
# in the build's top folder: <id>/ with the manifest, qmldir and the library,
# stripped and signed ad hoc, and the project's LICENSE when it has one.

set(_KodePlugin_dir "${CMAKE_CURRENT_LIST_DIR}")

function(_kode_manifest_value json key out)
    string(JSON value ERROR_VARIABLE error GET "${json}" ${key})
    if(error)
        message(FATAL_ERROR "kode-plugin.json: no \"${key}\" (${error}).")
    endif()
    set(${out} "${value}" PARENT_SCOPE)
endfunction()

function(_kode_check_manifest json)
    _kode_manifest_value("${json}" id id)
    _kode_manifest_value("${json}" name name)
    _kode_manifest_value("${json}" version version)
    _kode_manifest_value("${json}" sdk sdk)
    _kode_manifest_value("${json}" module module)
    if(NOT id MATCHES "^[a-z0-9][a-z0-9-]*$")
        message(FATAL_ERROR "kode-plugin.json: the id must be lowercase letters, digits and dashes.")
    endif()
    if(name STREQUAL "")
        message(FATAL_ERROR "kode-plugin.json: the name is empty.")
    endif()
    if(NOT version MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+")
        message(FATAL_ERROR "kode-plugin.json: the version must be <major>.<minor>.<patch>.")
    endif()
    if(NOT module MATCHES "^KodePlugins\\.[A-Z][A-Za-z0-9]*$")
        message(FATAL_ERROR "kode-plugin.json: the module must be named KodePlugins.<Name>.")
    endif()
    if(NOT sdk MATCHES "^([0-9]+)\\.([0-9]+)$")
        message(FATAL_ERROR "kode-plugin.json: the sdk must be <major>.<minor>.")
    endif()
    if(NOT CMAKE_MATCH_1 EQUAL KodeSdk_VERSION_MAJOR OR CMAKE_MATCH_2 GREATER KodeSdk_VERSION_MINOR)
        message(FATAL_ERROR
            "kode-plugin.json: it asks for SDK ${sdk}; this one is ${KodeSdk_VERSION_MAJOR}.${KodeSdk_VERSION_MINOR}.")
    endif()
    foreach(key id version module)
        set(manifest_${key} "${${key}}" PARENT_SCOPE)
    endforeach()
endfunction()

function(kode_add_plugin target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "MANIFEST" "QML_FILES;SOURCES;RESOURCES")
    if(NOT arg_MANIFEST)
        message(FATAL_ERROR "kode_add_plugin(${target}): MANIFEST is required.")
    endif()
    get_filename_component(manifest "${arg_MANIFEST}" ABSOLUTE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}")
    file(READ "${manifest}" json)
    _kode_check_manifest("${json}")

    string(REPLACE "." "/" module_path "${manifest_module}")
    set(root "${CMAKE_CURRENT_BINARY_DIR}/plugin")
    set(module_dir "${root}/qml/${module_path}")
    set(files)
    foreach(kind QML_FILES SOURCES RESOURCES)
        if(arg_${kind})
            list(APPEND files ${kind} ${arg_${kind}})
        endif()
    endforeach()
    qt_add_qml_module(${target}
        URI ${manifest_module}
        VERSION 1.0
        PLUGIN_TARGET ${target}
        OUTPUT_DIRECTORY "${module_dir}"
        IMPORT_PATH ${KodeSdk_QML_DIRS}
        # Its C++ types may derive from the SDK's (BuildExtension…).
        DEPENDENCIES Kode.Sdk
        ${files}
    )
    set_target_properties(${target} PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${module_dir}")
    target_link_libraries(${target} PRIVATE KodeSdk::Sdk Qt6::Quick)
    target_compile_options(${target} PRIVATE -fno-exceptions)
    # Only the libraries it uses: Kode.app bundles some of Qt's, not all.
    target_link_options(${target} PRIVATE -Wl,-dead_strip_dylibs)
    configure_file("${manifest}" "${root}/kode-plugin.json" COPYONLY)

    set(arch "${CMAKE_OSX_ARCHITECTURES}")
    if(NOT arch)
        set(arch "${CMAKE_SYSTEM_PROCESSOR}")
    endif()
    set(zip "${CMAKE_BINARY_DIR}/kode-plugin-${manifest_id}-${manifest_version}-macos-${arch}.zip")
    add_custom_target(${target}_package
        COMMAND "${CMAKE_COMMAND}"
            "-DROOT=${root}"
            "-DMODULE_DIR=qml/${module_path}"
            "-DLIBRARY=$<TARGET_FILE_NAME:${target}>"
            "-DID=${manifest_id}"
            "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}"
            "-DSTAGE=${CMAKE_CURRENT_BINARY_DIR}/package"
            "-DZIP=${zip}"
            -P "${_KodePlugin_dir}/KodePluginPackage.cmake"
        DEPENDS ${target}
        COMMENT "Packaging ${zip}"
        VERBATIM
    )
    if(NOT TARGET package-plugin)
        add_custom_target(package-plugin)
    endif()
    add_dependencies(package-plugin ${target}_package)
endfunction()
