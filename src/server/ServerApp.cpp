#include "ServerApp.h"
#include "../features/HealthReportGenerator.h"
#include "../features/SnapshotManager.h"
#include "../rct/ConfigBackupManager.h"
#include "../rct/RctProtocol.h"
#include "../rct/RctRegistryData.h"
#include "JsonSerializer.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <cmath>
#include <iostream>

namespace rct {

namespace {
constexpr const char* kSessionCookieName = "rct_session";
constexpr int kMaxPowerHistory = 1440;
constexpr int kMaxLogs = 200;

constexpr quint32 kOidSocMin = 0xCE266F0Fu;
constexpr quint32 kOidSocMax = 0x97997C93u;
constexpr quint32 kOidSocStrategy = 0xF168B748u;
constexpr quint32 kOidUseGridPower = 0x36A9E9A6u;
constexpr quint32 kOidBatPowerExtern = 0xBD008E29u;

bool parseHostPort(const QString& raw, QString& hostOut, int& portOut) {
    const QString t = raw.trimmed();
    if (t.isEmpty()) return false;
    const int colon = t.lastIndexOf(QLatin1Char(':'));
    if (colon > 0 && !t.endsWith(QLatin1Char(']'))) {
        bool ok = false;
        const int p = t.mid(colon + 1).toInt(&ok);
        if (ok && p > 0 && p <= 65535) {
            hostOut = t.left(colon).trimmed();
            portOut = p;
            return true;
        }
    }
    hostOut = t;
    portOut = 8899;
    return true;
}

bool parseEnvBool(const QString& val, bool fallback) {
    const QString s = val.trimmed().toLower();
    if (s.isEmpty()) return fallback;
    if (s == QStringLiteral("1") || s == QStringLiteral("true") || s == QStringLiteral("yes") || s == QStringLiteral("on")) return true;
    if (s == QStringLiteral("0") || s == QStringLiteral("false") || s == QStringLiteral("no") || s == QStringLiteral("off")) return false;
    return fallback;
}

quint32 parseOidParam(const QString& raw, bool* okOut = nullptr) {
    const QString s = raw.trimmed();
    bool ok = false;
    quint32 oid = 0;
    if (s.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive)) {
        oid = s.mid(2).toUInt(&ok, 16);
    } else {
        oid = s.toUInt(&ok, 10);
        if (!ok) oid = s.toUInt(&ok, 16);
    }
    if (okOut) *okOut = ok;
    return oid;
}

QByteArray compactJson(const QJsonObject& obj) {
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}
} // namespace

ServerApp::ServerApp(QObject* parent) : QObject(parent) {
    m_postWritePollTimer.setSingleShot(true);
    m_postWritePollTimer.setInterval(1200);
    connect(&m_postWritePollTimer, &QTimer::timeout, this, [this] {
        m_controller.requestImmediatePoll(true, false);
    });

    m_tariffTimer.setInterval(15 * 60 * 1000);
    connect(&m_tariffTimer, &QTimer::timeout, this, [this] {
        if (m_cfg.tariff.enabled) {
            m_tariff.fetchPrices(m_cfg.tariff);
        }
    });
}

ServerApp::~ServerApp() {
    stop();
}

void ServerApp::loadConfigFile() {
    const QString path = m_cfg.dataDir + QStringLiteral("/server.json");
    QFile f(path);
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return;
    const QJsonObject o = doc.object();

    if (o.contains(QStringLiteral("upstreamHost"))) m_cfg.upstreamHost = o.value(QStringLiteral("upstreamHost")).toString();
    if (o.contains(QStringLiteral("upstreamPort"))) m_cfg.upstreamPort = o.value(QStringLiteral("upstreamPort")).toInt(8899);
    if (o.contains(QStringLiteral("httpHost"))) m_cfg.httpHost = o.value(QStringLiteral("httpHost")).toString(QStringLiteral("0.0.0.0"));
    if (o.contains(QStringLiteral("httpPort"))) m_cfg.httpPort = o.value(QStringLiteral("httpPort")).toInt(8080);
    if (o.contains(QStringLiteral("proxyEnabled"))) m_cfg.proxyEnabled = o.value(QStringLiteral("proxyEnabled")).toBool(true);
    if (o.contains(QStringLiteral("proxyPort"))) m_cfg.proxyPort = o.value(QStringLiteral("proxyPort")).toInt(8899);
    if (o.contains(QStringLiteral("proxyReadOnly"))) m_cfg.proxyReadOnly = o.value(QStringLiteral("proxyReadOnly")).toBool(false);
    if (o.contains(QStringLiteral("liveCacheMs"))) m_cfg.liveCacheMs = o.value(QStringLiteral("liveCacheMs")).toInt(2500);
    if (o.contains(QStringLiteral("slowCacheMs"))) m_cfg.slowCacheMs = o.value(QStringLiteral("slowCacheMs")).toInt(30000);
    if (o.contains(QStringLiteral("pollIntervalMs"))) m_cfg.pollIntervalMs = o.value(QStringLiteral("pollIntervalMs")).toInt(3000);

    if (o.value(QStringLiteral("proxyWriteAllowIps")).isArray()) {
        m_cfg.proxyWriteAllowIps.clear();
        for (const auto& v : o.value(QStringLiteral("proxyWriteAllowIps")).toArray()) {
            const QString ip = v.toString().trimmed();
            if (!ip.isEmpty()) m_cfg.proxyWriteAllowIps.append(ip);
        }
    }

    if (o.value(QStringLiteral("economics")).isObject()) {
        const QJsonObject ec = o.value(QStringLiteral("economics")).toObject();
        m_cfg.economics.gridPriceCtKwh = ec.value(QStringLiteral("gridPriceCtKwh")).toDouble(32.0);
        m_cfg.economics.feedInCtKwh = ec.value(QStringLiteral("feedInCtKwh")).toDouble(8.2);
        m_cfg.economics.systemCostEur = ec.value(QStringLiteral("systemCostEur")).toDouble(0.0);
        m_cfg.economics.commissionDateIso = ec.value(QStringLiteral("commissionDateIso")).toString();
    }

    if (o.value(QStringLiteral("tariff")).isObject()) {
        const QJsonObject tf = o.value(QStringLiteral("tariff")).toObject();
        m_cfg.tariff.enabled = tf.value(QStringLiteral("enabled")).toBool(false);
        m_cfg.tariff.provider = static_cast<TariffProvider>(tf.value(QStringLiteral("provider")).toInt(0));
        m_cfg.tariff.surchargeCtKwh = tf.value(QStringLiteral("surchargeCtKwh")).toDouble(14.5);
        m_cfg.tariff.vatPct = tf.value(QStringLiteral("vatPct")).toDouble(19.0);
        m_cfg.tariff.tibberToken = tf.value(QStringLiteral("tibberToken")).toString();
        m_cfg.tariff.chargeMaxCt = tf.value(QStringLiteral("chargeMaxCt")).toDouble(20.0);
        m_cfg.tariff.chargeTargetSoc = tf.value(QStringLiteral("chargeTargetSoc")).toDouble(85.0);
        m_cfg.tariff.chargePowerW = tf.value(QStringLiteral("chargePowerW")).toInt(2500);
        m_cfg.tariff.holdDischargeEnabled = tf.value(QStringLiteral("holdDischargeEnabled")).toBool(true);
        m_cfg.tariff.holdMaxCt = tf.value(QStringLiteral("holdMaxCt")).toDouble(25.0);
    }
}

bool ServerApp::saveConfigFile(QString* errOut) const {
    QDir().mkpath(m_cfg.dataDir);
    QJsonObject o;
    o[QStringLiteral("upstreamHost")] = m_cfg.upstreamHost;
    o[QStringLiteral("upstreamPort")] = m_cfg.upstreamPort;
    o[QStringLiteral("httpHost")] = m_cfg.httpHost;
    o[QStringLiteral("httpPort")] = m_cfg.httpPort;
    o[QStringLiteral("proxyEnabled")] = m_cfg.proxyEnabled;
    o[QStringLiteral("proxyPort")] = m_cfg.proxyPort;
    o[QStringLiteral("proxyReadOnly")] = m_cfg.proxyReadOnly;
    o[QStringLiteral("liveCacheMs")] = m_cfg.liveCacheMs;
    o[QStringLiteral("slowCacheMs")] = m_cfg.slowCacheMs;
    o[QStringLiteral("pollIntervalMs")] = m_cfg.pollIntervalMs;

    QJsonArray allowArr;
    for (const QString& ip : m_cfg.proxyWriteAllowIps) allowArr.append(ip);
    o[QStringLiteral("proxyWriteAllowIps")] = allowArr;

    QJsonObject ec;
    ec[QStringLiteral("gridPriceCtKwh")] = m_cfg.economics.gridPriceCtKwh;
    ec[QStringLiteral("feedInCtKwh")] = m_cfg.economics.feedInCtKwh;
    ec[QStringLiteral("systemCostEur")] = m_cfg.economics.systemCostEur;
    ec[QStringLiteral("commissionDateIso")] = m_cfg.economics.commissionDateIso;
    o[QStringLiteral("economics")] = ec;

    QJsonObject tf;
    tf[QStringLiteral("enabled")] = m_cfg.tariff.enabled;
    tf[QStringLiteral("provider")] = static_cast<int>(m_cfg.tariff.provider);
    tf[QStringLiteral("surchargeCtKwh")] = m_cfg.tariff.surchargeCtKwh;
    tf[QStringLiteral("vatPct")] = m_cfg.tariff.vatPct;
    tf[QStringLiteral("tibberToken")] = m_cfg.tariff.tibberToken;
    tf[QStringLiteral("chargeMaxCt")] = m_cfg.tariff.chargeMaxCt;
    tf[QStringLiteral("chargeTargetSoc")] = m_cfg.tariff.chargeTargetSoc;
    tf[QStringLiteral("chargePowerW")] = m_cfg.tariff.chargePowerW;
    tf[QStringLiteral("holdDischargeEnabled")] = m_cfg.tariff.holdDischargeEnabled;
    tf[QStringLiteral("holdMaxCt")] = m_cfg.tariff.holdMaxCt;
    o[QStringLiteral("tariff")] = tf;

    QFile f(m_cfg.dataDir + QStringLiteral("/server.json"));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errOut) *errOut = f.errorString();
        return false;
    }
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    f.close();
    return true;
}

void ServerApp::applyEnvAndCli(const ServerConfig& cli) {
    // Environment variables override server.json
    const QString envUpstream = qEnvironmentVariable("RCT_UPSTREAM").trimmed();
    if (!envUpstream.isEmpty()) parseHostPort(envUpstream, m_cfg.upstreamHost, m_cfg.upstreamPort);

    const QString envHttpHost = qEnvironmentVariable("RCT_HTTP_HOST").trimmed();
    if (!envHttpHost.isEmpty()) m_cfg.httpHost = envHttpHost;

    if (!qEnvironmentVariableIsEmpty("RCT_HTTP_PORT")) {
        const int p = qEnvironmentVariableIntValue("RCT_HTTP_PORT");
        if (p > 0 && p <= 65535) m_cfg.httpPort = p;
    }
    if (!qEnvironmentVariableIsEmpty("RCT_PROXY_ENABLED")) {
        m_cfg.proxyEnabled = parseEnvBool(qEnvironmentVariable("RCT_PROXY_ENABLED"), m_cfg.proxyEnabled);
    }
    if (!qEnvironmentVariableIsEmpty("RCT_PROXY_PORT")) {
        const int p = qEnvironmentVariableIntValue("RCT_PROXY_PORT");
        if (p > 0 && p <= 65535) m_cfg.proxyPort = p;
    }
    if (!qEnvironmentVariableIsEmpty("RCT_PROXY_READ_ONLY")) {
        m_cfg.proxyReadOnly = parseEnvBool(qEnvironmentVariable("RCT_PROXY_READ_ONLY"), m_cfg.proxyReadOnly);
    }
    const QString envAllow = qEnvironmentVariable("RCT_PROXY_WRITE_ALLOW_IPS").trimmed();
    if (!envAllow.isEmpty()) {
        m_cfg.proxyWriteAllowIps.clear();
        for (const QString& ip : envAllow.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            m_cfg.proxyWriteAllowIps.append(ip.trimmed());
        }
    }
    if (!qEnvironmentVariableIsEmpty("RCT_POLL_MS")) {
        const int ms = qEnvironmentVariableIntValue("RCT_POLL_MS");
        if (ms >= 0) m_cfg.pollIntervalMs = ms;
    }

    // CLI flags have highest priority
    if (!cli.upstreamHost.isEmpty()) {
        m_cfg.upstreamHost = cli.upstreamHost;
        m_cfg.upstreamPort = cli.upstreamPort;
    }
    if (cli.httpPort > 0) m_cfg.httpPort = cli.httpPort;
    if (!cli.httpHost.isEmpty()) m_cfg.httpHost = cli.httpHost;
    if (!cli.proxyEnabled) m_cfg.proxyEnabled = false;
    if (cli.proxyPort > 0) m_cfg.proxyPort = cli.proxyPort;
    if (!cli.webDir.isEmpty()) m_cfg.webDir = cli.webDir;
}

bool ServerApp::start(const ServerConfig& cliOverrides,
                      const QString& envAdminPassword,
                      bool authDisabled,
                      int envRequireAuthRead,
                      QString* errOut) {
    m_cfg = ServerConfig{};
    if (!cliOverrides.dataDir.isEmpty()) {
        m_cfg.dataDir = cliOverrides.dataDir;
    } else if (!qEnvironmentVariableIsEmpty("RCT_DATA_DIR")) {
        m_cfg.dataDir = qEnvironmentVariable("RCT_DATA_DIR").trimmed();
    } else {
        m_cfg.dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (m_cfg.dataDir.isEmpty()) {
            m_cfg.dataDir = QDir::homePath() + QStringLiteral("/.local/share/openrct-server");
        }
    }
    QDir().mkpath(m_cfg.dataDir);
    qputenv("RCT_DATA_DIR", m_cfg.dataDir.toUtf8());

    loadConfigFile();
    applyEnvAndCli(cliOverrides);

    m_auth.init(m_cfg.dataDir, envAdminPassword, authDisabled, envRequireAuthRead);
    if (!m_archive.open(m_cfg.dataDir + QStringLiteral("/archive.db"))) {
        appendLog(QStringLiteral("WARN"), QStringLiteral("SQLite-Archiv konnte nicht geöffnet werden: %1").arg(m_archive.lastError()));
    }

    wireSignals();
    registerRoutes();

    m_http.setStaticRoot(m_cfg.webDir, QStringLiteral(":/web"));
    m_http.setSseEndpoint(QStringLiteral("/api/events"), [this](const HttpRequest& req) {
        return m_auth.canRead(sessionToken(req));
    });

    QString httpErr;
    if (!m_http.listen(m_cfg.httpHost, static_cast<quint16>(m_cfg.httpPort), &httpErr)) {
        const QString msg = QStringLiteral("HTTP-Server konnte Port %1 nicht öffnen: %2").arg(m_cfg.httpPort).arg(httpErr);
        if (errOut) *errOut = msg;
        return false;
    }

    startProxyAndController();

    if (m_cfg.tariff.enabled) {
        m_tariffTimer.start();
        m_tariff.fetchPrices(m_cfg.tariff);
    }

    appendLog(QStringLiteral("INFO"),
              QStringLiteral("openrct-server gestartet: Web-UI http://%1:%2 | Upstream %3 | Proxy %4 | Auth %5")
                  .arg(m_cfg.httpHost)
                  .arg(m_http.serverPort())
                  .arg(m_cfg.upstreamHost.isEmpty()
                           ? QStringLiteral("(nicht konfiguriert)")
                           : QStringLiteral("%1:%2").arg(m_cfg.upstreamHost).arg(m_cfg.upstreamPort))
                  .arg(m_proxy.isRunning()
                           ? QStringLiteral("aktiv (:%1)").arg(m_proxy.boundPort())
                           : QStringLiteral("aus"))
                  .arg(m_auth.authDisabled()
                           ? QStringLiteral("deaktiviert")
                           : (m_auth.needsSetup() ? QStringLiteral("Ersteinrichtung offen") : QStringLiteral("aktiv"))));

    return true;
}

void ServerApp::stop() {
    m_tariffTimer.stop();
    m_postWritePollTimer.stop();
    m_http.close();
    m_controller.setPollingPaused(true);
    m_proxy.stop();
    m_archive.close();
}

void ServerApp::startProxyAndController() {
    m_proxy.stop();

    if (m_cfg.upstreamHost.isEmpty()) {
        m_controller.setPollingPaused(true);
        return;
    }

    if (m_cfg.proxyEnabled) {
        ProxyConfig pcfg;
        pcfg.upstreamHost = m_cfg.upstreamHost;
        pcfg.upstreamPort = m_cfg.upstreamPort;
        pcfg.listenAddress = QStringLiteral("0.0.0.0");
        pcfg.listenPort = m_cfg.proxyPort;
        pcfg.liveCacheMs = m_cfg.liveCacheMs;
        pcfg.slowCacheMs = m_cfg.slowCacheMs;
        pcfg.readOnly = m_cfg.proxyReadOnly;
        pcfg.writeAllowIps = m_cfg.proxyWriteAllowIps;
        // Local web server writes are gated by AuthManager; always allow loopback
        if (!pcfg.writeAllowIps.contains(QStringLiteral("127.0.0.1"))) {
            pcfg.writeAllowIps.append(QStringLiteral("127.0.0.1"));
        }
        if (!pcfg.writeAllowIps.contains(QStringLiteral("::1"))) {
            pcfg.writeAllowIps.append(QStringLiteral("::1"));
        }

        QString proxyErr;
        if (m_proxy.start(pcfg, &proxyErr)) {
            m_controller.setTarget(QStringLiteral("127.0.0.1"), m_proxy.boundPort());
        } else {
            appendLog(QStringLiteral("WARN"),
                      QStringLiteral("Proxy-Start fehlgeschlagen (%1), verbinde direkt zum Wechselrichter.").arg(proxyErr));
            m_controller.setTarget(m_cfg.upstreamHost, m_cfg.upstreamPort);
        }
    } else {
        m_controller.setTarget(m_cfg.upstreamHost, m_cfg.upstreamPort);
    }

    m_controller.setPollingIntervalMs(m_cfg.pollIntervalMs);
    m_controller.setPollingPaused(m_cfg.pollIntervalMs <= 0);
    m_controller.requestImmediatePoll(true, true);
}

void ServerApp::wireSignals() {
    connect(&m_proxy, &RctProxyServer::statsUpdated, this, [this](const ProxyStats& st) {
        m_lastProxyStats = st;
        m_http.broadcastEvent(QStringLiteral("proxy"), compactJson(JsonSerializer::proxyStatsToJson(st)));
    });
    connect(&m_proxy, &RctProxyServer::logMessage, this, &ServerApp::appendLog);

    connect(&m_controller, &RctController::logMessage, this, &ServerApp::appendLog);
    connect(&m_controller, &RctController::connectionError, this, [this](const QString& err) {
        m_lastError = err;
        appendLog(QStringLiteral("ERROR"), err);
    });

    connect(&m_controller, &RctController::telemetryUpdated, this, [this](const TelemetrySnapshot& s) {
        m_lastSnap = s;
        m_lastError.clear();

        PowerPoint pt;
        pt.timestampMs = s.updatedAtMs > 0 ? s.updatedAtMs : QDateTime::currentMSecsSinceEpoch();
        pt.pvWatts = s.pvTotalPower();
        pt.loadWatts = s.loadPowerSum;
        pt.batteryWatts = s.batteryPower;
        pt.gridWatts = s.gridPowerSum;
        m_powerHistory.append(pt);
        if (m_powerHistory.size() > kMaxPowerHistory) {
            m_powerHistory.remove(0, m_powerHistory.size() - kMaxPowerHistory);
        }

        if (m_archive.isOpen()) {
            m_archive.recordSnapshot(s, m_cfg.economics, 300);
        }

        QJsonObject payload = JsonSerializer::telemetryToJson(s);
        m_http.broadcastEvent(QStringLiteral("telemetry"), compactJson(payload));
        maybeRunTariffAutomation();
    });

    connect(&m_controller, &RctController::writeCompleted, this,
            [this](quint32 oid, bool ok, const QString& message, const QVariant& verifiedValue) {
                QJsonObject o;
                o[QStringLiteral("oid")] = JsonSerializer::oidHex(oid);
                o[QStringLiteral("ok")] = ok;
                o[QStringLiteral("message")] = message;
                o[QStringLiteral("verifiedValue")] = JsonSerializer::variantToJson(verifiedValue);
                m_http.broadcastEvent(QStringLiteral("write"), compactJson(o));
                appendLog(ok ? QStringLiteral("INFO") : QStringLiteral("WARN"), message);
                if (ok) m_postWritePollTimer.start();
            });

    connect(&m_controller, &RctController::batchWriteCompleted, this,
            [this](bool allOk, const QString& summary) {
                QJsonObject o;
                o[QStringLiteral("ok")] = allOk;
                o[QStringLiteral("summary")] = summary;
                m_http.broadcastEvent(QStringLiteral("batchWrite"), compactJson(o));
                appendLog(allOk ? QStringLiteral("INFO") : QStringLiteral("WARN"), summary);
                m_postWritePollTimer.start();
            });

    connect(&m_controller, &RctController::oidsRead, this,
            [this](const QVector<OidReadResult>& results) {
                m_lastOidResults = results;
                QJsonObject o;
                o[QStringLiteral("results")] = JsonSerializer::oidResultsToJson(results);
                m_http.broadcastEvent(QStringLiteral("oidsRead"), compactJson(o));
            });

    connect(&m_controller, &RctController::configSnapshotCaptured, this,
            [this](const ConfigSnapshot& snap, const QString& error) {
                QJsonObject o;
                if (!error.isEmpty()) {
                    o[QStringLiteral("ok")] = false;
                    o[QStringLiteral("error")] = error;
                } else {
                    QString savedPath;
                    const bool ok = SnapshotManager::saveSnapshot(snap, &savedPath);
                    o[QStringLiteral("ok")] = ok;
                    o[QStringLiteral("filePath")] = savedPath;
                    o[QStringLiteral("label")] = snap.label;
                    o[QStringLiteral("entryCount")] = snap.entries.size();
                    appendLog(ok ? QStringLiteral("INFO") : QStringLiteral("ERROR"),
                              ok ? QStringLiteral("Snapshot gespeichert: %1").arg(savedPath)
                                 : QStringLiteral("Snapshot konnte nicht gespeichert werden."));
                }
                m_http.broadcastEvent(QStringLiteral("snapshot"), compactJson(o));
            });

    connect(&m_controller, &RctController::flashSaveCompleted, this,
            [this](bool ok, const QString& message) {
                QJsonObject o;
                o[QStringLiteral("ok")] = ok;
                o[QStringLiteral("message")] = message;
                m_http.broadcastEvent(QStringLiteral("flash"), compactJson(o));
                appendLog(ok ? QStringLiteral("INFO") : QStringLiteral("ERROR"), message);
            });

    connect(&m_controller, &RctController::eventLogReady, this,
            [this](const QVector<EventLogEntry>& entries, const QString& error) {
                if (error.isEmpty()) {
                    m_lastEventLog = m_appendEventLog
                        ? RctProtocol::mergeEventLog(m_lastEventLog, entries)
                        : entries;
                }
                m_appendEventLog = false;
                QJsonObject o;
                o[QStringLiteral("ok")] = error.isEmpty();
                o[QStringLiteral("error")] = error;
                o[QStringLiteral("entries")] = JsonSerializer::eventLogToJson(m_lastEventLog);
                m_http.broadcastEvent(QStringLiteral("events"), compactJson(o));
            });

    connect(&m_controller, &RctController::timeseriesReady, this,
            [this](quint32 loggerOid, const QVector<TimeseriesPoint>& pts, const QString& error) {
                if (error.isEmpty()) {
                    m_lastTsOid = loggerOid;
                    m_lastTimeseries = pts;
                }
                QJsonObject o;
                o[QStringLiteral("ok")] = error.isEmpty();
                o[QStringLiteral("oid")] = JsonSerializer::oidHex(loggerOid);
                o[QStringLiteral("error")] = error;
                o[QStringLiteral("points")] = JsonSerializer::timeseriesToJson(pts);
                m_http.broadcastEvent(QStringLiteral("timeseries"), compactJson(o));
            });

    connect(&m_controller, &RctController::lanDiscoveryFinished, this,
            [this](const QVector<DiscoveredInverter>& devices) {
                m_lastDiscovered = devices;
                QJsonObject o;
                o[QStringLiteral("devices")] = JsonSerializer::discoveredToJson(devices);
                m_http.broadcastEvent(QStringLiteral("lanScan"), compactJson(o));
            });

    connect(&m_tariff, &TariffManager::pricesUpdated, this,
            [this](const QVector<TariffPriceSlot>& priceSlots, const QString& error) {
                m_lastTariffError = error;
                m_lastTariffSlots = priceSlots;
                QJsonObject o;
                o[QStringLiteral("ok")] = error.isEmpty();
                o[QStringLiteral("error")] = error;
                o[QStringLiteral("slots")] = JsonSerializer::tariffSlotsToJson(m_lastTariffSlots);
                m_http.broadcastEvent(QStringLiteral("tariff"), compactJson(o));
                maybeRunTariffAutomation();
            });
}

void ServerApp::appendLog(const QString& level, const QString& message) {
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    m_logs.append(ServerLogLine{nowMs, level, message});
    if (m_logs.size() > kMaxLogs) {
        m_logs.remove(0, m_logs.size() - kMaxLogs);
    }
    std::cout << QDateTime::fromMSecsSinceEpoch(nowMs).toString(Qt::ISODate).toStdString()
              << " [" << level.toStdString() << "] "
              << message.toStdString() << std::endl;

    QJsonObject o;
    o[QStringLiteral("t")] = nowMs;
    o[QStringLiteral("level")] = level;
    o[QStringLiteral("message")] = message;
    m_http.broadcastEvent(QStringLiteral("log"), compactJson(o));
}

QString ServerApp::sessionToken(const HttpRequest& req) const {
    return req.cookie(QString::fromLatin1(kSessionCookieName));
}

QPair<QByteArray, QByteArray> ServerApp::makeSessionCookieHeader(const QString& token, int maxAgeSec) const {
    const QByteArray val = QByteArray(kSessionCookieName) + "=" + token.toLatin1()
        + "; Path=/; HttpOnly; SameSite=Lax; Max-Age=" + QByteArray::number(maxAgeSec);
    return {QByteArray("Set-Cookie"), val};
}

HttpResponse ServerApp::requireRead(const HttpRequest& req) const {
    if (!m_auth.canRead(sessionToken(req))) {
        return HttpResponse::error(401, QStringLiteral("Anmeldung erforderlich."));
    }
    return HttpResponse{200, {}, {}, {}};
}

HttpResponse ServerApp::requireWrite(const HttpRequest& req) const {
    if (!m_auth.canWrite(sessionToken(req))) {
        return HttpResponse::error(401, QStringLiteral("Schreibzugriff erfordert Anmeldung."));
    }
    return HttpResponse{200, {}, {}, {}};
}

AccessRole ServerApp::currentRole(const HttpRequest& req) const {
    return m_auth.sessionRole(sessionToken(req));
}

void ServerApp::maybeRunTariffAutomation() {
    if (!m_cfg.tariff.enabled || m_lastTariffSlots.isEmpty() || !m_lastSnap.valid) return;
    const qint64 nowSec = QDateTime::currentSecsSinceEpoch();
    if (nowSec - m_lastTariffActEpoch < 120) return;

    const TariffDecision dec = TariffManager::evaluateAutomation(m_cfg.tariff, m_lastTariffSlots, m_lastSnap, nowSec);
    m_lastTariffDecision = dec.reason;
    if (dec.action == TariffAction::None || dec.writes.isEmpty()) return;

    m_lastTariffActEpoch = nowSec;
    appendLog(QStringLiteral("INFO"), QStringLiteral("Tarif-Automatik: %1").arg(dec.reason));
    m_controller.requestWriteBatch(dec.writes, AccessRole::Installer);
}

QJsonObject ServerApp::buildAuthStatusJson(const HttpRequest& req) const {
    const QString tok = sessionToken(req);
    const bool authenticated = m_auth.authDisabled() || m_auth.validateSession(tok);
    const AccessRole role = m_auth.sessionRole(tok);

    QJsonObject o;
    o[QStringLiteral("authDisabled")] = m_auth.authDisabled();
    o[QStringLiteral("needsSetup")] = m_auth.needsSetup();
    o[QStringLiteral("requireAuthRead")] = m_auth.requireAuthRead();
    o[QStringLiteral("authenticated")] = authenticated;
    o[QStringLiteral("canRead")] = m_auth.canRead(tok);
    o[QStringLiteral("canWrite")] = m_auth.canWrite(tok);
    o[QStringLiteral("role")] = static_cast<int>(role);
    o[QStringLiteral("roleName")] = accessRoleName(role);
    return o;
}

QJsonObject ServerApp::buildServerConfigJson() const {
    QJsonObject o;
    o[QStringLiteral("upstreamHost")] = m_cfg.upstreamHost;
    o[QStringLiteral("upstreamPort")] = m_cfg.upstreamPort;
    o[QStringLiteral("httpHost")] = m_cfg.httpHost;
    o[QStringLiteral("httpPort")] = m_http.isListening() ? m_http.serverPort() : m_cfg.httpPort;
    o[QStringLiteral("proxyEnabled")] = m_cfg.proxyEnabled;
    o[QStringLiteral("proxyPort")] = m_cfg.proxyPort;
    o[QStringLiteral("proxyReadOnly")] = m_cfg.proxyReadOnly;
    o[QStringLiteral("liveCacheMs")] = m_cfg.liveCacheMs;
    o[QStringLiteral("slowCacheMs")] = m_cfg.slowCacheMs;
    o[QStringLiteral("pollIntervalMs")] = m_cfg.pollIntervalMs;
    o[QStringLiteral("dataDir")] = m_cfg.dataDir;
    QJsonArray allowArr;
    for (const QString& ip : m_cfg.proxyWriteAllowIps) allowArr.append(ip);
    o[QStringLiteral("proxyWriteAllowIps")] = allowArr;
    return o;
}

QJsonObject ServerApp::buildStateJson(const HttpRequest& req) const {
    QJsonObject o;
    o[QStringLiteral("version")] = QStringLiteral("2.0.0");
    o[QStringLiteral("serverTimeMs")] = QDateTime::currentMSecsSinceEpoch();
    o[QStringLiteral("auth")] = buildAuthStatusJson(req);
    o[QStringLiteral("config")] = buildServerConfigJson();
    o[QStringLiteral("lastError")] = m_lastError;
    o[QStringLiteral("telemetry")] = JsonSerializer::telemetryToJson(m_lastSnap);
    o[QStringLiteral("powerHistory")] = JsonSerializer::powerHistoryToJson(m_powerHistory);
    o[QStringLiteral("proxy")] = JsonSerializer::proxyStatsToJson(m_proxy.stats());

    QJsonObject tariff;
    tariff[QStringLiteral("config")] = JsonSerializer::tariffConfigToJson(m_cfg.tariff);
    tariff[QStringLiteral("slots")] = JsonSerializer::tariffSlotsToJson(m_lastTariffSlots);
    tariff[QStringLiteral("error")] = m_lastTariffError;
    tariff[QStringLiteral("decision")] = m_lastTariffDecision;
    o[QStringLiteral("tariff")] = tariff;

    const EconomicsSummary totalEcon = HealthReportGenerator::computeEconomics(
        m_lastSnap.eAcTotal, m_lastSnap.eLoadTotal, m_lastSnap.eGridLoadTotal,
        m_lastSnap.eGridFeedTotal, m_lastSnap.batteryUsedKwh, m_lastSnap.batteryEfficiencyPct, m_cfg.economics);
    const EconomicsSummary yearEcon = HealthReportGenerator::computeEconomics(
        m_lastSnap.eAcYear, m_lastSnap.eLoadYear, m_lastSnap.eGridLoadYear,
        m_lastSnap.eGridFeedYear, 0.0, m_lastSnap.batteryEfficiencyPct, m_cfg.economics);
    o[QStringLiteral("economics")] = JsonSerializer::economicsToJson(m_cfg.economics, totalEcon, yearEcon);

    QJsonArray logArr;
    for (const auto& l : m_logs) {
        QJsonObject lo;
        lo[QStringLiteral("t")] = l.tsMs;
        lo[QStringLiteral("level")] = l.level;
        lo[QStringLiteral("message")] = l.message;
        logArr.append(lo);
    }
    o[QStringLiteral("logs")] = logArr;
    o[QStringLiteral("eventLog")] = JsonSerializer::eventLogToJson(m_lastEventLog);
    o[QStringLiteral("discovered")] = JsonSerializer::discoveredToJson(m_lastDiscovered);
    return o;
}

void ServerApp::registerRoutes() {
    // Health (always open)
    m_http.route(QStringLiteral("GET"), QStringLiteral("/api/health"), [this](const HttpRequest&) {
        QJsonObject o;
        o[QStringLiteral("ok")] = true;
        o[QStringLiteral("version")] = QStringLiteral("2.0.0");
        o[QStringLiteral("proxyRunning")] = m_proxy.isRunning();
        o[QStringLiteral("telemetryValid")] = m_lastSnap.valid;
        return HttpResponse::jsonObj(200, o);
    });

    // Auth endpoints
    m_http.route(QStringLiteral("GET"), QStringLiteral("/api/auth/status"), [this](const HttpRequest& req) {
        return HttpResponse::jsonObj(200, buildAuthStatusJson(req));
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/auth/setup"), [this](const HttpRequest& req) {
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));
        const QString pw = body.value(QStringLiteral("password")).toString();
        QString err;
        const QString token = m_auth.setupInitialPassword(pw, &err);
        if (token.isEmpty()) return HttpResponse::error(400, err);
        QJsonObject o;
        o[QStringLiteral("ok")] = true;
        o[QStringLiteral("role")] = 0;
        HttpResponse res = HttpResponse::jsonObj(200, o);
        res.extraHeaders.append(makeSessionCookieHeader(token, static_cast<int>(AuthManager::kSessionTtlSec)));
        appendLog(QStringLiteral("INFO"), QStringLiteral("Admin-Passwort wurde im Browser eingerichtet."));
        return res;
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/auth/login"), [this](const HttpRequest& req) {
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));
        const QString pw = body.value(QStringLiteral("password")).toString();
        QString err;
        const QString token = m_auth.login(pw, &err);
        if (token.isEmpty()) return HttpResponse::error(401, err);
        QJsonObject o;
        o[QStringLiteral("ok")] = true;
        o[QStringLiteral("role")] = static_cast<int>(AccessRole::User);
        HttpResponse res = HttpResponse::jsonObj(200, o);
        res.extraHeaders.append(makeSessionCookieHeader(token, static_cast<int>(AuthManager::kSessionTtlSec)));
        return res;
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/auth/logout"), [this](const HttpRequest& req) {
        m_auth.logout(sessionToken(req));
        QJsonObject o;
        o[QStringLiteral("ok")] = true;
        HttpResponse res = HttpResponse::jsonObj(200, o);
        res.extraHeaders.append(makeSessionCookieHeader(QString(), 0));
        return res;
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/auth/password"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));
        QString err;
        if (!m_auth.changePassword(body.value(QStringLiteral("oldPassword")).toString(),
                                   body.value(QStringLiteral("newPassword")).toString(), &err)) {
            return HttpResponse::error(400, err);
        }
        const QString newToken = m_auth.login(body.value(QStringLiteral("newPassword")).toString());
        QJsonObject o;
        o[QStringLiteral("ok")] = true;
        HttpResponse res = HttpResponse::jsonObj(200, o);
        if (!newToken.isEmpty()) {
            res.extraHeaders.append(makeSessionCookieHeader(newToken, static_cast<int>(AuthManager::kSessionTtlSec)));
        }
        appendLog(QStringLiteral("INFO"), QStringLiteral("Admin-Passwort geändert."));
        return res;
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/auth/role"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));
        const int r = body.value(QStringLiteral("role")).toInt(0);
        if (r < 0 || r > 2) return HttpResponse::error(400, QStringLiteral("Ungültige Rolle."));
        const auto role = static_cast<AccessRole>(r);
        if (!m_auth.setSessionRole(sessionToken(req), role)) {
            return HttpResponse::error(401, QStringLiteral("Ungültige Sitzung."));
        }
        QJsonObject o;
        o[QStringLiteral("ok")] = true;
        o[QStringLiteral("role")] = r;
        o[QStringLiteral("roleName")] = accessRoleName(role);
        return HttpResponse::jsonObj(200, o);
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/auth/settings"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));
        if (body.contains(QStringLiteral("requireAuthRead"))) {
            QString err;
            if (!m_auth.setRequireAuthRead(body.value(QStringLiteral("requireAuthRead")).toBool(false), &err)) {
                return HttpResponse::error(500, err);
            }
        }
        return HttpResponse::jsonObj(200, buildAuthStatusJson(req));
    });

    // Read endpoints
    m_http.route(QStringLiteral("GET"), QStringLiteral("/api/state"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireRead(req);
        if (authRes.status != 200) return authRes;
        return HttpResponse::jsonObj(200, buildStateJson(req));
    });

    m_http.route(QStringLiteral("GET"), QStringLiteral("/api/registry"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireRead(req);
        if (authRes.status != 200) return authRes;
        QJsonObject o;
        o[QStringLiteral("oids")] = JsonSerializer::registryToJson();
        return HttpResponse::jsonObj(200, o);
    });

    m_http.route(QStringLiteral("GET"), QStringLiteral("/api/proxy"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireRead(req);
        if (authRes.status != 200) return authRes;
        QJsonObject o = JsonSerializer::proxyStatsToJson(m_proxy.stats());
        o[QStringLiteral("enabled")] = m_cfg.proxyEnabled;
        o[QStringLiteral("readOnly")] = m_cfg.proxyReadOnly;
        return HttpResponse::jsonObj(200, o);
    });

    m_http.route(QStringLiteral("GET"), QStringLiteral("/api/archive/summary"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireRead(req);
        if (authRes.status != 200) return authRes;
        QJsonObject o;
        o[QStringLiteral("open")] = m_archive.isOpen();
        o[QStringLiteral("dbPath")] = m_archive.dbPath();
        QFileInfo fi(m_archive.dbPath());
        o[QStringLiteral("sizeBytes")] = fi.exists() ? fi.size() : 0;
        o[QStringLiteral("samples")] = m_archive.totalSampleCount();
        QJsonArray yrs;
        for (int y : m_archive.availableYears()) yrs.append(y);
        o[QStringLiteral("years")] = yrs;
        o[QStringLiteral("daily")] = JsonSerializer::archiveDailyToJson(m_archive.queryDaily());
        o[QStringLiteral("monthly")] = JsonSerializer::archiveMonthlyToJson(m_archive.queryMonthly());
        return HttpResponse::jsonObj(200, o);
    });

    m_http.route(QStringLiteral("GET"), QStringLiteral("/api/archive/export.csv"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireRead(req);
        if (authRes.status != 200) return authRes;
        const QString tmp = m_cfg.dataDir + QStringLiteral("/export_tmp.csv");
        if (!m_archive.exportDailyCsv(tmp)) {
            return HttpResponse::error(500, QStringLiteral("CSV-Export fehlgeschlagen."));
        }
        QFile f(tmp);
        if (!f.open(QIODevice::ReadOnly)) return HttpResponse::error(500, QStringLiteral("CSV konnte nicht gelesen werden."));
        const QByteArray csv = f.readAll();
        f.close();
        f.remove();
        HttpResponse res = HttpResponse::bytes(200, csv, QStringLiteral("text/csv; charset=utf-8"));
        res.extraHeaders.append({QByteArray("Content-Disposition"), QByteArray("attachment; filename=\"rct-archive.csv\"")});
        return res;
    });

    m_http.route(QStringLiteral("GET"), QStringLiteral("/api/report.html"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireRead(req);
        if (authRes.status != 200) return authRes;
        const QString html = HealthReportGenerator::buildHtmlReport(m_lastSnap, m_cfg.economics);
        return HttpResponse::text(200, html, QStringLiteral("text/html; charset=utf-8"));
    });

    m_http.route(QStringLiteral("GET"), QStringLiteral("/api/backups"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireRead(req);
        if (authRes.status != 200) return authRes;
        QJsonObject o;
        o[QStringLiteral("backups")] = JsonSerializer::backupsToJson(ConfigBackupManager::listBackups());
        return HttpResponse::jsonObj(200, o);
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/backups/restore"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));
        const QString filePath = body.value(QStringLiteral("filePath")).toString();
        if (filePath.isEmpty()) return HttpResponse::error(400, QStringLiteral("Dateipfad fehlt."));

        const auto list = ConfigBackupManager::listBackups();
        bool found = false;
        BackupRecord rec;
        for (const auto& item : list) {
            if (item.filePath == filePath) {
                rec = item;
                found = true;
                break;
            }
        }
        if (!found) return HttpResponse::error(404, QStringLiteral("Backup-Eintrag nicht gefunden."));
        if (!rec.oldValue.isValid() || rec.oldValue.isNull()) {
            return HttpResponse::error(400, QStringLiteral("Backup enthält keinen wiederherstellbaren Alt-Wert."));
        }

        const AccessRole role = currentRole(req);
        m_controller.requestWriteParameter(rec.oid, rec.oldValue, role);
        appendLog(QStringLiteral("INFO"),
                  QStringLiteral("Backup-Rollback angefordert: %1 → %2").arg(rec.oidName, rec.oldDisplay));

        QJsonObject o;
        o[QStringLiteral("ok")] = true;
        o[QStringLiteral("oid")] = JsonSerializer::oidHex(rec.oid);
        o[QStringLiteral("oidName")] = rec.oidName;
        o[QStringLiteral("oldDisplay")] = rec.oldDisplay;
        return HttpResponse::jsonObj(200, o);
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/backups/delete"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));

        if (body.value(QStringLiteral("all")).toBool(false)) {
            int deleted = 0;
            QDir dir(ConfigBackupManager::backupDir());
            const QFileInfoList files = dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files);
            for (const QFileInfo& fi : files) {
                if (QFile::remove(fi.absoluteFilePath())) ++deleted;
            }
            appendLog(QStringLiteral("INFO"), QStringLiteral("Vor-Schreib-Backups geleert (%1 Dateien).").arg(deleted));
            return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("deleted"), deleted}});
        }

        const QString filePath = body.value(QStringLiteral("filePath")).toString();
        if (filePath.isEmpty()) return HttpResponse::error(400, QStringLiteral("Dateipfad fehlt."));

        const auto list = ConfigBackupManager::listBackups();
        bool found = false;
        for (const auto& item : list) {
            if (item.filePath == filePath) { found = true; break; }
        }
        if (!found) return HttpResponse::error(404, QStringLiteral("Backup-Eintrag nicht gefunden."));
        if (!QFile::remove(filePath)) {
            return HttpResponse::error(500, QStringLiteral("Backup-Datei konnte nicht gelöscht werden."));
        }
        return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("deleted"), 1}});
    });

    m_http.route(QStringLiteral("GET"), QStringLiteral("/api/snapshots"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireRead(req);
        if (authRes.status != 200) return authRes;
        QJsonObject o;
        o[QStringLiteral("snapshots")] = JsonSerializer::snapshotsToJson(SnapshotManager::listSnapshots());
        return HttpResponse::jsonObj(200, o);
    });

    m_http.route(QStringLiteral("GET"), QStringLiteral("/api/snapshots/diff"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireRead(req);
        if (authRes.status != 200) return authRes;
        const QString pathA = req.query.value(QStringLiteral("a"));
        const QString pathB = req.query.value(QStringLiteral("b"));
        const bool onlyChanged = req.query.value(QStringLiteral("onlyChanged")) == QStringLiteral("1");
        const auto a = SnapshotManager::loadSnapshot(pathA);
        const auto b = SnapshotManager::loadSnapshot(pathB);
        if (!a || !b) return HttpResponse::error(404, QStringLiteral("Snapshot nicht gefunden."));
        QJsonObject o;
        o[QStringLiteral("rows")] = JsonSerializer::snapshotDiffToJson(SnapshotManager::diffSnapshots(*a, *b, onlyChanged));
        return HttpResponse::jsonObj(200, o);
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/snapshots/restore"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));
        const QString filePath = body.value(QStringLiteral("filePath")).toString();
        bool oidOk = false;
        const quint32 targetOid = parseOidParam(body.value(QStringLiteral("oid")).toString(), &oidOk);
        if (filePath.isEmpty() || !oidOk) {
            return HttpResponse::error(400, QStringLiteral("filePath und gültige OID erforderlich."));
        }

        const auto list = SnapshotManager::listSnapshots();
        bool allowed = false;
        for (const auto& s : list) {
            if (s.filePath == filePath) { allowed = true; break; }
        }
        if (!allowed) return HttpResponse::error(404, QStringLiteral("Snapshot nicht gefunden."));

        const auto snap = SnapshotManager::loadSnapshot(filePath);
        if (!snap) return HttpResponse::error(404, QStringLiteral("Snapshot konnte nicht geladen werden."));

        for (const auto& e : snap->entries) {
            if (e.oid == targetOid) {
                m_controller.requestWriteParameter(e.oid, e.value, currentRole(req));
                appendLog(QStringLiteral("INFO"),
                          QStringLiteral("Snapshot-Rollback angefordert: %1 → %2").arg(e.name, e.displayText));
                QJsonObject o;
                o[QStringLiteral("ok")] = true;
                o[QStringLiteral("oid")] = JsonSerializer::oidHex(e.oid);
                o[QStringLiteral("name")] = e.name;
                o[QStringLiteral("display")] = e.displayText;
                return HttpResponse::jsonObj(200, o);
            }
        }
        return HttpResponse::error(404, QStringLiteral("OID nicht im Snapshot enthalten."));
    });

    // Read trigger endpoints
    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/poll"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireRead(req);
        if (authRes.status != 200) return authRes;
        const QJsonObject body = req.jsonBody();
        const bool slow = body.value(QStringLiteral("includeSlow")).toBool(true);
        const bool cells = body.value(QStringLiteral("includeLiveCells")).toBool(false);
        m_controller.requestImmediatePoll(slow, cells);
        return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}});
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/oids/read"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireRead(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));
        QVector<quint32> oids;
        for (const auto& v : body.value(QStringLiteral("oids")).toArray()) {
            bool oidOk = false;
            const quint32 id = parseOidParam(v.toString(), &oidOk);
            if (oidOk) oids.append(id);
        }
        if (oids.isEmpty()) return HttpResponse::error(400, QStringLiteral("Keine gültigen OIDs angegeben."));
        m_controller.requestReadOids(oids);
        return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}});
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/history/events"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireRead(req);
        if (authRes.status != 200) return authRes;
        const QJsonObject body = req.jsonBody();
        const bool append = body.value(QStringLiteral("append")).toBool(false);
        qint64 endSec = static_cast<qint64>(body.value(QStringLiteral("endEpochSec")).toDouble(0.0));
        if (endSec <= 0) {
            const QDateTime nowLocal = QDateTime::currentDateTime();
            endSec = nowLocal.toSecsSinceEpoch() + nowLocal.offsetFromUtc() + 3600;
        }
        m_appendEventLog = append;
        m_controller.requestEventLog(endSec);
        return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}});
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/history/timeseries"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireRead(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));
        bool oidOk = false;
        quint32 loggerOid = 0;
        const QString oidName = body.value(QStringLiteral("oidName")).toString().trimmed();
        if (!oidName.isEmpty()) {
            if (const RctOidInfo* info = findOidByName(oidName)) {
                loggerOid = info->id;
                oidOk = true;
            }
        } else {
            loggerOid = parseOidParam(body.value(QStringLiteral("oid")).toString(), &oidOk);
        }
        if (!oidOk) return HttpResponse::error(400, QStringLiteral("Ungültige Logger-OID."));
        const qint64 endSec = static_cast<qint64>(body.value(QStringLiteral("endEpochSec")).toDouble(0.0));
        m_controller.requestTimeseries(loggerOid, endSec > 0 ? endSec : QDateTime::currentSecsSinceEpoch());
        return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("oid"), JsonSerializer::oidHex(loggerOid)}});
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/tariff/refresh"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireRead(req);
        if (authRes.status != 200) return authRes;
        m_tariff.fetchPrices(m_cfg.tariff);
        return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}});
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/lan-scan"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireRead(req);
        if (authRes.status != 200) return authRes;
        m_controller.requestLanDiscovery();
        return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}});
    });

    // Write endpoints (protected by AuthManager)
    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/write"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));
        bool oidOk = false;
        const quint32 oid = parseOidParam(body.value(QStringLiteral("oid")).toString(), &oidOk);
        if (!oidOk) return HttpResponse::error(400, QStringLiteral("Ungültige OID."));
        QString err;
        const QVariant val = JsonSerializer::jsonToOidValue(oid, body.value(QStringLiteral("value")), &err);
        if (!err.isEmpty()) return HttpResponse::error(400, err);
        const AccessRole role = currentRole(req);
        m_controller.requestWriteParameter(oid, val, role);
        return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}});
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/write-batch"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));
        const AccessRole role = currentRole(req);
        QVector<BatchWriteItem> items;
        for (const auto& v : body.value(QStringLiteral("items")).toArray()) {
            const QJsonObject io = v.toObject();
            bool oidOk = false;
            const quint32 oid = parseOidParam(io.value(QStringLiteral("oid")).toString(), &oidOk);
            if (!oidOk) continue;
            QString err;
            const QVariant val = JsonSerializer::jsonToOidValue(oid, io.value(QStringLiteral("value")), &err);
            if (!err.isEmpty()) return HttpResponse::error(400, err);
            items.append(BatchWriteItem{oid, val, io.value(QStringLiteral("currentDisplay")).toString()});
        }
        if (items.isEmpty()) return HttpResponse::error(400, QStringLiteral("Keine gültigen Parameter im Batch."));
        m_controller.requestWriteBatch(items, role);
        return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}});
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/preset"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));
        const QString id = body.value(QStringLiteral("id")).toString();

        const QString socMinDisp = QStringLiteral("%1 %").arg(m_lastSnap.batterySocMinPct, 0, 'f', 0);
        const QString socMaxDisp = QStringLiteral("%1 %").arg(m_lastSnap.batterySocMaxPct, 0, 'f', 0);
        const QString stratDisp = QStringLiteral("%1 (%2)").arg(m_lastSnap.socStrategyLabel).arg(m_lastSnap.socStrategyCode);
        const QString extDisp = QStringLiteral("%1 W").arg(m_lastSnap.batteryPowerExternW, 0, 'f', 0);
        const QString gridDisp = m_lastSnap.useGridPowerEnable ? QStringLiteral("true") : QStringLiteral("false");

        QVector<BatchWriteItem> items;
        AccessRole role = AccessRole::User;
        if (id == QStringLiteral("summer")) {
            items.append({kOidSocMin, 0.07, socMinDisp});
            items.append({kOidSocMax, 0.97, socMaxDisp});
            if (m_lastSnap.socStrategyCode == 2 || std::abs(m_lastSnap.batteryPowerExternW) > 1.0f) {
                items.append({kOidBatPowerExtern, 0.0, extDisp});
            }
            items.append({kOidSocStrategy, 4, stratDisp});
            items.append({kOidUseGridPower, false, gridDisp});
        } else if (id == QStringLiteral("winter")) {
            items.append({kOidSocMin, 0.15, socMinDisp});
            items.append({kOidSocMax, 0.97, socMaxDisp});
            if (m_lastSnap.socStrategyCode == 2 || std::abs(m_lastSnap.batteryPowerExternW) > 1.0f) {
                items.append({kOidBatPowerExtern, 0.0, extDisp});
            }
            items.append({kOidSocStrategy, 4, stratDisp});
        } else if (id == QStringLiteral("wallbox_hold")) {
            items.append({kOidSocStrategy, 2, stratDisp});
            items.append({kOidBatPowerExtern, 0.0, extDisp});
        } else if (id == QStringLiteral("backup_80")) {
            items.append({kOidSocMin, 0.80, socMinDisp});
            items.append({kOidSocMax, 0.97, socMaxDisp});
            items.append({kOidSocStrategy, 4, stratDisp});
        } else if (id == QStringLiteral("force_charge")) {
            const double pwr = qBound(100.0, body.value(QStringLiteral("powerW")).toDouble(2500.0), 6000.0);
            items.append({kOidUseGridPower, true, gridDisp});
            items.append({kOidSocStrategy, 2, stratDisp});
            items.append({kOidBatPowerExtern, -pwr, extDisp});
            role = AccessRole::Installer;
        } else {
            return HttpResponse::error(400, QStringLiteral("Unbekanntes Preset: %1").arg(id));
        }

        m_controller.requestWriteBatch(items, role);
        return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("preset"), id}});
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/schedule"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));

        const int idx = body.value(QStringLiteral("index")).toInt(-1);
        if (idx < 0 || idx > 9) return HttpResponse::error(400, QStringLiteral("Slot-Index muss zwischen 0 und 9 liegen."));

        ScheduleSlot slot;
        slot.index = idx;
        slot.valid = body.value(QStringLiteral("valid")).toBool(true);
        slot.enabled = body.value(QStringLiteral("enabled")).toBool(true);
        slot.mode = static_cast<ScheduleMode>(qBound(0, body.value(QStringLiteral("mode")).toInt(0), 3));
        slot.useWeekdays = body.value(QStringLiteral("useWeekdays")).toBool(true);
        slot.weekdayMask = static_cast<quint8>(body.value(QStringLiteral("weekdayMask")).toInt(0x7F) & 0x7F);
        slot.timeOfDaySec = static_cast<quint32>(qBound(0, body.value(QStringLiteral("timeOfDaySec")).toInt(0), 86399));
        slot.paramValue = static_cast<float>(body.value(QStringLiteral("paramValue")).toDouble(0.0));

        const QByteArray encoded = RctProtocol::encodeScheduleSlot(slot);
        const quint32 oid = RctProtocol::scheduleOidForSlot(idx);
        const AccessRole role = currentRole(req);
        m_controller.requestWriteParameter(oid, encoded, role);
        return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("index"), idx}});
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/flash"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        const AccessRole role = currentRole(req);
        if (!m_auth.authDisabled() && role == AccessRole::User) {
            return HttpResponse::error(403, QStringLiteral("Flash-Speicherung erfordert Rolle Installateur oder Heiphoss."));
        }
        m_controller.requestSaveFlash();
        return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}});
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/proxy/config"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));

        if (body.contains(QStringLiteral("readOnly"))) m_cfg.proxyReadOnly = body.value(QStringLiteral("readOnly")).toBool();
        if (body.contains(QStringLiteral("liveCacheMs"))) m_cfg.liveCacheMs = qMax(0, body.value(QStringLiteral("liveCacheMs")).toInt(2500));
        if (body.contains(QStringLiteral("slowCacheMs"))) m_cfg.slowCacheMs = qMax(0, body.value(QStringLiteral("slowCacheMs")).toInt(30000));
        if (body.value(QStringLiteral("writeAllowIps")).isArray()) {
            m_cfg.proxyWriteAllowIps.clear();
            for (const auto& v : body.value(QStringLiteral("writeAllowIps")).toArray()) {
                const QString ip = v.toString().trimmed();
                if (!ip.isEmpty()) m_cfg.proxyWriteAllowIps.append(ip);
            }
        }

        ProxyConfig pcfg;
        pcfg.upstreamHost = m_cfg.upstreamHost;
        pcfg.upstreamPort = m_cfg.upstreamPort;
        pcfg.listenPort = m_cfg.proxyPort;
        pcfg.liveCacheMs = m_cfg.liveCacheMs;
        pcfg.slowCacheMs = m_cfg.slowCacheMs;
        pcfg.readOnly = m_cfg.proxyReadOnly;
        pcfg.writeAllowIps = m_cfg.proxyWriteAllowIps;
        if (!pcfg.writeAllowIps.contains(QStringLiteral("127.0.0.1"))) pcfg.writeAllowIps.append(QStringLiteral("127.0.0.1"));
        if (!pcfg.writeAllowIps.contains(QStringLiteral("::1"))) pcfg.writeAllowIps.append(QStringLiteral("::1"));
        m_proxy.updateConfig(pcfg);
        saveConfigFile();

        QJsonObject o = JsonSerializer::proxyStatsToJson(m_proxy.stats());
        o[QStringLiteral("readOnly")] = m_cfg.proxyReadOnly;
        o[QStringLiteral("ok")] = true;
        return HttpResponse::jsonObj(200, o);
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/economics"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));
        if (body.contains(QStringLiteral("gridPriceCtKwh"))) m_cfg.economics.gridPriceCtKwh = body.value(QStringLiteral("gridPriceCtKwh")).toDouble();
        if (body.contains(QStringLiteral("feedInCtKwh"))) m_cfg.economics.feedInCtKwh = body.value(QStringLiteral("feedInCtKwh")).toDouble();
        if (body.contains(QStringLiteral("systemCostEur"))) m_cfg.economics.systemCostEur = body.value(QStringLiteral("systemCostEur")).toDouble();
        if (body.contains(QStringLiteral("commissionDateIso"))) m_cfg.economics.commissionDateIso = body.value(QStringLiteral("commissionDateIso")).toString();
        saveConfigFile();

        const EconomicsSummary totalEcon = HealthReportGenerator::computeEconomics(
            m_lastSnap.eAcTotal, m_lastSnap.eLoadTotal, m_lastSnap.eGridLoadTotal,
            m_lastSnap.eGridFeedTotal, m_lastSnap.batteryUsedKwh, m_lastSnap.batteryEfficiencyPct, m_cfg.economics);
        const EconomicsSummary yearEcon = HealthReportGenerator::computeEconomics(
            m_lastSnap.eAcYear, m_lastSnap.eLoadYear, m_lastSnap.eGridLoadYear,
            m_lastSnap.eGridFeedYear, 0.0, m_lastSnap.batteryEfficiencyPct, m_cfg.economics);
        return HttpResponse::jsonObj(200, JsonSerializer::economicsToJson(m_cfg.economics, totalEcon, yearEcon));
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/tariff/config"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));

        const TariffProvider oldProvider = m_cfg.tariff.provider;
        const double oldSurcharge = m_cfg.tariff.surchargeCtKwh;
        const double oldVat = m_cfg.tariff.vatPct;
        const QString oldToken = m_cfg.tariff.tibberToken;

        if (body.contains(QStringLiteral("enabled"))) m_cfg.tariff.enabled = body.value(QStringLiteral("enabled")).toBool();
        if (body.contains(QStringLiteral("provider"))) {
            const int provInt = qBound(0, body.value(QStringLiteral("provider")).toInt(0), 2);
            m_cfg.tariff.provider = static_cast<TariffProvider>(provInt);
        }
        if (body.contains(QStringLiteral("surchargeCtKwh"))) m_cfg.tariff.surchargeCtKwh = body.value(QStringLiteral("surchargeCtKwh")).toDouble();
        if (body.contains(QStringLiteral("vatPct"))) m_cfg.tariff.vatPct = body.value(QStringLiteral("vatPct")).toDouble();
        if (body.value(QStringLiteral("clearTibberToken")).toBool(false)) {
            m_cfg.tariff.tibberToken.clear();
        } else if (body.contains(QStringLiteral("tibberToken"))) {
            const QString tok = body.value(QStringLiteral("tibberToken")).toString().trimmed();
            if (!tok.isEmpty()) m_cfg.tariff.tibberToken = tok;
        }
        if (body.contains(QStringLiteral("chargeMaxCt"))) m_cfg.tariff.chargeMaxCt = body.value(QStringLiteral("chargeMaxCt")).toDouble();
        if (body.contains(QStringLiteral("chargeTargetSoc"))) m_cfg.tariff.chargeTargetSoc = body.value(QStringLiteral("chargeTargetSoc")).toDouble();
        if (body.contains(QStringLiteral("chargePowerW"))) m_cfg.tariff.chargePowerW = body.value(QStringLiteral("chargePowerW")).toInt();
        if (body.contains(QStringLiteral("holdDischargeEnabled"))) m_cfg.tariff.holdDischargeEnabled = body.value(QStringLiteral("holdDischargeEnabled")).toBool();
        if (body.contains(QStringLiteral("holdMaxCt"))) m_cfg.tariff.holdMaxCt = body.value(QStringLiteral("holdMaxCt")).toDouble();
        saveConfigFile();

        const bool providerChanged = (oldProvider != m_cfg.tariff.provider);
        const bool tokenChanged = (oldToken != m_cfg.tariff.tibberToken);
        const bool sourceChanged = providerChanged
            || (oldSurcharge != m_cfg.tariff.surchargeCtKwh)
            || (oldVat != m_cfg.tariff.vatPct)
            || tokenChanged;

        if (providerChanged) {
            m_lastTariffSlots.clear();
            m_lastTariffError.clear();
            QJsonObject cleared;
            cleared[QStringLiteral("ok")] = true;
            cleared[QStringLiteral("error")] = QString();
            cleared[QStringLiteral("slots")] = QJsonArray{};
            m_http.broadcastEvent(QStringLiteral("tariff"), compactJson(cleared));
        }

        if (m_cfg.tariff.enabled) {
            m_tariffTimer.start();
        } else {
            m_tariffTimer.stop();
        }

        if (m_cfg.tariff.enabled || sourceChanged) {
            if (m_cfg.tariff.provider == TariffProvider::Tibber && m_cfg.tariff.tibberToken.trimmed().isEmpty()) {
                m_lastTariffSlots.clear();
                m_lastTariffError = QStringLiteral("Bitte einen Tibber API-Token eintragen und speichern.");
                QJsonObject errEv;
                errEv[QStringLiteral("ok")] = false;
                errEv[QStringLiteral("error")] = m_lastTariffError;
                errEv[QStringLiteral("slots")] = QJsonArray{};
                m_http.broadcastEvent(QStringLiteral("tariff"), compactJson(errEv));
            } else {
                m_tariff.fetchPrices(m_cfg.tariff);
            }
        }
        return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("config"), JsonSerializer::tariffConfigToJson(m_cfg.tariff)}});
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/snapshots/capture"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        const QJsonObject body = req.jsonBody();
        const QString label = body.value(QStringLiteral("label")).toString(
            QStringLiteral("Snapshot_%1").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd"))));
        m_controller.requestCaptureSnapshot(SnapshotManager::curatedConfigOids(), label);
        return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}});
    });

    m_http.route(QStringLiteral("POST"), QStringLiteral("/api/server/config"), [this](const HttpRequest& req) {
        const HttpResponse authRes = requireWrite(req);
        if (authRes.status != 200) return authRes;
        bool ok = false;
        const QJsonObject body = req.jsonBody(&ok);
        if (!ok) return HttpResponse::error(400, QStringLiteral("Ungültiges JSON."));

        bool reconnect = false;
        if (body.contains(QStringLiteral("upstreamHost"))) {
            m_cfg.upstreamHost = body.value(QStringLiteral("upstreamHost")).toString().trimmed();
            reconnect = true;
        }
        if (body.contains(QStringLiteral("upstreamPort"))) {
            const int p = body.value(QStringLiteral("upstreamPort")).toInt(8899);
            if (p > 0 && p <= 65535) { m_cfg.upstreamPort = p; reconnect = true; }
        }
        if (body.contains(QStringLiteral("proxyEnabled"))) {
            m_cfg.proxyEnabled = body.value(QStringLiteral("proxyEnabled")).toBool(true);
            reconnect = true;
        }
        if (body.contains(QStringLiteral("pollIntervalMs"))) {
            m_cfg.pollIntervalMs = qMax(0, body.value(QStringLiteral("pollIntervalMs")).toInt(3000));
            m_controller.setPollingIntervalMs(m_cfg.pollIntervalMs);
            m_controller.setPollingPaused(m_cfg.pollIntervalMs <= 0);
        }
        saveConfigFile();
        if (reconnect) {
            startProxyAndController();
        }
        return HttpResponse::jsonObj(200, QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("config"), buildServerConfigJson()}});
    });
}

} // namespace rct
