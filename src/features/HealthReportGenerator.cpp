#include "HealthReportGenerator.h"

#include <QDateTime>
#include <QFile>
#include <QTextStream>
#include <algorithm>

#ifdef QT_PRINTSUPPORT_LIB
#include <QPageLayout>
#include <QPageSize>
#include <QPrinter>
#include <QTextDocument>
#endif

namespace rct {

EconomicsSummary HealthReportGenerator::computeEconomics(double acKwh, double loadKwh, double gridLoadKwh,
                                                         double gridFeedKwh, double batUsedKwh, double batEffPct,
                                                         const EconomicsConfig& cfg) {
    Q_UNUSED(acKwh);
    EconomicsSummary sum;
    sum.selfUseKwh = qMax(0.0, loadKwh - gridLoadKwh);
    const double gridEur = cfg.gridPriceCtKwh / 100.0;
    const double feedEur = cfg.feedInCtKwh / 100.0;

    sum.selfUseSavingsEur = sum.selfUseKwh * gridEur;
    sum.feedInEur = qMax(0.0, gridFeedKwh) * feedEur;
    sum.gridCostEur = qMax(0.0, gridLoadKwh) * gridEur;
    sum.totalBenefitEur = sum.selfUseSavingsEur + sum.feedInEur;

    // Net benefit per kWh discharged from battery = avoided grid buy minus lost feed-in (adjusted for round-trip efficiency)
    const double eff = (batEffPct > 10.0 && batEffPct <= 100.0) ? (batEffPct / 100.0) : 0.90;
    const double perKwhGain = qMax(0.0, gridEur - (feedEur / eff));
    sum.batteryBenefitEur = qMax(0.0, batUsedKwh) * perKwhGain;

    sum.autarkyPct = (loadKwh > 0.05) ? qBound(0.0, (sum.selfUseKwh / loadKwh) * 100.0, 100.0) : 0.0;
    return sum;
}

QString HealthReportGenerator::buildHtmlReport(const TelemetrySnapshot& s, const EconomicsConfig& econ) {
    const QString generatedAt = QDateTime::currentDateTime().toString(QStringLiteral("dd.MM.yyyy HH:mm:ss"));
    const QString calibDate = s.batteryNextCalibEpoch > 0
        ? QDateTime::fromSecsSinceEpoch(s.batteryNextCalibEpoch).toString(QStringLiteral("dd.MM.yyyy"))
        : QStringLiteral("—");
    const int calibDays = s.daysUntilCalibration();
    const QString calibNote = (calibDays >= 0) ? QStringLiteral(" (in %1 Tagen)").arg(calibDays) : QString();

    const EconomicsSummary totalEcon = computeEconomics(
        s.eAcTotal, s.eLoadTotal, s.eGridLoadTotal, s.eGridFeedTotal,
        s.batteryUsedKwh, s.batteryEfficiencyPct, econ);
    const EconomicsSummary yearEcon = computeEconomics(
        s.eAcYear, s.eLoadYear, s.eGridLoadYear, s.eGridFeedYear,
        0.0, s.batteryEfficiencyPct, econ);

    QString faultRows;
    if (s.activeFaults.isEmpty()) {
        faultRows = QStringLiteral("<tr><td colspan=\"2\" class=\"ok\">Status OK — Keine aktiven Störungen (0 / 128 Bits gesetzt)</td></tr>");
    } else {
        for (const auto& f : s.activeFaults) {
            faultRows += QStringLiteral("<tr><td class=\"warn\">Bit #%1</td><td>%2</td></tr>")
                .arg(f.bit).arg(f.description.toHtmlEscaped());
        }
    }

    QString moduleRows;
    for (const auto& m : s.modules) {
        int minV = 0, maxV = 0, minCell = 0, maxCell = 0;
        double minT = 0.0, maxT = 0.0, sumR = 0.0, maxR = 0.0;
        int rCount = 0;
        if (!m.liveCells.isEmpty()) {
            minV = maxV = m.liveCells[0].voltageMv;
            minCell = maxCell = m.liveCells[0].cellIndex + 1;
            minT = maxT = m.liveCells[0].tempC;
            for (const auto& c : m.liveCells) {
                if (c.voltageMv > 0 && c.voltageMv < minV) { minV = c.voltageMv; minCell = c.cellIndex + 1; }
                if (c.voltageMv > maxV) { maxV = c.voltageMv; maxCell = c.cellIndex + 1; }
                if (c.tempC < minT) minT = c.tempC;
                if (c.tempC > maxT) maxT = c.tempC;
                if (c.resistanceMOhm > 0.0) {
                    sumR += c.resistanceMOhm;
                    if (c.resistanceMOhm > maxR) maxR = c.resistanceMOhm;
                    ++rCount;
                }
            }
        }
        const int spread = maxV - minV;
        const double avgR = (rCount > 0) ? (sumR / rCount) : 0.0;
        moduleRows += QStringLiteral(
            "<tr>"
            "<td><b>Modul #%1</b><br><span class=\"muted\">SN %2 · FW %3</span></td>"
            "<td>%4</td>"
            "<td>%5 mV (Z%6) – %7 mV (Z%8)</td>"
            "<td class=\"%9\"><b>%10 mV</b></td>"
            "<td>%11 – %12 °C</td>"
            "<td>Ø %13 mΩ (Max %14 mΩ)</td>"
            "<td>%15 V (Z%16) – %17 V (Z%18)</td>"
            "</tr>")
            .arg(m.index + 1)
            .arg(m.serialNumber.toHtmlEscaped())
            .arg(m.swVersion)
            .arg(m.cycles)
            .arg(minV).arg(minCell).arg(maxV).arg(maxCell)
            .arg(spread > 35 ? QStringLiteral("warn") : QStringLiteral("ok"))
            .arg(spread)
            .arg(minT, 0, 'f', 0).arg(maxT, 0, 'f', 0)
            .arg(avgR, 0, 'f', 2).arg(maxR, 0, 'f', 2)
            .arg(m.histUMin, 0, 'f', 3).arg(m.histUMinCell)
            .arg(m.histUMax, 0, 'f', 3).arg(m.histUMaxCell);
    }
    if (moduleRows.isEmpty()) {
        moduleRows = QStringLiteral("<tr><td colspan=\"7\" class=\"muted\">Keine Batteriemodul-Daten vorhanden.</td></tr>");
    }

    const QString isoOk = (s.isoRisoMOhm >= s.isoRminMOhm) ? QStringLiteral("OK") : QStringLiteral("UNTER GRENZWERT!");
    const QString isoCls = (s.isoRisoMOhm >= s.isoRminMOhm) ? QStringLiteral("ok") : QStringLiteral("warn");

    return QStringLiteral(R"HTML(<!DOCTYPE html>
<html lang="de">
<head>
<meta charset="utf-8" />
<title>OpenRCT – Wartungs- &amp; Gesundheitsbericht</title>
<style>
  body { font-family: "Noto Sans", "DejaVu Sans", sans-serif; color: #1f2937; margin: 22px; font-size: 10pt; }
  h1 { font-size: 18pt; margin: 0 0 4px 0; color: #0f766e; }
  h2 { font-size: 12pt; margin: 18px 0 6px 0; padding-bottom: 3px; border-bottom: 2px solid #0d9488; color: #111827; }
  .sub { color: #6b7280; font-size: 9pt; margin-bottom: 14px; }
  .muted { color: #6b7280; font-size: 8.5pt; }
  table { width: 100%; border-collapse: collapse; margin-top: 6px; font-size: 9pt; }
  th, td { border: 1px solid #d1d5db; padding: 6px 8px; text-align: left; vertical-align: top; }
  th { background: #f3f4f6; font-weight: bold; color: #111827; }
  .ok { color: #047857; font-weight: bold; }
  .warn { color: #b91c1c; font-weight: bold; }
  .kpi td { width: 25%; background: #f9fafb; }
  .kpi .val { font-size: 13pt; font-weight: bold; color: #111827; }
  .footer { margin-top: 22px; font-size: 8pt; color: #6b7280; border-top: 1px solid #e5e7eb; padding-top: 6px; }
</style>
</head>
<body>
  <h1>OpenRCT — Wartungs- &amp; Gesundheitsbericht</h1>
  <div class="sub">
    Gerät: <b>%1</b> &nbsp;|&nbsp; Seriennummer: <b>%2</b> &nbsp;|&nbsp; Firmware: <b>%3</b> (Werk: %4) &nbsp;|&nbsp; Erstellt am: %5
  </div>

  <table class="kpi">
    <tr>
      <td><div class="muted">Batterie-Gesundheit (SOH)</div><div class="val">%6 %</div><div class="muted">%7 Zyklen · %8 % Effizienz</div></td>
      <td><div class="muted">Max. Zellspannungs-Spread</div><div class="val">%9 mV</div><div class="muted">%10 Module aktiv</div></td>
      <td><div class="muted">Isolationswiderstand (Riso)</div><div class="val %11">%12 MΩ</div><div class="muted">Min %13 MΩ · %14</div></td>
      <td><div class="muted">Gesamt-Autarkie</div><div class="val">%15 %</div><div class="muted">Vorteil gesamt: %16 €</div></td>
    </tr>
  </table>

  <h2>1. Anlagenstatus &amp; 128-Bit-Fehlerdiagnose</h2>
  <table>
    <tr><th>Betriebszustand</th><td>%17</td><th>Netzstatus</th><td>%18</td></tr>
    <tr><th>BMS Seriennummer / FW</th><td>%19 / FW %20</td><th>Flash-Zyklen (Schreib / Lösch)</th><td>%21 / %22</td></tr>
    <tr><th>Temperaturen (Kern / KK / Steller)</th><td>%23 °C / %24 °C / %25 °C</td><th>Isolation (Rp / Rn)</th><td>%26 MΩ / %27 MΩ</td></tr>
  </table>
  <table>
    <tr><th style="width:120px;">Fehler-Bit</th><th>Beschreibung</th></tr>
    %28
  </table>

  <h2>2. Batterie-BMS &amp; Kalibrierungsstatus</h2>
  <table>
    <tr><th>SOC / Ziel-SOC</th><td>%29 % / %30 %</td><th>Min / Max / Insel-SOC</th><td>%31 % / %32 % / %33 %</td></tr>
    <tr><th>Spannung / Strom / Temp.</th><td>%34 V / %35 A / %36 °C</td><th>Nächste Kalibrierung</th><td>%37%38 (Intervall %39 Tage)</td></tr>
    <tr><th>Geladen / Entladen gesamt</th><td>%40 kWh / %41 kWh</td><th>Kapazität</th><td>%42 Ah</td></tr>
  </table>

  <h2>3. Einzelzellen-Diagnose je Batteriemodul</h2>
  <table>
    <tr>
      <th>Modul</th><th>Zyklen</th><th>Live-Spannung (Min–Max)</th><th>Spread Δ</th>
      <th>Live-Temp.</th><th>Innenwiderstand</th><th>Historische Grenzen</th>
    </tr>
    %43
  </table>

  <h2>4. Energiebilanzen &amp; Wirtschaftlichkeit</h2>
  <div class="muted">Annahmen: Bezugspreis %44 ct/kWh · Einspeisevergütung %45 ct/kWh</div>
  <table>
    <tr><th>Zeitraum</th><th>PV (DC)</th><th>WR (AC)</th><th>Verbrauch</th><th>Netzbezug</th><th>Einspeisung</th><th>Wirtschaftl. Vorteil</th></tr>
    <tr><td><b>Heute</b></td><td>%46 kWh</td><td>%47 kWh</td><td>%48 kWh</td><td>%49 kWh</td><td>%50 kWh</td><td>—</td></tr>
    <tr><td><b>Monat</b></td><td>%51 kWh</td><td>%52 kWh</td><td>%53 kWh</td><td>%54 kWh</td><td>%55 kWh</td><td>—</td></tr>
    <tr><td><b>Jahr</b></td><td>%56 kWh</td><td>%57 kWh</td><td>%58 kWh</td><td>%59 kWh</td><td>%60 kWh</td><td>%61 €</td></tr>
    <tr><td><b>Gesamt</b></td><td>%62 kWh</td><td>%63 kWh</td><td>%64 kWh</td><td>%65 kWh</td><td>%66 kWh</td><td><b>%67 €</b> (davon Akku: %68 €)</td></tr>
  </table>

  <div class="footer">
    Lokal erstellt durch OpenRCT v2.0.0 (ohne Cloud-Übertragung). Alle Angaben basieren auf den live ausgelesenen Registern des Wechselrichters.
  </div>
</body>
</html>)HTML")
        .arg(s.deviceName.toHtmlEscaped())
        .arg(s.serialNumber.toHtmlEscaped())
        .arg(s.firmwareVersion.toHtmlEscaped())
        .arg(s.factoryFirmware.toHtmlEscaped())
        .arg(generatedAt)
        .arg(s.batterySohPct, 0, 'f', 1)
        .arg(s.batteryCycles)
        .arg(s.batteryEfficiencyPct, 0, 'f', 1)
        .arg(s.maxCellSpreadMv())
        .arg(s.modules.size())
        .arg(isoCls)
        .arg(s.isoRisoMOhm, 0, 'f', 2)
        .arg(s.isoRminMOhm, 0, 'f', 2)
        .arg(isoOk)
        .arg(totalEcon.autarkyPct, 0, 'f', 1)
        .arg(totalEcon.totalBenefitEur, 0, 'f', 2)
        .arg(s.inverterStateLabel.toHtmlEscaped())
        .arg(s.isGrid ? QStringLiteral("Netzgekoppelt (OK)") : QStringLiteral("Inselbetrieb / Netzausfall"))
        .arg(s.bmsSerial.toHtmlEscaped())
        .arg(s.bmsSwVersion)
        .arg(s.flashWriteCycles)
        .arg(s.flashEraseCycles)
        .arg(s.tempCoreC, 0, 'f', 1)
        .arg(s.tempSink1C, 0, 'f', 1)
        .arg(s.tempSink2C, 0, 'f', 1)
        .arg(s.isoRpMOhm, 0, 'f', 2)
        .arg(s.isoRnMOhm, 0, 'f', 2)
        .arg(faultRows)
        .arg(s.batterySocPct, 0, 'f', 1)
        .arg(s.batterySocTargetPct, 0, 'f', 1)
        .arg(s.batterySocMinPct, 0, 'f', 0)
        .arg(s.batterySocMaxPct, 0, 'f', 0)
        .arg(s.batterySocMinIslandPct, 0, 'f', 0)
        .arg(s.batteryVoltage, 0, 'f', 1)
        .arg(s.batteryCurrent, 0, 'f', 2)
        .arg(s.batteryTempC, 0, 'f', 1)
        .arg(calibDate)
        .arg(calibNote)
        .arg(s.batteryCalibIntervalDays)
        .arg(s.batteryStoredKwh, 0, 'f', 1)
        .arg(s.batteryUsedKwh, 0, 'f', 1)
        .arg(s.batteryAhCapacity, 0, 'f', 2)
        .arg(moduleRows)
        .arg(econ.gridPriceCtKwh, 0, 'f', 1)
        .arg(econ.feedInCtKwh, 0, 'f', 1)
        .arg(s.pvDayTotalKwh(), 0, 'f', 2)
        .arg(s.eAcDay, 0, 'f', 2)
        .arg(s.eLoadDay, 0, 'f', 2)
        .arg(s.eGridLoadDay, 0, 'f', 2)
        .arg(s.eGridFeedDay, 0, 'f', 2)
        .arg(s.ePvMonth, 0, 'f', 1)
        .arg(s.eAcMonth, 0, 'f', 1)
        .arg(s.eLoadMonth, 0, 'f', 1)
        .arg(s.eGridLoadMonth, 0, 'f', 1)
        .arg(s.eGridFeedMonth, 0, 'f', 1)
        .arg(s.ePvYear, 0, 'f', 1)
        .arg(s.eAcYear, 0, 'f', 1)
        .arg(s.eLoadYear, 0, 'f', 1)
        .arg(s.eGridLoadYear, 0, 'f', 1)
        .arg(s.eGridFeedYear, 0, 'f', 1)
        .arg(yearEcon.totalBenefitEur, 0, 'f', 2)
        .arg(s.ePvTotal, 0, 'f', 1)
        .arg(s.eAcTotal, 0, 'f', 1)
        .arg(s.eLoadTotal, 0, 'f', 1)
        .arg(s.eGridLoadTotal, 0, 'f', 1)
        .arg(s.eGridFeedTotal, 0, 'f', 1)
        .arg(totalEcon.totalBenefitEur, 0, 'f', 2)
        .arg(totalEcon.batteryBenefitEur, 0, 'f', 2);
}

bool HealthReportGenerator::exportToHtml(const QString& filePath, const TelemetrySnapshot& s, const EconomicsConfig& econ) {
    QFile f(filePath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        return false;
    }
    QTextStream out(&f);
    out << buildHtmlReport(s, econ);
    return true;
}

bool HealthReportGenerator::exportToPdf(const QString& filePath, const TelemetrySnapshot& s, const EconomicsConfig& econ, QString* errOut) {
#ifdef QT_PRINTSUPPORT_LIB
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(filePath);
    printer.setPageSize(QPageSize(QPageSize::A4));
    printer.setPageMargins(QMarginsF(12, 12, 12, 12), QPageLayout::Millimeter);

    QTextDocument doc;
    doc.setHtml(buildHtmlReport(s, econ));
    doc.print(&printer);
    const bool ok = QFile::exists(filePath) && QFile(filePath).size() > 0;
    if (!ok && errOut) *errOut = QStringLiteral("PDF-Datei konnte nicht erstellt werden.");
    return ok;
#else
    Q_UNUSED(filePath);
    Q_UNUSED(s);
    Q_UNUSED(econ);
    if (errOut) *errOut = QStringLiteral("PDF-Export ist in diesem Build nicht aktiviert (QtPrintSupport fehlt).");
    return false;
#endif
}

} // namespace rct
