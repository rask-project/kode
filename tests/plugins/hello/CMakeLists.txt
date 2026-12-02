# The tests' plugin, made as every plugin is (kode_add_plugin(), the SDK of
# this build): laid out in <this build folder>/plugin as Kode loads it.
set(KodeSdk_VERSION_MAJOR ${KODE_SDK_VERSION_MAJOR})
set(KodeSdk_VERSION_MINOR ${KODE_SDK_VERSION_MINOR})
set(KodeSdk_QML_DIRS "${PROJECT_BINARY_DIR}/sdk/qml")
include("${PROJECT_SOURCE_DIR}/sdk/cmake/KodePlugin.cmake")

kode_add_plugin(kodeplugin_hello
    MANIFEST kode-plugin.json
    QML_FILES Service.qml HelloPanel.qml HelloSidebar.qml HelloStatus.qml HelloSettings.qml
    SOURCES Greeter.h Greeter.cpp
)
