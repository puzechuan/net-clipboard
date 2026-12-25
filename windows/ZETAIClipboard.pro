QT += core gui widgets network
CONFIG += c++17
TEMPLATE = app
TARGET = ZETAIClipboard

# MinGW: 源码 UTF-8，明确输入/执行字符集，避免中文文案乱码
win32: QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8

INCLUDEPATH += $$PWD/src

SOURCES += \
    src/main.cpp \
    src/AccountDialog.cpp \
    src/AppSettings.cpp \
    src/ApiClient.cpp \
    src/ClipboardSync.cpp \
    src/DeviceDialog.cpp \
    src/LoginDialog.cpp \
    src/SettingsDialog.cpp \
    src/MainWindow.cpp

HEADERS += \
    src/ClipItem.h \
    src/AccountDialog.h \
    src/AppDialog.h \
    src/AppSettings.h \
    src/ApiClient.h \
    src/ClipboardSync.h \
    src/DeviceDialog.h \
    src/LoginDialog.h \
    src/SettingsDialog.h \
    src/MainWindow.h

RESOURCES += res/app.qrc

# 生成的应用图标（windres，MinGW 自带）
win32: RC_FILE = res/app.rc
