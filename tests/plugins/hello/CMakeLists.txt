# The tests' plugin, laid out as Kode loads a plugin being made
# (kode --plugin <this build folder>): kode-plugin.json beside qml/.
qt_add_qml_module(kodeplugin_hello
    URI KodePlugins.Hello
    VERSION 1.0
    PLUGIN_TARGET kodeplugin_hello
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/qml/KodePlugins/Hello"
    IMPORT_PATH "${PROJECT_BINARY_DIR}/sdk/qml"
    QML_FILES Service.qml
    SOURCES Greeter.h Greeter.cpp
)
set_target_properties(kodeplugin_hello PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/qml/KodePlugins/Hello"
)
target_link_libraries(kodeplugin_hello PRIVATE KodeSdk::Sdk)
target_compile_options(kodeplugin_hello PRIVATE -fno-exceptions)
configure_file(kode-plugin.json "${CMAKE_CURRENT_BINARY_DIR}/kode-plugin.json" COPYONLY)
