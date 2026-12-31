QT += core gui widgets network concurrent svg sql printsupport

CONFIG += c++20 release
TARGET = openrct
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
    src/features/TrayNotifier.h \
    src/ui/PlatformUi.h \
    src/ui/ChartsAndFlow.h \
    src/ui/Pages.h \
    src/ui/AdvancedPages.h \
    src/ui/MainWindow.h

SOURCES += \
    src/main.cpp \
    src/rct/RctProtocol.cpp \
    src/rct/ConfigBackupManager.cpp \
    src/rct/RctClient.cpp \
    src/rct/RctProxyServer.cpp \
    src/features/TariffManager.cpp \
    src/features/LocalArchive.cpp \
    src/features/HealthReportGenerator.cpp \
    src/features/SnapshotManager.cpp \
    src/features/TrayNotifier.cpp \
    src/ui/ChartsAndFlow.cpp \
    src/ui/MonitoringPages.cpp \
    src/ui/ConfigPages.cpp \
    src/ui/AdvancedPages.cpp \
    src/ui/MainWindow.cpp

RESOURCES += resources/resources.qrc

macx {
    # Single source of truth for the version is src/main.cpp
    VERSION = $$system(sed -n \'s/.*setApplicationVersion.*\"\\([0-9.]*\\)\".*/\\1/p\' $$shell_quote($$PWD/src/main.cpp))
    QMAKE_TARGET_BUNDLE_PREFIX = io.github.mastertryce
    QMAKE_INFO_PLIST = packaging/macos/Info.plist
    ICON = packaging/macos/openrct.icns
}

win32 {
    DEFINES += NOMINMAX
    RC_ICONS = packaging/windows/openrct.ico
    QMAKE_TARGET_PRODUCT = "OpenRCT"
    QMAKE_TARGET_DESCRIPTION = "OpenRCT – Native Qt6 desktop application for RCT Power PV inverters"
    QMAKE_TARGET_COPYRIGHT = "GPL-3.0-or-later"
    win32-msvc* {
        QMAKE_CXXFLAGS += /utf-8
    }
}
