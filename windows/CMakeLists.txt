cmake_minimum_required(VERSION 3.16)

project(ZETAIClipboard VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network)

set(APP_SOURCES
    src/main.cpp
    src/AccountDialog.cpp
    src/AppSettings.cpp
    src/ApiClient.cpp
    src/ClipboardSync.cpp
    src/DeviceDialog.cpp
    src/LoginDialog.cpp
    src/SettingsDialog.cpp
    src/MainWindow.cpp
)

set(APP_HEADERS
    src/ClipItem.h
    src/AccountDialog.h
    src/AppSettings.h
    src/ApiClient.h
    src/ClipboardSync.h
    src/DeviceDialog.h
    src/LoginDialog.h
    src/SettingsDialog.h
    src/MainWindow.h
)

qt_add_executable(ZETAIClipboard WIN32 ${APP_SOURCES} ${APP_HEADERS} res/app.qrc)

target_include_directories(ZETAIClipboard PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(ZETAIClipboard PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network)

if (MINGW)
    # 源码为 UTF-8，明确指定输入/执行字符集，保证中文文案不乱码
    target_compile_options(ZETAIClipboard PRIVATE
        -finput-charset=UTF-8 -fexec-charset=UTF-8)
endif()

# 便捷目标：编译后调用 windeployqt 收集运行所需 DLL
find_program(WINDEPLOYQT_EXECUTABLE NAMES windeployqt HINTS "$ENV{QT_ROOT}/bin")
if (WINDEPLOYQT_EXECUTABLE)
    add_custom_command(TARGET ZETAIClipboard POST_BUILD
        COMMAND "${WINDEPLOYQT_EXECUTABLE}" --no-translations --no-system-d3d-compiler
                --no-opengl-sw "$<TARGET_FILE:ZETAIClipboard>"
        COMMENT "Running windeployqt")
endif()
