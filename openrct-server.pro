QT += core network sql concurrent
QT -= gui

CONFIG += c++20 release console
TARGET = openrct-server
TEMPLATE = app

INCLUDEPATH += src

HEADERS += \
    src/rct/RctTypes.h \
    src/rct/RctRegistryData.h \
    src/rct/RctProtocol.h \
    src/rct/ConfigBackupManager.h \
    src/rct/RctClient.h \
    src/rct/RctProxyServer.h \
    src/features/TariffManager.h \
    src/features/LocalArchive.h \
    src/features/HealthReportGenerator.h \
    src/features/SnapshotManager.h \
    src/server/AuthManager.h \
    src/server/JsonSerializer.h \
    src/server/HttpServer.h \
    src/server/ServerApp.h

SOURCES += \
    src/rct/RctProtocol.cpp \
    src/rct/ConfigBackupManager.cpp \
    src/rct/RctClient.cpp \
    src/rct/RctProxyServer.cpp \
    src/features/TariffManager.cpp \
    src/features/LocalArchive.cpp \
    src/features/HealthReportGenerator.cpp \
    src/features/SnapshotManager.cpp \
    src/server/AuthManager.cpp \
    src/server/JsonSerializer.cpp \
    src/server/HttpServer.cpp \
    src/server/ServerApp.cpp \
    src/server/main_server.cpp

RESOURCES += resources/web.qrc

win32 {
    DEFINES += NOMINMAX
    win32-msvc* {
        QMAKE_CXXFLAGS += /utf-8
    }
}
