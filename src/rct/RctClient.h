#pragma once

#include "RctProtocol.h"
#include "RctTypes.h"
#include <QHash>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QThread>
#include <QTimer>
#include <atomic>

class QTcpSocket;

namespace rct {

/**
 * Worker object living on its own QThread.
 * Strictly serializes all TCP port 8899 traffic to a single connection at a time
 * so the RCT inverter's embedded serial-to-TCP bridge never gets interrupted.
 */
class RctWorker : public QObject {
    Q_OBJECT
public:
    explicit RctWorker(QObject* parent = nullptr);
    void beginPriorityOp() { m_priorityPending.fetch_add(1); }

public slots:
    void setTarget(const QString& host, int port);
    void pollTelemetry(bool includeSlow, bool includeLiveCells);
    void readOidList(const QVector<quint32>& oids);
    void writeParameter(quint32 oid, const QVariant& value, const QString& roleName);
    void writeParameterBatch(const QVector<rct::BatchWriteItem>& items, const QString& roleName);
    void captureConfigSnapshot(const QVector<quint32>& oids, const QString& label);
    void saveParametersToFlash();
    void fetchTimeseries(quint32 loggerOid, qint64 endEpochSec);
    void fetchEventLog(qint64 endEpochSec);
    void discoverLanInverters();

signals:
    void telemetryUpdated(const rct::TelemetrySnapshot& snapshot);
    void pollFinished();
    void connectionError(const QString& message);
    void oidsRead(const QVector<rct::OidReadResult>& results);
    void writeCompleted(quint32 oid, bool ok, const QString& message, const QVariant& verifiedValue);
    void batchWriteCompleted(bool allOk, const QString& summary);
    void configSnapshotCaptured(const rct::ConfigSnapshot& snapshot, const QString& error);
    void flashSaveCompleted(bool ok, const QString& message);
    void timeseriesReady(quint32 loggerOid, const QVector<rct::TimeseriesPoint>& points, const QString& error);
    void eventLogReady(const QVector<rct::EventLogEntry>& entries, const QString& error);
    void lanDiscoveryFinished(const QVector<rct::DiscoveredInverter>& devices);
    void logMessage(const QString& level, const QString& message);

private:
    bool openConnection(QTcpSocket& sock, int connectTimeoutMs = 4500);
    std::optional<QByteArray> readRawOid(QTcpSocket& sock, FrameParser& parser, quint32 oid, int timeoutMs = 2200, int maxAttempts = 2, bool abortOnPriority = false);
    std::optional<QByteArray> writeAndReadOid(QTcpSocket& sock, FrameParser& parser, quint32 oid, const QByteArray& payload, int timeoutMs = 4500);
    void applyWrittenValueToSnapshot(quint32 targetOid, const QVariant& value);

    QString m_host = QStringLiteral("192.168.178.100");
    int m_port = 8899;
    TelemetrySnapshot m_lastSnapshot;
    std::atomic<int> m_priorityPending{0};
    QSet<quint32> m_unsupportedSlowOids;
    QSet<quint32> m_knownSlowOids;
    QHash<quint32, int> m_slowOidMissCount;
};

/**
 * High-level controller owning the RctWorker QThread and periodic polling timer.
 */
class RctController : public QObject {
    Q_OBJECT
public:
    explicit RctController(QObject* parent = nullptr);
    ~RctController() override;

    void setTarget(const QString& host, int port);
    void setPollingIntervalMs(int ms); // 0 = paused/manual
    void setPollingPaused(bool paused);
    bool isPollingPaused() const { return m_paused; }

    void requestImmediatePoll(bool includeSlow = true, bool includeLiveCells = false);
    void requestReadOids(const QVector<quint32>& oids);
    void requestWriteParameter(quint32 oid, const QVariant& value, AccessRole role);
    void requestWriteBatch(const QVector<BatchWriteItem>& items, AccessRole role);
    void requestCaptureSnapshot(const QVector<quint32>& oids, const QString& label);
    void requestSaveFlash();
    void requestTimeseries(quint32 loggerOid, qint64 endEpochSec);
    void requestEventLog(qint64 endEpochSec);
    void requestLanDiscovery();

signals:
    void telemetryUpdated(const rct::TelemetrySnapshot& snapshot);
    void pollFinished();
    void connectionError(const QString& message);
    void oidsRead(const QVector<rct::OidReadResult>& results);
    void writeCompleted(quint32 oid, bool ok, const QString& message, const QVariant& verifiedValue);
    void batchWriteCompleted(bool allOk, const QString& summary);
    void configSnapshotCaptured(const rct::ConfigSnapshot& snapshot, const QString& error);
    void flashSaveCompleted(bool ok, const QString& message);
    void timeseriesReady(quint32 loggerOid, const QVector<rct::TimeseriesPoint>& points, const QString& error);
    void eventLogReady(const QVector<rct::EventLogEntry>& entries, const QString& error);
    void lanDiscoveryFinished(const QVector<rct::DiscoveredInverter>& devices);
    void logMessage(const QString& level, const QString& message);

private slots:
    void onPollTimer();

private:
    QThread m_thread;
    RctWorker* m_worker = nullptr;
    QTimer m_timer;
    bool m_paused = false;
    bool m_busy = false;
    bool m_pendingSlowPoll = false;
    bool m_pendingLiveCells = false;
    int m_tick = 0;
};

} // namespace rct
