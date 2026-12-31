#include "TariffManager.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <algorithm>
#include <cmath>

namespace rct {

namespace {
constexpr quint32 kOidSocStrategy = 0xF168B748u;
constexpr quint32 kOidUseGridPower = 0x36A9E9A6u;
constexpr quint32 kOidBatPowerExtern = 0xBD008E29u;
} // namespace

TariffManager::TariffManager(QObject* parent) : QObject(parent) {}

QVector<TariffPriceSlot> TariffManager::parseAwattarJson(const QByteArray& json, double surchargeCt, double vatPct, QString* errOut) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errOut) *errOut = QStringLiteral("Ungültige aWATTar JSON-Antwort: %1").arg(pe.errorString());
        return {};
    }
    const QJsonArray arr = doc.object().value(QStringLiteral("data")).toArray();
    if (arr.isEmpty()) {
        if (errOut) *errOut = QStringLiteral("Keine Preisdaten in der aWATTar-Antwort enthalten.");
        return {};
    }

    QVector<TariffPriceSlot> out;
    out.reserve(arr.size());
    const double vatFactor = 1.0 + qMax(0.0, vatPct) / 100.0;
    for (const auto& v : arr) {
        if (!v.isObject()) continue;
        const QJsonObject o = v.toObject();
        const qint64 startMs = static_cast<qint64>(o.value(QStringLiteral("start_timestamp")).toDouble(0.0));
        const qint64 endMs = static_cast<qint64>(o.value(QStringLiteral("end_timestamp")).toDouble(0.0));
        if (startMs <= 0 || endMs <= startMs) continue;
        const double marketEurMwh = o.value(QStringLiteral("marketprice")).toDouble(0.0);
        // 1 EUR/MWh = 0.1 ct/kWh
        const double grossCt = ((marketEurMwh / 10.0) + surchargeCt) * vatFactor;

        TariffPriceSlot slot;
        slot.startEpochSec = startMs / 1000;
        slot.endEpochSec = endMs / 1000;
        slot.marketEurMwh = marketEurMwh;
        slot.grossCtKwh = grossCt;
        out.append(slot);
    }

    std::sort(out.begin(), out.end(), [](const TariffPriceSlot& a, const TariffPriceSlot& b) {
        return a.startEpochSec < b.startEpochSec;
    });
    return out;
}

QVector<TariffPriceSlot> TariffManager::parseTibberJson(const QByteArray& json, QString* errOut) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errOut) *errOut = QStringLiteral("Ungültige Tibber JSON-Antwort: %1").arg(pe.errorString());
        return {};
    }
    const QJsonObject root = doc.object();
    if (root.contains(QStringLiteral("errors"))) {
        const QJsonArray errs = root.value(QStringLiteral("errors")).toArray();
        if (!errs.isEmpty() && errOut) {
            *errOut = errs.first().toObject().value(QStringLiteral("message")).toString(QStringLiteral("Tibber API Fehler"));
        }
        return {};
    }

    const QJsonArray homes = root.value(QStringLiteral("data")).toObject()
                                 .value(QStringLiteral("viewer")).toObject()
                                 .value(QStringLiteral("homes")).toArray();
    if (homes.isEmpty()) {
        if (errOut) *errOut = QStringLiteral("Kein Zuhause (home) im Tibber-Konto gefunden.");
        return {};
    }
    const QJsonObject priceInfo = homes.first().toObject()
                                       .value(QStringLiteral("currentSubscription")).toObject()
                                       .value(QStringLiteral("priceInfo")).toObject();

    QVector<TariffPriceSlot> out;
    auto appendArr = [&](const QJsonArray& arr) {
        for (const auto& v : arr) {
            if (!v.isObject()) continue;
            const QJsonObject o = v.toObject();
            const QDateTime dt = QDateTime::fromString(o.value(QStringLiteral("startsAt")).toString(), Qt::ISODate);
            if (!dt.isValid()) continue;
            const double totalEurKwh = o.value(QStringLiteral("total")).toDouble(0.0);
            const double energyEurKwh = o.value(QStringLiteral("energy")).toDouble(0.0);

            TariffPriceSlot slot;
            slot.startEpochSec = dt.toSecsSinceEpoch();
            slot.endEpochSec = slot.startEpochSec + 3600;
            slot.grossCtKwh = totalEurKwh * 100.0;
            slot.marketEurMwh = energyEurKwh * 1000.0;
            out.append(slot);
        }
    };
    appendArr(priceInfo.value(QStringLiteral("today")).toArray());
    appendArr(priceInfo.value(QStringLiteral("tomorrow")).toArray());

    if (out.isEmpty() && errOut) {
        *errOut = QStringLiteral("Keine Stundenpreise in der Tibber-Antwort gefunden.");
    }
    std::sort(out.begin(), out.end(), [](const TariffPriceSlot& a, const TariffPriceSlot& b) {
        return a.startEpochSec < b.startEpochSec;
    });
    qint64 stepSec = 3600;
    for (int i = 0; i + 1 < out.size(); ++i) {
        const qint64 gap = out[i + 1].startEpochSec - out[i].startEpochSec;
        if (gap >= 300 && gap <= 3600) {
            stepSec = qMin(stepSec, gap);
        }
    }
    for (int i = 0; i < out.size(); ++i) {
        qint64 endSec = out[i].startEpochSec + stepSec;
        if (i + 1 < out.size()) {
            const qint64 gap = out[i + 1].startEpochSec - out[i].startEpochSec;
            if (gap >= 300 && gap <= 3600) {
                endSec = out[i + 1].startEpochSec;
            }
        }
        out[i].endEpochSec = endSec;
    }
    return out;
}

std::optional<TariffPriceSlot> TariffManager::currentSlot(const QVector<TariffPriceSlot>& priceSlots, qint64 nowEpochSec) {
    for (const auto& s : priceSlots) {
        if (nowEpochSec >= s.startEpochSec && nowEpochSec < s.endEpochSec) {
            return s;
        }
    }
    return std::nullopt;
}

TariffDecision TariffManager::evaluateAutomation(const TariffAutomationConfig& cfg,
                                                 const QVector<TariffPriceSlot>& priceSlots,
                                                 const TelemetrySnapshot& snap,
                                                 qint64 nowEpochSec) {
    TariffDecision dec;
    if (!cfg.enabled) {
        dec.reason = QStringLiteral("Automatik deaktiviert.");
        return dec;
    }
    auto cur = currentSlot(priceSlots, nowEpochSec);
    if (!cur) {
        dec.reason = QStringLiteral("Kein aktueller Preis-Slot vorhanden.");
        return dec;
    }

    const double price = cur->grossCtKwh;
    const double targetPowerCharge = -std::abs(static_cast<double>(qMax(200, cfg.chargePowerW)));

    if (price <= cfg.chargeMaxCt && snap.batterySocPct < cfg.chargeTargetSoc - 0.5) {
        dec.action = TariffAction::ForceCharge;
        dec.reason = QStringLiteral("Günstiger Strom (%1 ct/kWh ≤ %2 ct/kWh) & SOC %3 % < %4 % → Netz-Zwangsladung (%5 W)")
            .arg(price, 0, 'f', 1).arg(cfg.chargeMaxCt, 0, 'f', 1)
            .arg(snap.batterySocPct, 0, 'f', 1).arg(cfg.chargeTargetSoc, 0, 'f', 0)
            .arg(qMax(200, cfg.chargePowerW));

        if (!snap.useGridPowerEnable || snap.socStrategyCode != 2 || std::abs(snap.batteryPowerExternW - targetPowerCharge) > 50.0) {
            if (!snap.useGridPowerEnable) {
                dec.writes.append({kOidUseGridPower, true, QStringLiteral("false")});
            }
            dec.writes.append({kOidSocStrategy, 2, QString::number(snap.socStrategyCode)});
            dec.writes.append({kOidBatPowerExtern, targetPowerCharge, QStringLiteral("%1 W").arg(snap.batteryPowerExternW, 0, 'f', 0)});
        }
        return dec;
    }

    if (cfg.holdDischargeEnabled && price <= cfg.holdMaxCt) {
        dec.action = TariffAction::HoldDischarge;
        dec.reason = QStringLiteral("Preis (%1 ct/kWh ≤ %2 ct/kWh) → Entladung pausieren (Akku schonen)")
            .arg(price, 0, 'f', 1).arg(cfg.holdMaxCt, 0, 'f', 1);

        if (snap.socStrategyCode != 2 || std::abs(snap.batteryPowerExternW) > 50.0) {
            dec.writes.append({kOidSocStrategy, 2, QString::number(snap.socStrategyCode)});
            dec.writes.append({kOidBatPowerExtern, 0.0, QStringLiteral("%1 W").arg(snap.batteryPowerExternW, 0, 'f', 0)});
        }
        return dec;
    }

    dec.action = TariffAction::ReturnNormal;
    dec.reason = QStringLiteral("Normalpreis (%1 ct/kWh) → Interner Automatikbetrieb (Prognose)")
        .arg(price, 0, 'f', 1);
    if (snap.socStrategyCode == 2) {
        dec.writes.append({kOidBatPowerExtern, 0.0, QStringLiteral("%1 W").arg(snap.batteryPowerExternW, 0, 'f', 0)});
        dec.writes.append({kOidSocStrategy, 4, QString::number(snap.socStrategyCode)});
    }
    return dec;
}

void TariffManager::fetchPrices(const TariffAutomationConfig& cfg) {
    QNetworkReply* reply = nullptr;
    if (cfg.provider == TariffProvider::AwattarDE || cfg.provider == TariffProvider::AwattarAT) {
        const QString base = (cfg.provider == TariffProvider::AwattarAT)
            ? QStringLiteral("https://api.awattar.at/v1/marketdata")
            : QStringLiteral("https://api.awattar.de/v1/marketdata");
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        const qint64 startMs = nowMs - 2LL * 3600LL * 1000LL;
        const qint64 endMs = nowMs + 36LL * 3600LL * 1000LL;
        QNetworkRequest req(QUrl(QStringLiteral("%1?start=%2&end=%3").arg(base).arg(startMs).arg(endMs)));
        req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("OpenRCT/2.0.0"));
        reply = m_nam.get(req);
    } else {
        if (cfg.tibberToken.trimmed().isEmpty()) {
            emit pricesUpdated({}, QStringLiteral("Bitte einen gültigen Tibber API-Token eingeben."));
            return;
        }
        QNetworkRequest req(QUrl(QStringLiteral("https://api.tibber.com/v1-beta/gql")));
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        req.setRawHeader("Authorization", QByteArray("Bearer ") + cfg.tibberToken.trimmed().toUtf8());
        const QByteArray body = R"({"query":"{ viewer { homes { currentSubscription { priceInfo { today { total energy startsAt } tomorrow { total energy startsAt } } } } } }"})";
        reply = m_nam.post(req, body);
    }

    const TariffProvider prov = cfg.provider;
    const double surcharge = cfg.surchargeCtKwh;
    const double vat = cfg.vatPct;
    connect(reply, &QNetworkReply::finished, this, [this, reply, prov, surcharge, vat] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            emit pricesUpdated({}, QStringLiteral("Netzwerkfehler beim Preisabruf: %1").arg(reply->errorString()));
            return;
        }
        const QByteArray payload = reply->readAll();
        QString err;
        QVector<TariffPriceSlot> priceSlots = (prov == TariffProvider::Tibber)
            ? parseTibberJson(payload, &err)
            : parseAwattarJson(payload, surcharge, vat, &err);
        emit pricesUpdated(priceSlots, err);
    });
}

} // namespace rct
