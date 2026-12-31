#include "rct/RctTypes.h"
#include "ui/MainWindow.h"

#include <QApplication>
#include <QIcon>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("OpenRCT"));
    app.setApplicationVersion(QStringLiteral("2.0.0"));
    app.setOrganizationName(QStringLiteral("OpenRCT"));
    app.setDesktopFileName(QStringLiteral("openrct"));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/openrct.svg")));

    qRegisterMetaType<rct::TelemetrySnapshot>();
    qRegisterMetaType<rct::OidReadResult>();
    qRegisterMetaType<QVector<rct::OidReadResult>>();
    qRegisterMetaType<QVector<rct::TimeseriesPoint>>();
    qRegisterMetaType<QVector<rct::EventLogEntry>>();
    qRegisterMetaType<QVector<rct::DiscoveredInverter>>();
    qRegisterMetaType<rct::BatchWriteItem>();
    qRegisterMetaType<QVector<rct::BatchWriteItem>>();
    qRegisterMetaType<rct::ConfigSnapshot>();
    qRegisterMetaType<rct::ProxyStats>();

    rct::MainWindow w;
    w.show();
    return app.exec();
}
