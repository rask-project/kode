# cmake -DROOT= -DMODULE_DIR= -DLIBRARY= -DID= -DSOURCE= -DSTAGE= -DZIP= -P KodePluginPackage.cmake
# A plugin's zip (kode_add_plugin()'s package target): <ID>/ with the
# manifest, the project's LICENSE, the module's qmldir and its library — the build's rpaths taken
# out (Kode resolves @rpath through its own), stripped, signed ad hoc.

foreach(variable ROOT MODULE_DIR LIBRARY ID SOURCE STAGE ZIP)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "KodePluginPackage.cmake: ${variable} is not set.")
    endif()
endforeach()

function(run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${ARGV0} failed: ${output}")
    endif()
endfunction()

set(plugin "${STAGE}/${ID}")
file(REMOVE_RECURSE "${STAGE}")
file(MAKE_DIRECTORY "${plugin}/${MODULE_DIR}")
file(COPY "${ROOT}/kode-plugin.json" DESTINATION "${plugin}")
if(EXISTS "${SOURCE}/LICENSE")
    file(COPY "${SOURCE}/LICENSE" DESTINATION "${plugin}")
endif()
file(COPY "${ROOT}/${MODULE_DIR}/qmldir" "${ROOT}/${MODULE_DIR}/${LIBRARY}" DESTINATION "${plugin}/${MODULE_DIR}")

set(library "${plugin}/${MODULE_DIR}/${LIBRARY}")
execute_process(COMMAND otool -l "${library}" OUTPUT_VARIABLE commands)
string(REGEX MATCHALL "cmd LC_RPATH\n[^\n]*\n *path [^\n]*" rpaths "${commands}")
foreach(rpath IN LISTS rpaths)
    string(REGEX REPLACE ".*path (.*) \\(offset [0-9]+\\)$" "\\1" path "${rpath}")
    run(install_name_tool -delete_rpath "${path}" "${library}")
endforeach()
run(strip -x "${library}")
run(codesign --force --sign - "${library}")

file(REMOVE "${ZIP}")
run(ditto -c -k --norsrc --noextattr --noacl --keepParent "${plugin}" "${ZIP}")
message(STATUS "Packaged ${ZIP}")
