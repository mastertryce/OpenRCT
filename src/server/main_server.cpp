#include "ServerApp.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QTimer>
#include <csignal>
#include <iostream>

namespace {
volatile std::sig_atomic_t g_stopRequested = 0;

void handleSignal(int) {
    g_stopRequested = 1;
}
} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("openrct-server"));
    app.setOrganizationName(QStringLiteral("OpenRCT"));
    app.setApplicationVersion(QStringLiteral("2.0.0"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("OpenRCT Server – Headless RCT Power Server mit Material-Design-3-Web-UI und integriertem TCP-Proxy"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption portOpt(QStringLiteral("port"), QStringLiteral("HTTP-Port für Web-UI und API (Standard: 8080)"), QStringLiteral("port"));
    QCommandLineOption upstreamOpt(QStringLiteral("upstream"), QStringLiteral("RCT-Wechselrichter Zieladresse host[:port]"), QStringLiteral("host:port"));
    QCommandLineOption dataDirOpt(QStringLiteral("data-dir"), QStringLiteral("Datenverzeichnis für Archiv, Auth und Backups"), QStringLiteral("dir"));
    QCommandLineOption webDirOpt(QStringLiteral("web-dir"), QStringLiteral("Optionales Verzeichnis für Web-Dateien (überschreibt Ressourcen)"), QStringLiteral("dir"));
    QCommandLineOption noProxyOpt(QStringLiteral("no-proxy"), QStringLiteral("Integrierten TCP-Proxy (Port 8899) deaktivieren"));
    QCommandLineOption proxyPortOpt(QStringLiteral("proxy-port"), QStringLiteral("Port für den integrierten TCP-Proxy (Standard: 8899)"), QStringLiteral("port"));

    parser.addOption(portOpt);
    parser.addOption(upstreamOpt);
    parser.addOption(dataDirOpt);
    parser.addOption(webDirOpt);
    parser.addOption(noProxyOpt);
    parser.addOption(proxyPortOpt);
    parser.process(app);

    rct::ServerConfig cli;
    cli.httpPort = 0;
    cli.proxyPort = 0;
    cli.httpHost.clear();
    if (parser.isSet(portOpt)) {
        cli.httpPort = parser.value(portOpt).toInt();
    }
    if (parser.isSet(upstreamOpt)) {
        const QString raw = parser.value(upstreamOpt).trimmed();
        const int colon = raw.lastIndexOf(QLatin1Char(':'));
        if (colon > 0 && !raw.endsWith(QLatin1Char(']'))) {
            cli.upstreamHost = raw.left(colon).trimmed();
            cli.upstreamPort = raw.mid(colon + 1).toInt();
            if (cli.upstreamPort <= 0) cli.upstreamPort = 8899;
        } else {
            cli.upstreamHost = raw;
            cli.upstreamPort = 8899;
        }
    }
    if (parser.isSet(dataDirOpt)) cli.dataDir = parser.value(dataDirOpt).trimmed();
    if (parser.isSet(webDirOpt)) cli.webDir = parser.value(webDirOpt).trimmed();
    if (parser.isSet(noProxyOpt)) cli.proxyEnabled = false;
    if (parser.isSet(proxyPortOpt)) cli.proxyPort = parser.value(proxyPortOpt).toInt();

    const QString envPw = qEnvironmentVariable("RCT_ADMIN_PASSWORD");
    const bool authDisabled = qEnvironmentVariable("RCT_AUTH").trimmed().toLower() == QStringLiteral("disabled");
    int envReqRead = -1;
    if (!qEnvironmentVariableIsEmpty("RCT_REQUIRE_AUTH_READ")) {
        const QString s = qEnvironmentVariable("RCT_REQUIRE_AUTH_READ").trimmed().toLower();
        if (s == QStringLiteral("1") || s == QStringLiteral("true") || s == QStringLiteral("yes")) envReqRead = 1;
        else if (s == QStringLiteral("0") || s == QStringLiteral("false") || s == QStringLiteral("no")) envReqRead = 0;
    }

    rct::ServerApp server;
    QString err;
    if (!server.start(cli, envPw, authDisabled, envReqRead, &err)) {
        std::cerr << "Fehler beim Start: " << err.toStdString() << std::endl;
        return 1;
    }

    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);

    QTimer sigTimer;
    sigTimer.setInterval(200);
    QObject::connect(&sigTimer, &QTimer::timeout, &app, [&] {
        if (g_stopRequested) {
            sigTimer.stop();
            server.stop();
            app.quit();
        }
    });
    sigTimer.start();

    return app.exec();
}
