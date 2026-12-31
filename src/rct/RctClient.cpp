#include "RctClient.h"
#include "ConfigBackupManager.h"
#include "RctRegistryData.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QTcpSocket>
#include <QtConcurrent/QtConcurrent>
#include <cmath>

namespace rct {

// Frequently used verified OIDs
namespace oid {
constexpr quint32 kDeviceName = 0xEBC62737u;
constexpr quint32 kInverterSn = 0x7924ABD9u;
constexpr quint32 kSwVersion = 0xDDD1C2D0u;
constexpr quint32 kFactorySw = 0xBF9B6042u;
constexpr quint32 kLastUpdate = 0xDD90A328u;
constexpr quint32 kDeviceClock = 0xD166D94Du;

constexpr quint32 kPrimState = 0x5F33284Eu;
constexpr quint32 kSocStrategy = 0xF168B748u;
constexpr quint32 kUseGridPower = 0x36A9E9A6u;
constexpr quint32 kIslandFlag = 0x3623D82Au;
constexpr quint32 kBatPowerExtern = 0xBD008E29u;
constexpr quint32 kSocTargetSet = 0xD1DFC969u;
constexpr quint32 kCalibDaysInAdvance = 0x672552DCu;
constexpr quint32 kFault0 = 0x37F9D5CAu;
constexpr quint32 kFault1 = 0x234B4736u;
constexpr quint32 kFault2 = 0x3B7FCD47u;
constexpr quint32 kFault3 = 0x7F813D73u;

constexpr quint32 kRelayMode = 0x5EE03C45u;
constexpr quint32 kRelayEval = 0xF42D4DD0u;
constexpr quint32 kRelayOnW = 0xBCC6F92Fu;
constexpr quint32 kRelayOffW = 0xE52B89FAu;
constexpr quint32 kRelayOnDelay = 0x7689BE6Au;
constexpr quint32 kRelayOffDelay = 0x2E0C6220u;

constexpr quint32 kWifiEth = 0xB7C85C51u;
constexpr quint32 kWifiEn = 0xD5790CE1u;
constexpr quint32 kWifiSsid = 0xF8DECCE6u;
constexpr quint32 kWifiIp = 0x06E03755u;
constexpr quint32 kWifiMask = 0x5952E5E6u;
constexpr quint32 kWifiGw = 0x7B1F7FBEu;
constexpr quint32 kWifiDns = 0x1D0623D6u;
constexpr quint32 kWifiConnServer = 0x392D1BEEu;
constexpr quint32 kWifiConnService = 0x53886C09u;
constexpr quint32 kWifiServerIp = 0xFF2A258Bu;
constexpr quint32 kWifiServiceIp = 0xF9FD0D61u;
constexpr quint32 kWifiServicePort = 0xA1D2B565u;
constexpr quint32 kWifiState = 0xB4222BDEu;
constexpr quint32 kNetDevices = 0xDB62DCB7u;
constexpr quint32 kNetSlaves = 0xBFFF3CADu;

constexpr quint32 kSchedule[10] = {
    0x011F41DBu, 0xE24B00BDu, 0x15AB1A61u, 0x6599E3D3u, 0x592B13DFu,
    0x9A33F9B7u, 0x40B07CA4u, 0xF52C0B50u, 0x47A1DACAu, 0x7AF0AD03u
};

constexpr quint32 kDcAEn = 0x701A0482u;
constexpr quint32 kDcAV = 0xB298395Du;
constexpr quint32 kDcAP = 0xB5317B78u;
constexpr quint32 kDcBEn = 0xFED51BD2u;
constexpr quint32 kDcBV = 0x5BB8075Au;
constexpr quint32 kDcBP = 0xAA9AA253u;

constexpr quint32 kMaxSolarWp = 0x4BC0F974u;
constexpr quint32 kMaxGridFeedW = 0xF473BC5Eu;
constexpr quint32 kPowerReduction = 0xFE1AA500u;

constexpr quint32 kPAcSum = 0x4E49AEC5u;
constexpr quint32 kPAc1 = 0x43257820u;
constexpr quint32 kPAc2 = 0x147E8E26u;
constexpr quint32 kPAc3 = 0xC03462F6u;
constexpr quint32 kPLoadSum = 0x1AC87AA0u;
constexpr quint32 kPLoad1 = 0x03A39CA2u;
constexpr quint32 kPLoad2 = 0x2788928Cu;
constexpr quint32 kPLoad3 = 0xF0B436DDu;
constexpr quint32 kPGridSum = 0x91617C58u;
constexpr quint32 kPGrid1 = 0x27BE51D9u;
constexpr quint32 kPGrid2 = 0xF5584F90u;
constexpr quint32 kPGrid3 = 0xB221BCFAu;
constexpr quint32 kPBat = 0x400F015Bu;
constexpr quint32 kExtS0 = 0xE96F1844u;

constexpr quint32 kGridFreq = 0x1C4A665Fu;
constexpr quint32 kGridF1 = 0x9558AD8Au;
constexpr quint32 kGridF2 = 0xFAE429C5u;
constexpr quint32 kGridF3 = 0x0104EB6Au;
constexpr quint32 kGridU1 = 0x93F976ABu;
constexpr quint32 kGridU2 = 0x7A9091EAu;
constexpr quint32 kGridU3 = 0x21EE7CBBu;

constexpr quint32 kTempCore = 0xC24E85D0u;
constexpr quint32 kTempSink1 = 0xF79D41D9u;
constexpr quint32 kTempSink2 = 0x4F735D10u;
constexpr quint32 kSinkDerating = 0x90B53336u;
constexpr quint32 kBatDerating = 0xA7447FC4u;
constexpr quint32 kIsoRiso = 0xC717D1FBu;
constexpr quint32 kIsoRmin = 0x777DC0EBu;
constexpr quint32 kIsoRp = 0x8E41FC47u;
constexpr quint32 kIsoRn = 0x474F80D5u;

constexpr quint32 kBatSoc = 0x959930BFu;
constexpr quint32 kBatSoh = 0x381B8BF9u;
constexpr quint32 kBatCycles = 0xC0DF2978u;
constexpr quint32 kBatStatus = 0x70A2AF4Fu;
constexpr quint32 kBatV = 0x65EED11Bu;
constexpr quint32 kBatI = 0x21961B58u;
constexpr quint32 kBatT = 0x902AFAFBu;
constexpr quint32 kBatEff = 0xACF7666Bu;
constexpr quint32 kBatAh = 0xB57B59BDu;
constexpr quint32 kBatStored = 0x5570401Bu;
constexpr quint32 kBatUsed = 0xA9033880u;
constexpr quint32 kBatMaxChV = 0x6E491B50u;
constexpr quint32 kBatMinDisV = 0xB0EBE75Au;
constexpr quint32 kSocMin = 0xCE266F0Fu;
constexpr quint32 kSocMax = 0x97997C93u;
constexpr quint32 kSocMinIsland = 0x8EBF9574u;
constexpr quint32 kSocTarget = 0x8B9FF008u;
constexpr quint32 kNextCalib = 0xB6623608u;
constexpr quint32 kCalibInterval = 0x93C0C2E2u;
constexpr quint32 kCalibPower = 0xF393B7B0u;
constexpr quint32 kCalibDischargePower = 0xB53DA92Du;
constexpr quint32 kBmsSn = 0x16A1F844u;
constexpr quint32 kBmsSw = 0x9D785E8Cu;

constexpr quint32 kFlashWriteCycles = 0x46892579u;
constexpr quint32 kFlashEraseCycles = 0x96E32D11u;
constexpr quint32 kFlashMemWrite = 0x2AACCAA7u; // flash_mem (write 0x0001 / trigger) or checked via registry
constexpr quint32 kDispBright = 0x29BDA75Fu;
constexpr quint32 kDispContrast = 0xF247BB16u;
constexpr quint32 kDispDir = 0x67BF3003u;

constexpr quint32 kModuleSn[6] = {0xFBF6D834u, 0x99396810u, 0x73489528u, 0x257B7612u, 0x4E699086u, 0x162491E8u};
constexpr quint32 kStackCycles[6] = {0xA6C4FD4Au, 0x0CFA8BC4u, 0x5BA122A5u, 0x89B25F4Bu, 0x5A9EEFF0u, 0x2A30A97Eu};
constexpr quint32 kStackSw[6] = {0x6388556Cu, 0xA54C4685u, 0xC8BA1729u, 0x086C75B0u, 0xA40906BFu, 0xEEA3F59Bu};
constexpr quint32 kCellUMin[6] = {0x889DC27Fu, 0xB4E053D4u, 0xEECDFEFCL, 0x18F98B6Du, 0x6DB1FDDCu, 0x428CCF46u};
constexpr quint32 kCellUMinIdx[6] = {0xFE44BA26u, 0x6445D856u, 0x257B5945u, 0x41B11ECFu, 0x120EC3B4u, 0x71196579u};
constexpr quint32 kCellUMax[6] = {0x03D9C51Fu, 0x3A7D5F53u, 0xE7177DEEu, 0x0EF60C7Eu, 0xF54BC06Du, 0x4D985F33u};
constexpr quint32 kCellUMaxIdx[6] = {0x770A6E7Cu, 0xC42F5807u, 0x34E33726u, 0xFDBD9EE9u, 0x077692DEu, 0x18D1E9E0u};
constexpr quint32 kCellTMin[6] = {0x61EAC702u, 0xD0C47326u, 0xA3E48B21u, 0x3BA1B77Bu, 0x5AF50FD7u, 0u};
constexpr quint32 kCellTMax[6] = {0x537C719Fu, 0xF257D342u, 0x331D0689u, 0xF044EDA0u, 0x8160539Du, 0xDE9CBCB0u};
constexpr quint32 kCellsLive[6] = {0xF8C0D255u, 0x8EF6FBBDu, 0x69B8FF28u, 0xC8609C8Eu, 0x1348AB07u, 0x62D645D9u};
constexpr quint32 kCellsResist[6] = {0x649B10DAu, 0x71CB0B57u, 0xF3FD8CE6u, 0x993C06F6u, 0xDEE1957Fu, 0x501A162Du};

constexpr quint32 kEDcDayA = 0x2AE703F2u, kEDcDayB = 0xFBF3CE97u;
constexpr quint32 kEDcMonA = 0x81AE960Bu, kEDcMonB = 0x7AB9B045u;
constexpr quint32 kEDcYrA = 0xAF64D0FEu, kEDcYrB = 0xBD55D796u;
constexpr quint32 kEDcTotA = 0xFC724A9Eu, kEDcTotB = 0x68EEFD3Du;
constexpr quint32 kEAcDay = 0xBD55905Fu, kEAcMon = 0x10970E9Du, kEAcYr = 0xC0CC81B6u, kEAcTot = 0xB1EF67CEu;
constexpr quint32 kELoadDay = 0x2F3C1D7Du, kELoadMon = 0xF0BE6429u, kELoadYr = 0xC7D3B479u, kELoadTot = 0xEFF4B537u;
constexpr quint32 kEGridLoadDay = 0x867DEF7Du, kEGridLoadMon = 0x126ABC86u, kEGridLoadYr = 0xDE17F021u, kEGridLoadTot = 0x62FBE7DCu;
constexpr quint32 kEGridFeedDay = 0x3C87C4F5u, kEGridFeedMon = 0x65B624ABu, kEGridFeedYr = 0x26EFFC2Fu, kEGridFeedTot = 0x44D4C533u;
constexpr quint32 kErrorLogTs = 0x6F3876BCu;
} // namespace oid

namespace {
struct PriorityGuard {
    std::atomic<int>& counter;
    explicit PriorityGuard(std::atomic<int>& c) : counter(c) {}
    ~PriorityGuard() { counter.fetch_sub(1); }
};
} // namespace

RctWorker::RctWorker(QObject* parent) : QObject(parent) {}

void RctWorker::setTarget(const QString& host, int port) {
    m_host = host.trimmed();
    m_port = port;
    m_unsupportedSlowOids.clear();
    m_knownSlowOids.clear();
    m_slowOidMissCount.clear();
    emit logMessage(QStringLiteral("INFO"), QStringLiteral("Ziel gesetzt: %1:%2").arg(m_host).arg(m_port));
}

bool RctWorker::openConnection(QTcpSocket& sock, int connectTimeoutMs) {
    sock.setSocketOption(QAbstractSocket::LowDelayOption, 1);
    sock.connectToHost(m_host, static_cast<quint16>(m_port));
    if (!sock.waitForConnected(connectTimeoutMs)) {
        return false;
    }
    return true;
}

std::optional<QByteArray> RctWorker::readRawOid(QTcpSocket& sock, FrameParser& parser, quint32 targetOid, int timeoutMs, int maxAttempts, bool abortOnPriority) {
    const QByteArray tx = RctProtocol::makeReadFrame(targetOid);
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        if (abortOnPriority && m_priorityPending.load() > 0) return std::nullopt;
        if (sock.state() != QAbstractSocket::ConnectedState) return std::nullopt;
        sock.write(tx);
        if (!sock.waitForBytesWritten(1200)) continue;

        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < timeoutMs) {
            if (abortOnPriority && m_priorityPending.load() > 0) return std::nullopt;
            const int rem = qMax(100, timeoutMs - static_cast<int>(timer.elapsed()));
            const int waitSlice = abortOnPriority ? qMin(rem, 120) : rem;
            if (sock.bytesAvailable() == 0 && !sock.waitForReadyRead(waitSlice)) {
                if (abortOnPriority && sock.state() == QAbstractSocket::ConnectedState && timer.elapsed() < timeoutMs) {
                    continue;
                }
                break;
            }
            const QByteArray chunk = sock.readAll();
            if (chunk.isEmpty()) break;
            const QVector<DecodedFrame> frames = parser.feed(chunk);
            for (const auto& f : frames) {
                if (f.crcOk && f.oid == targetOid) {
                    return f.payload;
                }
            }
        }
    }
    return std::nullopt;
}

std::optional<QByteArray> RctWorker::writeAndReadOid(QTcpSocket& sock, FrameParser& parser, quint32 targetOid, const QByteArray& payload, int timeoutMs) {
    const QByteArray tx = RctProtocol::makeWriteFrame(targetOid, payload);
    if (sock.state() != QAbstractSocket::ConnectedState) return std::nullopt;
    sock.write(tx);
    if (!sock.waitForBytesWritten(1500)) return std::nullopt;

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        const int rem = qMax(150, timeoutMs - static_cast<int>(timer.elapsed()));
        if (sock.bytesAvailable() == 0 && !sock.waitForReadyRead(rem)) {
            break;
        }
        const QByteArray chunk = sock.readAll();
        if (chunk.isEmpty()) break;
        const QVector<DecodedFrame> frames = parser.feed(chunk);
        for (const auto& f : frames) {
            if (f.crcOk && f.oid == targetOid) {
                return f.payload;
            }
        }
    }
    return std::nullopt;
}

void RctWorker::pollTelemetry(bool includeSlow, bool includeLiveCells) {
    struct PollDoneGuard {
        RctWorker* self;
        ~PollDoneGuard() { emit self->pollFinished(); }
    } doneGuard{this};

    if (m_priorityPending.load() > 0) {
        return;
    }

    QTcpSocket sock;
    if (!openConnection(sock)) {
        if (m_priorityPending.load() > 0) return;
        const QString err = QStringLiteral("Verbindung zu %1:%2 fehlgeschlagen: %3")
            .arg(m_host).arg(m_port).arg(sock.errorString());
        emit logMessage(QStringLiteral("ERROR"), err);
        emit connectionError(err);
        return;
    }

    FrameParser parser;
    TelemetrySnapshot s = m_lastSnapshot;
    int okReads = 0;
    bool inSlowSection = false;

    auto pollRead = [&](quint32 id) -> std::optional<QByteArray> {
        if (m_priorityPending.load() > 0) return std::nullopt;
        if (inSlowSection && m_unsupportedSlowOids.contains(id)) return std::nullopt;
        const int timeoutMs = inSlowSection ? 1500 : 1000;
        auto raw = readRawOid(sock, parser, id, timeoutMs, 1, true);
        if (raw) {
            if (inSlowSection) {
                m_knownSlowOids.insert(id);
                m_slowOidMissCount.remove(id);
            }
        } else if (inSlowSection && !m_knownSlowOids.contains(id) && okReads >= 5 &&
                   m_priorityPending.load() == 0 &&
                   sock.state() == QAbstractSocket::ConnectedState) {
            const int misses = ++m_slowOidMissCount[id];
            if (misses >= 3) {
                m_unsupportedSlowOids.insert(id);
            }
        }
        return raw;
    };

    auto readF = [&](quint32 id, float fallback) -> float {
        auto raw = pollRead(id);
        if (!raw) return fallback;
        bool ok = false;
        QVariant v = RctProtocol::decodeScalar(RctDataType::Float, *raw, &ok);
        if (ok) { ++okReads; return static_cast<float>(v.toDouble()); }
        return fallback;
    };
    auto readU8 = [&](quint32 id, int fallback) -> int {
        auto raw = pollRead(id);
        if (!raw) return fallback;
        bool ok = false;
        QVariant v = RctProtocol::decodeScalar(RctDataType::UInt8, *raw, &ok);
        if (ok) { ++okReads; return v.toInt(); }
        return fallback;
    };
    auto readU16 = [&](quint32 id, int fallback) -> int {
        auto raw = pollRead(id);
        if (!raw) return fallback;
        bool ok = false;
        QVariant v = RctProtocol::decodeScalar(RctDataType::UInt16, *raw, &ok);
        if (ok) { ++okReads; return v.toInt(); }
        return fallback;
    };
    auto readI32 = [&](quint32 id, int fallback) -> int {
        auto raw = pollRead(id);
        if (!raw) return fallback;
        bool ok = false;
        QVariant v = RctProtocol::decodeScalar(RctDataType::Int32, *raw, &ok);
        if (ok) { ++okReads; return v.toInt(); }
        return fallback;
    };
    auto readU32 = [&](quint32 id, quint32 fallback) -> quint32 {
        auto raw = pollRead(id);
        if (!raw) return fallback;
        bool ok = false;
        QVariant v = RctProtocol::decodeScalar(RctDataType::UInt32, *raw, &ok);
        if (ok) { ++okReads; return v.value<quint32>(); }
        return fallback;
    };
    auto readBool = [&](quint32 id, bool fallback) -> bool {
        auto raw = pollRead(id);
        if (!raw) return fallback;
        bool ok = false;
        QVariant v = RctProtocol::decodeScalar(RctDataType::Bool, *raw, &ok);
        if (ok) { ++okReads; return v.toBool(); }
        return fallback;
    };
    auto readStr = [&](quint32 id, const QString& fallback) -> QString {
        auto raw = pollRead(id);
        if (!raw) return fallback;
        bool ok = false;
        QVariant v = RctProtocol::decodeScalar(RctDataType::String, *raw, &ok);
        if (ok) { ++okReads; return v.toString(); }
        return fallback;
    };

    // --- Fast Live Data ---
    s.inverterStateCode = readU8(oid::kPrimState, s.inverterStateCode);
    s.inverterStateLabel = RctProtocol::inverterStateLabel(s.inverterStateCode);
    // power_mng.is_grid is not usable here: it can read 0 while the inverter is connected to the grid.
    s.isGrid = !RctProtocol::isIslandOperation(readU16(oid::kIslandFlag, s.isGrid ? 0 : 1));
    const quint32 f0 = readU32(oid::kFault0, 0);
    const quint32 f1 = readU32(oid::kFault1, 0);
    const quint32 f2 = readU32(oid::kFault2, 0);
    const quint32 f3 = readU32(oid::kFault3, 0);
    s.activeFaults = RctProtocol::decodeFaults(f0, f1, f2, f3);

    s.pvAVoltage = readF(oid::kDcAV, s.pvAVoltage);
    s.pvAPower = readF(oid::kDcAP, s.pvAPower);
    s.pvBVoltage = readF(oid::kDcBV, s.pvBVoltage);
    s.pvBPower = readF(oid::kDcBP, s.pvBPower);

    s.acPowerSum = readF(oid::kPAcSum, s.acPowerSum);
    s.acPowerL1 = readF(oid::kPAc1, s.acPowerL1);
    s.acPowerL2 = readF(oid::kPAc2, s.acPowerL2);
    s.acPowerL3 = readF(oid::kPAc3, s.acPowerL3);
    s.loadPowerSum = readF(oid::kPLoadSum, s.loadPowerSum);
    s.loadPowerL1 = readF(oid::kPLoad1, s.loadPowerL1);
    s.loadPowerL2 = readF(oid::kPLoad2, s.loadPowerL2);
    s.loadPowerL3 = readF(oid::kPLoad3, s.loadPowerL3);
    s.gridPowerSum = readF(oid::kPGridSum, s.gridPowerSum);
    s.gridPowerL1 = readF(oid::kPGrid1, s.gridPowerL1);
    s.gridPowerL2 = readF(oid::kPGrid2, s.gridPowerL2);
    s.gridPowerL3 = readF(oid::kPGrid3, s.gridPowerL3);
    s.batteryPower = readF(oid::kPBat, s.batteryPower);
    s.externalS0Power = readF(oid::kExtS0, s.externalS0Power);

    s.batterySocPct = qBound(0.0f, readF(oid::kBatSoc, s.batterySocPct / 100.0f) * 100.0f, 100.0f);
    s.batteryVoltage = readF(oid::kBatV, s.batteryVoltage);
    s.batteryCurrent = readF(oid::kBatI, s.batteryCurrent);
    s.batteryTempC = readF(oid::kBatT, s.batteryTempC);
    s.batteryStatusCode = readI32(oid::kBatStatus, s.batteryStatusCode);
    s.batteryStatusLabel = RctProtocol::batteryStatusLabel(s.batteryStatusCode);

    s.gridFreqHz = readF(oid::kGridFreq, s.gridFreqHz);
    s.gridFreqL1 = readF(oid::kGridF1, s.gridFreqL1);
    s.gridFreqL2 = readF(oid::kGridF2, s.gridFreqL2);
    s.gridFreqL3 = readF(oid::kGridF3, s.gridFreqL3);
    s.gridVoltageL1 = readF(oid::kGridU1, s.gridVoltageL1);
    s.gridVoltageL2 = readF(oid::kGridU2, s.gridVoltageL2);
    s.gridVoltageL3 = readF(oid::kGridU3, s.gridVoltageL3);

    s.tempCoreC = readF(oid::kTempCore, s.tempCoreC);
    s.tempSink1C = readF(oid::kTempSink1, s.tempSink1C);
    s.tempSink2C = readF(oid::kTempSink2, s.tempSink2C);

    if (includeSlow || !s.valid) {
        inSlowSection = true;
        s.deviceName = readStr(oid::kDeviceName, s.deviceName);
        s.serialNumber = readStr(oid::kInverterSn, s.serialNumber);
        s.firmwareVersion = readStr(oid::kSwVersion, s.firmwareVersion);
        s.factoryFirmware = readStr(oid::kFactorySw, s.factoryFirmware);
        s.lastUpdateEpoch = readU32(oid::kLastUpdate, static_cast<quint32>(s.lastUpdateEpoch));
        s.deviceClockEpoch = readU32(oid::kDeviceClock, static_cast<quint32>(s.deviceClockEpoch));

        s.socStrategyCode = readU8(oid::kSocStrategy, s.socStrategyCode);
        s.socStrategyLabel = RctProtocol::socStrategyLabel(s.socStrategyCode);
        s.useGridPowerEnable = readBool(oid::kUseGridPower, s.useGridPowerEnable);
        s.batteryPowerExternW = readF(oid::kBatPowerExtern, s.batteryPowerExternW);
        s.socTargetSetPct = readF(oid::kSocTargetSet, s.socTargetSetPct / 100.0f) * 100.0f;
        s.batteryCalibDaysInAdvance = readU8(oid::kCalibDaysInAdvance, s.batteryCalibDaysInAdvance);

        s.relay.mode = readU8(oid::kRelayMode, s.relay.mode);
        s.relay.evalValue = readU8(oid::kRelayEval, s.relay.evalValue);
        s.relay.onThresholdW = readF(oid::kRelayOnW, s.relay.onThresholdW);
        s.relay.offThresholdW = readF(oid::kRelayOffW, s.relay.offThresholdW);
        s.relay.onDelayS = readF(oid::kRelayOnDelay, s.relay.onDelayS);
        s.relay.offDelayS = readF(oid::kRelayOffDelay, s.relay.offDelayS);

        s.netPrivacy.useEthernet = readBool(oid::kWifiEth, s.netPrivacy.useEthernet);
        s.netPrivacy.useWifi = readBool(oid::kWifiEn, s.netPrivacy.useWifi);
        s.netPrivacy.ssid = readStr(oid::kWifiSsid, s.netPrivacy.ssid);
        s.netPrivacy.ip = readStr(oid::kWifiIp, s.netPrivacy.ip);
        s.netPrivacy.mask = readStr(oid::kWifiMask, s.netPrivacy.mask);
        s.netPrivacy.gateway = readStr(oid::kWifiGw, s.netPrivacy.gateway);
        s.netPrivacy.dns = readStr(oid::kWifiDns, s.netPrivacy.dns);
        s.netPrivacy.connectToServer = readU8(oid::kWifiConnServer, s.netPrivacy.connectToServer);
        s.netPrivacy.connectToService = readU8(oid::kWifiConnService, s.netPrivacy.connectToService);
        s.netPrivacy.serverIp = readStr(oid::kWifiServerIp, s.netPrivacy.serverIp);
        s.netPrivacy.serviceIp = readStr(oid::kWifiServiceIp, s.netPrivacy.serviceIp);
        s.netPrivacy.servicePort = readI32(oid::kWifiServicePort, s.netPrivacy.servicePort);
        s.netPrivacy.wifiState = readU8(oid::kWifiState, s.netPrivacy.wifiState);
        s.netPrivacy.netDevices = readU8(oid::kNetDevices, s.netPrivacy.netDevices);
        s.netPrivacy.netSlaves = readU8(oid::kNetSlaves, s.netPrivacy.netSlaves);

        QVector<ScheduleSlot> slotsList;
        slotsList.reserve(10);
        for (int i = 0; i < 10; ++i) {
            ScheduleSlot prevSlot;
            prevSlot.index = i;
            if (i < s.scheduleSlots.size()) {
                prevSlot = s.scheduleSlots[i];
            }
            if (auto rawSched = readRawOid(sock, parser, oid::kSchedule[i], 900, 1, true)) {
                slotsList.append(RctProtocol::decodeScheduleSlot(i, *rawSched));
            } else {
                slotsList.append(prevSlot);
            }
        }
        s.scheduleSlots = slotsList;
        s.pvAEnabled = readBool(oid::kDcAEn, s.pvAEnabled);
        s.pvBEnabled = readBool(oid::kDcBEn, s.pvBEnabled);
        s.maxSolarWp = readF(oid::kMaxSolarWp, s.maxSolarWp);
        s.maxGridFeedW = readF(oid::kMaxGridFeedW, s.maxGridFeedW);
        s.powerReductionRatio = readF(oid::kPowerReduction, s.powerReductionRatio);

        s.sinkDeratingC = readF(oid::kSinkDerating, s.sinkDeratingC);
        s.batDeratingC = readF(oid::kBatDerating, s.batDeratingC);
        s.isoRisoMOhm = readF(oid::kIsoRiso, s.isoRisoMOhm * 1e6f) / 1e6f;
        s.isoRminMOhm = readF(oid::kIsoRmin, s.isoRminMOhm * 1e6f) / 1e6f;
        s.isoRpMOhm = readF(oid::kIsoRp, s.isoRpMOhm * 1e6f) / 1e6f;
        s.isoRnMOhm = readF(oid::kIsoRn, s.isoRnMOhm * 1e6f) / 1e6f;

        s.batterySohPct = readF(oid::kBatSoh, s.batterySohPct / 100.0f) * 100.0f;
        s.batteryCycles = readI32(oid::kBatCycles, s.batteryCycles);
        s.batteryEfficiencyPct = readF(oid::kBatEff, s.batteryEfficiencyPct / 100.0f) * 100.0f;
        s.batteryAhCapacity = readF(oid::kBatAh, s.batteryAhCapacity);
        s.batteryStoredKwh = readF(oid::kBatStored, s.batteryStoredKwh * 1000.0f) / 1000.0f;
        s.batteryUsedKwh = readF(oid::kBatUsed, s.batteryUsedKwh * 1000.0f) / 1000.0f;
        s.batteryMaxChargeV = readF(oid::kBatMaxChV, s.batteryMaxChargeV);
        s.batteryMinDischargeV = readF(oid::kBatMinDisV, s.batteryMinDischargeV);
        s.batterySocMinPct = readF(oid::kSocMin, s.batterySocMinPct / 100.0f) * 100.0f;
        s.batterySocMaxPct = readF(oid::kSocMax, s.batterySocMaxPct / 100.0f) * 100.0f;
        s.batterySocMinIslandPct = readF(oid::kSocMinIsland, s.batterySocMinIslandPct / 100.0f) * 100.0f;
        s.batterySocTargetPct = readF(oid::kSocTarget, s.batterySocTargetPct / 100.0f) * 100.0f;
        s.batteryNextCalibEpoch = readU32(oid::kNextCalib, static_cast<quint32>(s.batteryNextCalibEpoch));
        s.batteryCalibIntervalDays = static_cast<int>(readU32(oid::kCalibInterval, static_cast<quint32>(s.batteryCalibIntervalDays)));
        s.batteryCalibChargeW = readF(oid::kCalibPower, s.batteryCalibChargeW);
        s.batteryCalibDischargeW = readF(oid::kCalibDischargePower, s.batteryCalibDischargeW);
        s.bmsSerial = readStr(oid::kBmsSn, s.bmsSerial);
        s.bmsSwVersion = static_cast<int>(readU32(oid::kBmsSw, static_cast<quint32>(s.bmsSwVersion)));

        s.flashWriteCycles = readU32(oid::kFlashWriteCycles, s.flashWriteCycles);
        s.flashEraseCycles = readU32(oid::kFlashEraseCycles, s.flashEraseCycles);
        s.displayBrightness = readU8(oid::kDispBright, s.displayBrightness);
        s.displayContrast = readU8(oid::kDispContrast, s.displayContrast);
        s.displayRotated = readBool(oid::kDispDir, s.displayRotated);

        s.ePvDayA = readF(oid::kEDcDayA, s.ePvDayA * 1000.0f) / 1000.0f;
        s.ePvDayB = readF(oid::kEDcDayB, s.ePvDayB * 1000.0f) / 1000.0f;
        s.ePvMonth = (readF(oid::kEDcMonA, 0.0f) + readF(oid::kEDcMonB, 0.0f)) / 1000.0f;
        s.ePvYear = (readF(oid::kEDcYrA, 0.0f) + readF(oid::kEDcYrB, 0.0f)) / 1000.0f;
        s.ePvTotal = (readF(oid::kEDcTotA, 0.0f) + readF(oid::kEDcTotB, 0.0f)) / 1000.0f;

        s.eAcDay = readF(oid::kEAcDay, s.eAcDay * 1000.0f) / 1000.0f;
        s.eAcMonth = readF(oid::kEAcMon, s.eAcMonth * 1000.0f) / 1000.0f;
        s.eAcYear = readF(oid::kEAcYr, s.eAcYear * 1000.0f) / 1000.0f;
        s.eAcTotal = readF(oid::kEAcTot, s.eAcTotal * 1000.0f) / 1000.0f;

        s.eLoadDay = readF(oid::kELoadDay, s.eLoadDay * 1000.0f) / 1000.0f;
        s.eLoadMonth = readF(oid::kELoadMon, s.eLoadMonth * 1000.0f) / 1000.0f;
        s.eLoadYear = readF(oid::kELoadYr, s.eLoadYear * 1000.0f) / 1000.0f;
        s.eLoadTotal = readF(oid::kELoadTot, s.eLoadTotal * 1000.0f) / 1000.0f;

        s.eGridLoadDay = readF(oid::kEGridLoadDay, s.eGridLoadDay * 1000.0f) / 1000.0f;
        s.eGridLoadMonth = readF(oid::kEGridLoadMon, s.eGridLoadMonth * 1000.0f) / 1000.0f;
        s.eGridLoadYear = readF(oid::kEGridLoadYr, s.eGridLoadYear * 1000.0f) / 1000.0f;
        s.eGridLoadTotal = readF(oid::kEGridLoadTot, s.eGridLoadTotal * 1000.0f) / 1000.0f;

        s.eGridFeedDay = std::abs(readF(oid::kEGridFeedDay, -s.eGridFeedDay * 1000.0f)) / 1000.0f;
        s.eGridFeedMonth = std::abs(readF(oid::kEGridFeedMon, -s.eGridFeedMonth * 1000.0f)) / 1000.0f;
        s.eGridFeedYear = std::abs(readF(oid::kEGridFeedYr, -s.eGridFeedYear * 1000.0f)) / 1000.0f;
        s.eGridFeedTotal = std::abs(readF(oid::kEGridFeedTot, -s.eGridFeedTotal * 1000.0f)) / 1000.0f;

        // Battery modules
        QVector<BatteryModuleInfo> mods;
        for (int i = 0; i < 6; ++i) {
            BatteryModuleInfo prevMod;
            for (const auto& pm : s.modules) {
                if (pm.index == i) prevMod = pm;
            }
            const QString sn = readStr(oid::kModuleSn[i], prevMod.serialNumber);
            if (sn.isEmpty()) continue;
            BatteryModuleInfo m;
            m.index = i;
            m.serialNumber = sn;
            m.cycles = readU16(oid::kStackCycles[i], prevMod.cycles);
            m.swVersion = static_cast<int>(readU32(oid::kStackSw[i], static_cast<quint32>(prevMod.swVersion)));
            m.histUMin = readF(oid::kCellUMin[i], prevMod.histUMin);
            m.histUMinCell = readU8(oid::kCellUMinIdx[i], prevMod.histUMinCell);
            m.histUMax = readF(oid::kCellUMax[i], prevMod.histUMax);
            m.histUMaxCell = readU8(oid::kCellUMaxIdx[i], prevMod.histUMaxCell);
            m.histTMin = oid::kCellTMin[i] ? readF(oid::kCellTMin[i], prevMod.histTMin) : prevMod.histTMin;
            m.histTMax = readF(oid::kCellTMax[i], prevMod.histTMax);
            m.liveCells = prevMod.liveCells;
            mods.append(m);
        }
        if (!mods.isEmpty()) {
            s.modules = mods;
        }
    }

    // Live per-cell voltages, temperatures & internal resistances (24 cells x N modules!)
    if (includeLiveCells && !s.modules.isEmpty() && m_priorityPending.load() == 0) {
        for (auto& m : s.modules) {
            if (m_priorityPending.load() > 0) break;
            if (m.index < 0 || m.index >= 6) continue;
            auto rawCells = readRawOid(sock, parser, oid::kCellsLive[m.index], 1800, 1, true);
            if (rawCells) {
                auto live = RctProtocol::decodeBatteryModuleStatus(*rawCells);
                if (!live.isEmpty()) {
                    auto rawRes = readRawOid(sock, parser, oid::kCellsResist[m.index], 1800, 1, true);
                    if (rawRes) {
                        auto resist = RctProtocol::decodeBatteryModuleResistance(*rawRes);
                        for (int c = 0; c < live.size() && c < resist.size(); ++c) {
                            live[c].resistanceMOhm = resist[c];
                        }
                    }
                    m.liveCells = live;
                    ++okReads;
                }
            }
        }
    }

    sock.disconnectFromHost();

    if (m_priorityPending.load() > 0) {
        return;
    }

    if (okReads == 0) {
        const QString err = QStringLiteral("Keine gültigen RCT-Antworten von %1:%2 erhalten.").arg(m_host).arg(m_port);
        emit logMessage(QStringLiteral("WARN"), err);
        emit connectionError(err);
        return;
    }

    s.valid = true;
    s.updatedAtMs = QDateTime::currentMSecsSinceEpoch();
    m_lastSnapshot = s;
    emit telemetryUpdated(s);
}

void RctWorker::readOidList(const QVector<quint32>& oids) {
    PriorityGuard guard{m_priorityPending};
    QTcpSocket sock;
    if (!openConnection(sock)) {
        emit logMessage(QStringLiteral("ERROR"), QStringLiteral("OID-Abfrage fehlgeschlagen: %1").arg(sock.errorString()));
        emit connectionError(sock.errorString());
        return;
    }

    FrameParser parser;
    QVector<OidReadResult> out;
    out.reserve(oids.size());

    for (quint32 id : oids) {
        const RctOidInfo* info = findOidById(id);
        OidReadResult r;
        r.id = id;
        r.name = info ? info->name : QStringLiteral("0x%1").arg(id, 8, 16, QLatin1Char('0'));
        auto raw = readRawOid(sock, parser, id, 2200);
        if (!raw) {
            r.ok = false;
            r.error = QStringLiteral("Timeout / keine Antwort");
            r.displayText = QStringLiteral("(Fehler)");
        } else if (RctProtocol::isScheduleOid(id)) {
            r.value = *raw;
            r.ok = true;
            r.displayText = RctProtocol::formatScheduleSlot(
                RctProtocol::decodeScheduleSlot(RctProtocol::scheduleSlotIndex(id), *raw));
        } else {
            bool ok = false;
            RctDataType dt = info ? info->responseType : RctDataType::Unknown;
            r.value = RctProtocol::decodeScalar(dt, *raw, &ok);
            r.ok = ok;
            r.displayText = info ? RctProtocol::formatValue(*info, r.value) : QString::fromLatin1(raw->toHex(' '));
        }
        out.append(r);
    }

    sock.disconnectFromHost();
    emit logMessage(QStringLiteral("INFO"), QStringLiteral("%1 Parameter ausgelesen.").arg(out.size()));
    emit oidsRead(out);
}

void RctWorker::writeParameter(quint32 targetOid, const QVariant& value, const QString& roleName) {
    PriorityGuard guard{m_priorityPending};
    const RctOidInfo* info = findOidById(targetOid);
    if (!info) {
        emit writeCompleted(targetOid, false, QStringLiteral("Unbekannte OID 0x%1").arg(targetOid, 8, 16, QLatin1Char('0')), {});
        return;
    }

    auto encoded = RctProtocol::encodeValue(info->requestType, value);
    if (!encoded) {
        emit writeCompleted(targetOid, false, QStringLiteral("Wert '%1' passt nicht zum Typ %2").arg(value.toString(), dataTypeName(info->requestType)), {});
        return;
    }

    QTcpSocket sock;
    if (!openConnection(sock)) {
        emit writeCompleted(targetOid, false, QStringLiteral("Verbindung fehlgeschlagen: %1").arg(sock.errorString()), {});
        return;
    }

    FrameParser parser;
    const bool isSched = RctProtocol::isScheduleOid(targetOid);
    const int schedIdx = RctProtocol::scheduleSlotIndex(targetOid);
    // 1. Read old value first for automatic pre-write backup!
    QVariant oldVal;
    QString oldDisp = QStringLiteral("(unbekannt)");
    if (auto rawOld = readRawOid(sock, parser, targetOid, 1400, 1, false)) {
        if (isSched) {
            oldVal = *rawOld;
            oldDisp = RctProtocol::formatScheduleSlot(RctProtocol::decodeScheduleSlot(schedIdx, *rawOld));
        } else {
            bool okOld = false;
            oldVal = RctProtocol::decodeScalar(info->responseType, *rawOld, &okOld);
            if (okOld) oldDisp = RctProtocol::formatValue(*info, oldVal);
        }
    }

    BackupRecord backup;
    backup.timestampIso = QDateTime::currentDateTime().toString(Qt::ISODate);
    backup.host = m_host;
    backup.role = roleName;
    backup.oid = targetOid;
    backup.oidName = info->name;
    backup.dataType = dataTypeName(info->requestType);
    backup.oldValue = oldVal;
    backup.newValue = value;
    backup.oldDisplay = oldDisp;
    backup.newDisplay = RctProtocol::formatValue(*info, value);
    QString backupPath;
    ConfigBackupManager::savePreWriteBackup(backup, &backupPath);

    auto matchesExpected = [&](const QByteArray& rawBack, const QVariant& decodedBack) -> bool {
        if (isSched) {
            if (rawBack.size() < 12 || encoded->size() < 12) return false;
            const ScheduleSlot expSlot = RctProtocol::decodeScheduleSlot(schedIdx, *encoded);
            const ScheduleSlot gotSlot = RctProtocol::decodeScheduleSlot(schedIdx, rawBack);
            if (!expSlot.valid) {
                return !gotSlot.valid;
            }
            return rawBack.left(12) == encoded->left(12);
        }
        switch (info->responseType) {
        case RctDataType::Float:
            return std::abs(decodedBack.toDouble() - value.toDouble()) <= 0.02;
        case RctDataType::Bool:
            return decodedBack.toBool() == value.toBool();
        case RctDataType::UInt8:
        case RctDataType::Int8:
        case RctDataType::UInt16:
        case RctDataType::Int16:
        case RctDataType::UInt32:
        case RctDataType::Int32:
        case RctDataType::Enum:
            return decodedBack.toLongLong() == value.toLongLong();
        default:
            return decodedBack.toString() == value.toString();
        }
    };

    // 2. Send WRITE frame + readback verification (with 1x automatic retry if dropped)
    const QByteArray tx = RctProtocol::makeWriteFrame(targetOid, *encoded);
    QVariant verifiedVal;
    QString verifiedDisp;
    bool verifyOk = false;
    bool matched = false;
    int retriesUsed = 0;

    for (int attempt = 0; attempt < 2; ++attempt) {
        sock.write(tx);
        if (!sock.waitForBytesWritten(1500)) {
            sock.disconnectFromHost();
            emit writeCompleted(targetOid, false, QStringLiteral("Senden des Schreib-Frames fehlgeschlagen"), {});
            return;
        }
        QThread::msleep(attempt == 0 ? 120 : 180);

        verifyOk = false;
        matched = false;
        verifiedVal.clear();
        verifiedDisp.clear();
        if (auto rawVerify = readRawOid(sock, parser, targetOid, 1600, 1, false)) {
            if (isSched) {
                verifiedVal = *rawVerify;
                verifiedDisp = RctProtocol::formatScheduleSlot(RctProtocol::decodeScheduleSlot(schedIdx, *rawVerify));
                verifyOk = true;
            } else {
                verifiedVal = RctProtocol::decodeScalar(info->responseType, *rawVerify, &verifyOk);
                if (verifyOk) verifiedDisp = RctProtocol::formatValue(*info, verifiedVal);
            }
            if (verifyOk) {
                matched = matchesExpected(*rawVerify, verifiedVal);
            }
        }
        if (matched) break;
        retriesUsed = attempt + 1;
    }

    sock.disconnectFromHost();
    applyWrittenValueToSnapshot(targetOid, verifyOk ? verifiedVal : value);
    if (m_lastSnapshot.valid) {
        emit telemetryUpdated(m_lastSnapshot);
    }

    if (verifyOk && !matched && (isSched || (oldDisp == verifiedDisp && oldDisp != backup.newDisplay))) {
        const QString warnMsg = QStringLiteral("%1 wurde vom WR nicht übernommen (bleibt %2). Bitte erneut versuchen.")
            .arg(info->name, verifiedDisp);
        emit logMessage(QStringLiteral("WARN"), warnMsg);
        emit writeCompleted(targetOid, false, warnMsg, verifiedVal);
        return;
    }

    const QString retrySuffix = (retriesUsed > 0 && matched) ? QStringLiteral(", Retry OK") : QString();
    const QString msg = verifyOk
        ? QStringLiteral("%1 geändert: %2 → %3 (Backup gespeichert%4)").arg(info->name, oldDisp, verifiedDisp, retrySuffix)
        : QStringLiteral("%1 gesendet (Rücklesen ausstehend, Backup gespeichert)").arg(info->name);
    emit logMessage(QStringLiteral("WRITE"), msg);
    emit writeCompleted(targetOid, true, msg, verifiedVal);
}

void RctWorker::writeParameterBatch(const QVector<BatchWriteItem>& items, const QString& roleName) {
    PriorityGuard guard{m_priorityPending};
    if (items.isEmpty()) {
        emit batchWriteCompleted(true, QStringLiteral("Keine Änderungen zu senden."));
        return;
    }

    QTcpSocket sock;
    if (!openConnection(sock)) {
        const QString err = QStringLiteral("Batch-Schreibvorgang fehlgeschlagen: %1").arg(sock.errorString());
        emit logMessage(QStringLiteral("ERROR"), err);
        emit batchWriteCompleted(false, err);
        return;
    }

    FrameParser parser;
    int okCount = 0;
    QStringList details;

    for (const auto& item : items) {
        const RctOidInfo* info = findOidById(item.oid);
        if (!info) {
            details.append(QStringLiteral("0x%1: unbekannte OID").arg(item.oid, 8, 16, QLatin1Char('0')));
            continue;
        }
        auto encoded = RctProtocol::encodeValue(info->requestType, item.value);
        if (!encoded) {
            details.append(QStringLiteral("%1: ungültiger Wert").arg(info->name));
            continue;
        }

        const bool isSched = RctProtocol::isScheduleOid(item.oid);
        const int schedIdx = RctProtocol::scheduleSlotIndex(item.oid);
        // 1. Pre-write live read + automatic JSON backup
        QVariant oldVal;
        QString oldDisp = QStringLiteral("(unbekannt)");
        if (auto rawOld = readRawOid(sock, parser, item.oid, 1400, 1, false)) {
            if (isSched) {
                oldVal = *rawOld;
                oldDisp = RctProtocol::formatScheduleSlot(RctProtocol::decodeScheduleSlot(schedIdx, *rawOld));
            } else {
                bool okOld = false;
                oldVal = RctProtocol::decodeScalar(info->responseType, *rawOld, &okOld);
                if (okOld) oldDisp = RctProtocol::formatValue(*info, oldVal);
            }
        }

        BackupRecord backup;
        backup.timestampIso = QDateTime::currentDateTime().toString(Qt::ISODate);
        backup.host = m_host;
        backup.role = roleName;
        backup.oid = item.oid;
        backup.oidName = info->name;
        backup.dataType = dataTypeName(info->requestType);
        backup.oldValue = oldVal;
        backup.newValue = item.value;
        backup.oldDisplay = oldDisp;
        backup.newDisplay = RctProtocol::formatValue(*info, item.value);
        ConfigBackupManager::savePreWriteBackup(backup);

        // 2. Write frame
        const QByteArray tx = RctProtocol::makeWriteFrame(item.oid, *encoded);
        sock.write(tx);
        if (!sock.waitForBytesWritten(1500)) {
            details.append(QStringLiteral("%1: Senden fehlgeschlagen").arg(info->name));
            continue;
        }
        QThread::msleep(120);

        // 3. Readback verification
        QString verDisp = backup.newDisplay;
        QVariant effVal = item.value;
        if (auto rawVer = readRawOid(sock, parser, item.oid, 1600, 1, false)) {
            if (isSched) {
                effVal = *rawVer;
                verDisp = RctProtocol::formatScheduleSlot(RctProtocol::decodeScheduleSlot(schedIdx, *rawVer));
            } else {
                bool okVer = false;
                QVariant verVal = RctProtocol::decodeScalar(info->responseType, *rawVer, &okVer);
                if (okVer) {
                    effVal = verVal;
                    verDisp = RctProtocol::formatValue(*info, verVal);
                }
            }
        }
        applyWrittenValueToSnapshot(item.oid, effVal);
        ++okCount;
        details.append(QStringLiteral("%1: %2 → %3").arg(info->name, oldDisp, verDisp));
    }

    sock.disconnectFromHost();
    if (okCount > 0 && m_lastSnapshot.valid) {
        emit telemetryUpdated(m_lastSnapshot);
    }
    const bool allOk = (okCount == items.size());
    const QString summary = QStringLiteral("Batch abgeschlossen (%1/%2 OK):\n%3")
        .arg(okCount).arg(items.size()).arg(details.join(QLatin1Char('\n')));
    emit logMessage(allOk ? QStringLiteral("WRITE") : QStringLiteral("WARN"), summary);
    emit batchWriteCompleted(allOk, summary);
}

void RctWorker::captureConfigSnapshot(const QVector<quint32>& oids, const QString& label) {
    PriorityGuard guard{m_priorityPending};
    QTcpSocket sock;
    if (!openConnection(sock)) {
        const QString err = QStringLiteral("Snapshot fehlgeschlagen: %1").arg(sock.errorString());
        emit logMessage(QStringLiteral("ERROR"), err);
        emit configSnapshotCaptured({}, err);
        return;
    }

    FrameParser parser;
    ConfigSnapshot snap;
    snap.label = label.trimmed().isEmpty() ? QStringLiteral("Snapshot") : label.trimmed();
    snap.timestampIso = QDateTime::currentDateTime().toString(Qt::ISODate);
    snap.host = m_host;

    auto readMetaStr = [&](quint32 id, const QString& fallback) -> QString {
        auto raw = readRawOid(sock, parser, id, 2200);
        if (!raw) return fallback;
        bool ok = false;
        QVariant v = RctProtocol::decodeScalar(RctDataType::String, *raw, &ok);
        return ok ? v.toString() : fallback;
    };
    snap.deviceName = readMetaStr(oid::kDeviceName, m_lastSnapshot.deviceName);
    snap.serialNumber = readMetaStr(oid::kInverterSn, m_lastSnapshot.serialNumber);
    snap.firmwareVersion = readMetaStr(oid::kSwVersion, m_lastSnapshot.firmwareVersion);

    snap.entries.reserve(oids.size());
    for (quint32 id : oids) {
        const RctOidInfo* info = findOidById(id);
        if (!info) continue;
        auto raw = readRawOid(sock, parser, id, 2200);
        if (!raw) continue;
        ConfigSnapshotEntry e;
        e.oid = id;
        e.name = info->name;
        if (RctProtocol::isScheduleOid(id)) {
            e.value = *raw;
            e.displayText = RctProtocol::formatScheduleSlot(
                RctProtocol::decodeScheduleSlot(RctProtocol::scheduleSlotIndex(id), *raw));
        } else {
            bool ok = false;
            QVariant v = RctProtocol::decodeScalar(info->responseType, *raw, &ok);
            if (!ok) continue;
            e.value = v;
            e.displayText = RctProtocol::formatValue(*info, v);
        }
        snap.entries.append(e);
    }

    sock.disconnectFromHost();
    emit logMessage(QStringLiteral("INFO"),
        QStringLiteral("Komplett-Snapshot „%1“ erfasst (%2 Parameter).").arg(snap.label).arg(snap.entries.size()));
    emit configSnapshotCaptured(snap, {});
}

void RctWorker::applyWrittenValueToSnapshot(quint32 targetOid, const QVariant& value) {
    if (!m_lastSnapshot.valid) return;
    TelemetrySnapshot& s = m_lastSnapshot;
    if (RctProtocol::isScheduleOid(targetOid)) {
        const int idx = RctProtocol::scheduleSlotIndex(targetOid);
        QByteArray raw;
        if (value.metaType().id() == QMetaType::QByteArray) {
            raw = value.toByteArray();
        } else if (value.toString().startsWith(QStringLiteral("hex:"))) {
            raw = QByteArray::fromHex(value.toString().mid(4).toLatin1());
        }
        while (s.scheduleSlots.size() < 10) {
            ScheduleSlot empty;
            empty.index = s.scheduleSlots.size();
            s.scheduleSlots.append(empty);
        }
        if (idx >= 0 && idx < s.scheduleSlots.size()) {
            s.scheduleSlots[idx] = RctProtocol::decodeScheduleSlot(idx, raw);
        }
        return;
    }
    switch (targetOid) {
    case oid::kSocStrategy:
        s.socStrategyCode = value.toInt();
        s.socStrategyLabel = RctProtocol::socStrategyLabel(s.socStrategyCode);
        break;
    case oid::kSocMin: s.batterySocMinPct = value.toFloat() * 100.0f; break;
    case oid::kSocMax: s.batterySocMaxPct = value.toFloat() * 100.0f; break;
    case oid::kSocMinIsland: s.batterySocMinIslandPct = value.toFloat() * 100.0f; break;
    case oid::kUseGridPower: s.useGridPowerEnable = value.toBool(); break;
    case oid::kBatPowerExtern: s.batteryPowerExternW = value.toFloat(); break;
    case oid::kSocTargetSet: s.socTargetSetPct = value.toFloat() * 100.0f; break;
    case oid::kMaxSolarWp: s.maxSolarWp = value.toFloat(); break;
    case oid::kPowerReduction: s.powerReductionRatio = value.toFloat(); break;
    case oid::kCalibInterval: s.batteryCalibIntervalDays = value.toInt(); break;
    case oid::kCalibDaysInAdvance: s.batteryCalibDaysInAdvance = value.toInt(); break;
    case oid::kCalibPower: s.batteryCalibChargeW = value.toFloat(); break;
    case oid::kCalibDischargePower: s.batteryCalibDischargeW = value.toFloat(); break;
    case oid::kNextCalib: s.batteryNextCalibEpoch = static_cast<qint64>(value.toUInt()); break;
    case oid::kDispBright: s.displayBrightness = value.toInt(); break;
    case oid::kDispContrast: s.displayContrast = value.toInt(); break;
    case oid::kDispDir: s.displayRotated = value.toBool(); break;
    case oid::kRelayMode: s.relay.mode = value.toInt(); break;
    case oid::kRelayEval: s.relay.evalValue = value.toInt(); break;
    case oid::kRelayOnW: s.relay.onThresholdW = value.toFloat(); break;
    case oid::kRelayOffW: s.relay.offThresholdW = value.toFloat(); break;
    case oid::kRelayOnDelay: s.relay.onDelayS = value.toFloat(); break;
    case oid::kRelayOffDelay: s.relay.offDelayS = value.toFloat(); break;
    default: break;
    }
}

void RctWorker::saveParametersToFlash() {
    PriorityGuard guard{m_priorityPending};
    // Official RCT flash save command: com_service (0x8FC89B10), Enum value 5 ("Flash parameter")
    const RctOidInfo* comService = findOidByName(QStringLiteral("com_service"));
    if (!comService) {
        emit flashSaveCompleted(false, QStringLiteral("OID 'com_service' nicht in der Registry gefunden."));
        return;
    }

    QTcpSocket sock;
    if (!openConnection(sock)) {
        emit flashSaveCompleted(false, QStringLiteral("Verbindung fehlgeschlagen: %1").arg(sock.errorString()));
        return;
    }

    auto encoded = RctProtocol::encodeValue(comService->requestType, QVariant(5));
    if (!encoded) {
        sock.disconnectFromHost();
        emit flashSaveCompleted(false, QStringLiteral("Konnte com_service(5)-Befehl nicht kodieren."));
        return;
    }
    const QByteArray tx = RctProtocol::makeWriteFrame(comService->id, *encoded);
    sock.write(tx);
    const bool written = sock.waitForBytesWritten(2000);
    QThread::msleep(350);
    sock.disconnectFromHost();

    if (written) {
        emit logMessage(QStringLiteral("FLASH"), QStringLiteral("Parameter dauerhaft im WR-Flash gesichert (com_service = 5)."));
        emit flashSaveCompleted(true, QStringLiteral("Parameter dauerhaft im Flash gespeichert (com_service = 5)."));
    } else {
        emit flashSaveCompleted(false, QStringLiteral("Flash-Speicherbefehl konnte nicht gesendet werden."));
    }
}

void RctWorker::fetchTimeseries(quint32 loggerOid, qint64 endEpochSec) {
    PriorityGuard guard{m_priorityPending};
    QTcpSocket sock;
    if (!openConnection(sock)) {
        emit timeseriesReady(loggerOid, {}, QStringLiteral("Verbindung fehlgeschlagen: %1").arg(sock.errorString()));
        return;
    }
    FrameParser parser;
    auto reqPayload = RctProtocol::encodeValue(RctDataType::Int32, QVariant::fromValue<qint64>(endEpochSec));
    if (!reqPayload) {
        sock.disconnectFromHost();
        emit timeseriesReady(loggerOid, {}, QStringLiteral("Ungültiger Zeitstempel"));
        return;
    }
    auto resp = writeAndReadOid(sock, parser, loggerOid, *reqPayload, 5000);
    sock.disconnectFromHost();

    if (!resp) {
        emit timeseriesReady(loggerOid, {}, QStringLiteral("Keine Logger-Antwort vom Wechselrichter erhalten."));
        return;
    }
    auto pts = RctProtocol::decodeTimeseries(*resp);
    emit logMessage(QStringLiteral("INFO"), QStringLiteral("Logger-Zeitreihe 0x%1: %2 Datenpunkte geladen.")
        .arg(loggerOid, 8, 16, QLatin1Char('0')).arg(pts.size()));
    emit timeseriesReady(loggerOid, pts, {});
}

void RctWorker::fetchEventLog(qint64 endEpochSec) {
    PriorityGuard guard{m_priorityPending};
    QTcpSocket sock;
    if (!openConnection(sock)) {
        emit eventLogReady({}, QStringLiteral("Verbindung fehlgeschlagen: %1").arg(sock.errorString()));
        return;
    }
    FrameParser parser;
    auto reqPayload = RctProtocol::encodeValue(RctDataType::Int32, QVariant::fromValue<qint64>(endEpochSec));
    auto resp = writeAndReadOid(sock, parser, oid::kErrorLogTs, *reqPayload, 5000);
    sock.disconnectFromHost();

    if (!resp) {
        emit eventLogReady({}, QStringLiteral("Keine Ereignis-Log-Antwort erhalten."));
        return;
    }
    auto entries = RctProtocol::decodeEventTable(*resp);
    emit logMessage(QStringLiteral("INFO"), QStringLiteral("Ereignis-Log geladen: %1 Einträge.").arg(entries.size()));
    emit eventLogReady(entries, {});
}

void RctWorker::discoverLanInverters() {
    emit logMessage(QStringLiteral("INFO"), QStringLiteral("Starte LAN-Scan auf TCP-Port 8899…"));
    QStringList ips;
    for (const QNetworkInterface& iface : QNetworkInterface::allInterfaces()) {
        if (!(iface.flags() & QNetworkInterface::IsUp) || (iface.flags() & QNetworkInterface::IsLoopBack)) continue;
        const QString name = iface.name();
        if (name.startsWith(QStringLiteral("docker")) || name.startsWith(QStringLiteral("br-")) ||
            name.startsWith(QStringLiteral("virbr")) || name.startsWith(QStringLiteral("veth"))) continue;
        for (const QNetworkAddressEntry& entry : iface.addressEntries()) {
            const QHostAddress ip = entry.ip();
            if (ip.protocol() != QAbstractSocket::IPv4Protocol) continue;
            const quint32 ipv4 = ip.toIPv4Address();
            const quint32 base = ipv4 & 0xFFFFFF00u;
            for (quint32 host = 1; host < 255; ++host) {
                ips.append(QHostAddress(base | host).toString());
            }
        }
    }
    ips.removeDuplicates();

    // Parallel quick port check + RCT verification
    QMutex resMutex;
    QVector<DiscoveredInverter> found;
    QtConcurrent::blockingMap(ips, [&](const QString& candidateIp) {
        QTcpSocket s;
        s.connectToHost(candidateIp, 8899);
        if (!s.waitForConnected(450)) return;

        // Verify RCT protocol by reading inverter_sn
        FrameParser parser;
        s.write(RctProtocol::makeReadFrame(oid::kInverterSn));
        if (!s.waitForBytesWritten(500)) { s.abort(); return; }
        QElapsedTimer t;
        t.start();
        QString sn;
        while (t.elapsed() < 1500) {
            if (s.bytesAvailable() == 0 && !s.waitForReadyRead(350)) break;
            for (const auto& f : parser.feed(s.readAll())) {
                if (f.crcOk && f.oid == oid::kInverterSn) {
                    sn = RctProtocol::decodeScalar(RctDataType::String, f.payload).toString();
                    break;
                }
            }
            if (!sn.isEmpty()) break;
        }
        if (sn.isEmpty()) { s.abort(); return; }

        QString devName;
        s.write(RctProtocol::makeReadFrame(oid::kDeviceName));
        if (s.waitForBytesWritten(500)) {
            QElapsedTimer t2;
            t2.start();
            while (t2.elapsed() < 1000) {
                if (s.bytesAvailable() == 0 && !s.waitForReadyRead(300)) break;
                for (const auto& f : parser.feed(s.readAll())) {
                    if (f.crcOk && f.oid == oid::kDeviceName) {
                        devName = RctProtocol::decodeScalar(RctDataType::String, f.payload).toString();
                        break;
                    }
                }
                if (!devName.isEmpty()) break;
            }
        }
        s.disconnectFromHost();

        QMutexLocker lock(&resMutex);
        found.append(DiscoveredInverter{candidateIp, 8899, sn, devName});
    });

    emit logMessage(QStringLiteral("INFO"), QStringLiteral("LAN-Scan beendet: %1 RCT-Gerät(e) gefunden.").arg(found.size()));
    emit lanDiscoveryFinished(found);
}

// ============================================================================
// RctController
// ============================================================================

RctController::RctController(QObject* parent) : QObject(parent) {
    m_worker = new RctWorker();
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);

    auto flushPendingPoll = [this] {
        if (m_pendingSlowPoll || m_pendingLiveCells) {
            const bool slow = m_pendingSlowPoll;
            const bool cells = m_pendingLiveCells;
            m_pendingSlowPoll = false;
            m_pendingLiveCells = false;
            m_busy = true;
            QMetaObject::invokeMethod(m_worker, "pollTelemetry", Qt::QueuedConnection,
                                      Q_ARG(bool, slow), Q_ARG(bool, cells));
        }
    };

    connect(m_worker, &RctWorker::telemetryUpdated, this, [this, flushPendingPoll](const TelemetrySnapshot& s) {
        m_busy = false;
        emit telemetryUpdated(s);
        flushPendingPoll();
    });
    connect(m_worker, &RctWorker::pollFinished, this, [this, flushPendingPoll] {
        m_busy = false;
        flushPendingPoll();
    });
    connect(m_worker, &RctWorker::connectionError, this, [this, flushPendingPoll](const QString& e) {
        m_busy = false;
        emit connectionError(e);
        flushPendingPoll();
    });
    connect(m_worker, &RctWorker::oidsRead, this, &RctController::oidsRead);
    connect(m_worker, &RctWorker::writeCompleted, this, &RctController::writeCompleted);
    connect(m_worker, &RctWorker::batchWriteCompleted, this, &RctController::batchWriteCompleted);
    connect(m_worker, &RctWorker::configSnapshotCaptured, this, &RctController::configSnapshotCaptured);
    connect(m_worker, &RctWorker::flashSaveCompleted, this, &RctController::flashSaveCompleted);
    connect(m_worker, &RctWorker::timeseriesReady, this, &RctController::timeseriesReady);
    connect(m_worker, &RctWorker::eventLogReady, this, &RctController::eventLogReady);
    connect(m_worker, &RctWorker::lanDiscoveryFinished, this, &RctController::lanDiscoveryFinished);
    connect(m_worker, &RctWorker::logMessage, this, &RctController::logMessage);

    m_thread.start();

    m_timer.setInterval(5000);
    connect(&m_timer, &QTimer::timeout, this, &RctController::onPollTimer);
    m_timer.start();
}

RctController::~RctController() {
    m_timer.stop();
    if (m_worker) m_worker->beginPriorityOp();
    m_thread.quit();
    m_thread.wait(3000);
}

void RctController::setTarget(const QString& host, int port) {
    m_tick = 0;
    QMetaObject::invokeMethod(m_worker, "setTarget", Qt::QueuedConnection,
                              Q_ARG(QString, host), Q_ARG(int, port));
}

void RctController::setPollingIntervalMs(int ms) {
    if (ms <= 0) {
        m_timer.stop();
    } else {
        m_timer.setInterval(ms);
        if (!m_paused) m_timer.start();
    }
}

void RctController::setPollingPaused(bool paused) {
    m_paused = paused;
    if (paused) {
        m_timer.stop();
    } else if (m_timer.interval() > 0) {
        m_timer.start();
        requestImmediatePoll(false, false);
    }
}

void RctController::onPollTimer() {
    if (m_paused || m_busy) return;
    m_busy = true;
    const bool slow = (m_tick == 0 || (m_tick % 6) == 0);
    const bool cells = (m_tick == 0 || (m_tick % 12) == 0);
    ++m_tick;
    QMetaObject::invokeMethod(m_worker, "pollTelemetry", Qt::QueuedConnection,
                              Q_ARG(bool, slow), Q_ARG(bool, cells));
}

void RctController::requestImmediatePoll(bool includeSlow, bool includeLiveCells) {
    if (m_busy) {
        m_pendingSlowPoll |= includeSlow;
        m_pendingLiveCells |= includeLiveCells;
        return;
    }
    m_busy = true;
    QMetaObject::invokeMethod(m_worker, "pollTelemetry", Qt::QueuedConnection,
                              Q_ARG(bool, includeSlow), Q_ARG(bool, includeLiveCells));
}

void RctController::requestReadOids(const QVector<quint32>& oids) {
    m_worker->beginPriorityOp();
    QMetaObject::invokeMethod(m_worker, "readOidList", Qt::QueuedConnection,
                              Q_ARG(QVector<quint32>, oids));
}

void RctController::requestWriteParameter(quint32 oid, const QVariant& value, AccessRole role) {
    m_worker->beginPriorityOp();
    QMetaObject::invokeMethod(m_worker, "writeParameter", Qt::QueuedConnection,
                              Q_ARG(quint32, oid), Q_ARG(QVariant, value),
                              Q_ARG(QString, accessRoleName(role)));
}

void RctController::requestWriteBatch(const QVector<BatchWriteItem>& items, AccessRole role) {
    m_worker->beginPriorityOp();
    QMetaObject::invokeMethod(m_worker, "writeParameterBatch", Qt::QueuedConnection,
                              Q_ARG(QVector<rct::BatchWriteItem>, items),
                              Q_ARG(QString, accessRoleName(role)));
}

void RctController::requestCaptureSnapshot(const QVector<quint32>& oids, const QString& label) {
    m_worker->beginPriorityOp();
    QMetaObject::invokeMethod(m_worker, "captureConfigSnapshot", Qt::QueuedConnection,
                              Q_ARG(QVector<quint32>, oids),
                              Q_ARG(QString, label));
}

void RctController::requestSaveFlash() {
    m_worker->beginPriorityOp();
    QMetaObject::invokeMethod(m_worker, "saveParametersToFlash", Qt::QueuedConnection);
}

void RctController::requestTimeseries(quint32 loggerOid, qint64 endEpochSec) {
    m_worker->beginPriorityOp();
    QMetaObject::invokeMethod(m_worker, "fetchTimeseries", Qt::QueuedConnection,
                              Q_ARG(quint32, loggerOid), Q_ARG(qint64, endEpochSec));
}

void RctController::requestEventLog(qint64 endEpochSec) {
    m_worker->beginPriorityOp();
    QMetaObject::invokeMethod(m_worker, "fetchEventLog", Qt::QueuedConnection,
                              Q_ARG(qint64, endEpochSec));
}

void RctController::requestLanDiscovery() {
    QMetaObject::invokeMethod(m_worker, "discoverLanInverters", Qt::QueuedConnection);
}

} // namespace rct
