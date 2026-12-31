#include "TrayNotifier.h"
#include "../ui/PlatformUi.h"

#include <QColor>
#include <QDateTime>
#include <QFont>
#include <QPainter>
#include <QPixmap>
#include <cmath>

namespace rct {

TrayNotifier::TrayNotifier(QObject* parent) : QObject(parent) {
    m_baseIcon = QIcon(QStringLiteral(":/icons/openrct.svg"));
    m_available = QSystemTrayIcon::isSystemTrayAvailable();
    if (!m_available) return;

    m_tray = new QSystemTrayIcon(m_baseIcon, this);
    m_tray->setToolTip(QStringLiteral("OpenRCT"));

    m_menu = new QMenu();
    m_statusAction = m_menu->addAction(QStringLiteral("Warte auf Wechselrichter…"));
    m_statusAction->setEnabled(false);
    m_menu->addSeparator();

    auto* showAct = m_menu->addAction(themeIcon(QStringLiteral("window-restore")),
                                      QStringLiteral("Fenster anzeigen / verstecken"));
    connect(showAct, &QAction::triggered, this, &TrayNotifier::toggleWindowRequested);

    m_pauseAction = m_menu->addAction(themeIcon(QStringLiteral("media-playback-pause")),
                                      QStringLiteral("Polling pausieren"));
    m_pauseAction->setCheckable(true);
    connect(m_pauseAction, &QAction::toggled, this, &TrayNotifier::pausePollingToggled);

    auto* presetMenu = m_menu->addMenu(themeIcon(QStringLiteral("battery")),
                                       QStringLiteral("Szenario wechseln"));
    auto addPreset = [&](const QString& label, const QString& id) {
        auto* act = presetMenu->addAction(label);
        connect(act, &QAction::triggered, this, [this, id] { emit presetRequested(id); });
    };
    addPreset(QStringLiteral("Sommer-Standard (7–97 %, Prognose)"), QStringLiteral("summer"));
    addPreset(QStringLiteral("Winter-Schonung (15–97 %)"), QStringLiteral("winter"));
    addPreset(QStringLiteral("Wallbox / Entladesperre (0 W)"), QStringLiteral("wallbox_hold"));
    addPreset(QStringLiteral("Notstrom-Reserve (SOC min 80 %)"), QStringLiteral("backup_80"));

    m_menu->addSeparator();
    auto* quitAct = m_menu->addAction(themeIcon(QStringLiteral("application-exit")),
                                      QStringLiteral("Beenden"));
    connect(quitAct, &QAction::triggered, this, &TrayNotifier::quitRequested);

    m_tray->setContextMenu(m_menu);
#ifndef Q_OS_MACOS
    // On macOS a click opens the context menu and emits activated() as well,
    // so toggling here would hide the window every time the menu is opened.
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
            emit toggleWindowRequested();
        }
    });
#endif
    m_tray->show();
}

TrayNotifier::~TrayNotifier() {
    if (m_tray) m_tray->hide();
    delete m_menu;
    m_menu = nullptr;
}

void TrayNotifier::hide() {
    if (m_tray) m_tray->hide();
}

void TrayNotifier::setAlertSettings(const AlertSettings& settings) {
    m_settings = settings;
    if (m_available && m_tray && !m_settings.showSocBadge) {
        m_tray->setIcon(m_baseIcon);
        m_lastBadgeSoc = -1;
    }
}

void TrayNotifier::setPausedState(bool paused) {
    if (!m_pauseAction) return;
    const bool prev = m_pauseAction->blockSignals(true);
    m_pauseAction->setChecked(paused);
    m_pauseAction->setText(paused ? QStringLiteral("Polling fortsetzen") : QStringLiteral("Polling pausieren"));
    m_pauseAction->blockSignals(prev);
}

QIcon TrayNotifier::makeBadgeIcon(int socPct, bool hasWarning) const {
    QPixmap pm(64, 64);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    m_baseIcon.paint(&p, QRect(0, 0, 56, 56));

    const QColor pillColor = hasWarning ? QColor(220, 38, 38)
                           : socPct >= 50 ? QColor(16, 185, 129)
                           : socPct >= 20 ? QColor(245, 158, 11)
                           : QColor(239, 68, 68);
    const QRect badgeRect(18, 34, 44, 26);
    p.setPen(QPen(QColor(17, 24, 39, 200), 2));
    p.setBrush(pillColor);
    p.drawRoundedRect(badgeRect, 8, 8);

    QFont f = p.font();
    f.setPixelSize(16);
    f.setBold(true);
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(badgeRect, Qt::AlignCenter, QString::number(qBound(0, socPct, 100)));
    return QIcon(pm);
}

void TrayNotifier::notify(const QString& title, const QString& body, QSystemTrayIcon::MessageIcon icon) {
    if (!m_available || !m_tray || !QSystemTrayIcon::supportsMessages()) return;
    m_tray->showMessage(title, body, icon, 7000);
}

void TrayNotifier::onTelemetry(const TelemetrySnapshot& s) {
    if (!s.valid) return;

    const qint64 nowSec = QDateTime::currentSecsSinceEpoch();
    const int socInt = qRound(s.batterySocPct);
    const bool hasFault = !s.activeFaults.isEmpty();

    if (m_available && m_tray) {
        const QString pvStr = QStringLiteral("%1 kW").arg(s.pvTotalPower() / 1000.0f, 0, 'f', 2);
        const QString gridStr = QStringLiteral("%1 W").arg(s.gridPowerSum, 0, 'f', 0);
        const QString tip = QStringLiteral("OpenRCT\nPV: %1  |  SOC: %2 %\nNetz: %3 (%4)")
            .arg(pvStr)
            .arg(s.batterySocPct, 0, 'f', 1)
            .arg(gridStr, s.gridPowerSum > 10.0f ? QStringLiteral("Bezug") : QStringLiteral("Einspeisung"));
        m_tray->setToolTip(tip);
        if (m_statusAction) {
            m_statusAction->setText(QStringLiteral("PV %1 · SOC %2 % · Netz %3").arg(pvStr).arg(socInt).arg(gridStr));
        }

        const bool warn = hasFault || !s.isGrid;
        if (m_settings.showSocBadge && (socInt != m_lastBadgeSoc || warn != m_lastBadgeWarn)) {
            m_tray->setIcon(makeBadgeIcon(socInt, warn));
            m_lastBadgeSoc = socInt;
            m_lastBadgeWarn = warn;
        }
    }

    // State-transition & cooldown-gated notifications
    QSet<int> currentFaultBits;
    for (const auto& f : s.activeFaults) currentFaultBits.insert(f.bit);

    if (m_hasPrevState) {
        if (m_settings.notifyFaults) {
            for (const auto& f : s.activeFaults) {
                if (!m_prevFaultBits.contains(f.bit)) {
                    notify(QStringLiteral("RCT Störung (Bit #%1)").arg(f.bit),
                           f.description, QSystemTrayIcon::Critical);
                    break;
                }
            }
        }

        if (m_settings.notifyGridLoss && m_prevIsGrid && !s.isGrid) {
            notify(QStringLiteral("RCT Netzausfall / Inselbetrieb"),
                   QStringLiteral("Der Wechselrichter meldet Inselbetrieb (prim_sm.island_flag, Bit 0)."),
                   QSystemTrayIcon::Critical);
        } else if (m_settings.notifyGridLoss && !m_prevIsGrid && s.isGrid) {
            notify(QStringLiteral("RCT Netz wiederhergestellt"),
                   QStringLiteral("Der Wechselrichter läuft wieder netzgekoppelt."),
                   QSystemTrayIcon::Information);
        }

        if (m_settings.notifyDerating && (nowSec - m_lastDeratingAlertSec) >= 900) {
            if (s.tempSink1C >= s.sinkDeratingC - 5.0f || s.tempSink2C >= s.batDeratingC - 5.0f) {
                m_lastDeratingAlertSec = nowSec;
                notify(QStringLiteral("RCT Temperatur-Hinweis"),
                       QStringLiteral("Kühlkörper: %1 °C (Limit %2 °C) · Steller: %3 °C (Limit %4 °C)")
                           .arg(s.tempSink1C, 0, 'f', 1).arg(s.sinkDeratingC, 0, 'f', 0)
                           .arg(s.tempSink2C, 0, 'f', 1).arg(s.batDeratingC, 0, 'f', 0),
                       QSystemTrayIcon::Warning);
            }
        }

        const int spread = s.maxCellSpreadMv();
        if (m_settings.notifyCellSpread && spread > m_settings.cellSpreadThresholdMv &&
            (nowSec - m_lastSpreadAlertSec) >= 900) {
            m_lastSpreadAlertSec = nowSec;
            notify(QStringLiteral("RCT Zellspannungs-Drift (%1 mV)").arg(spread),
                   QStringLiteral("Max. Spread liegt über dem Schwellwert von %1 mV.").arg(m_settings.cellSpreadThresholdMv),
                   QSystemTrayIcon::Warning);
        }

        const float exportW = -s.gridPowerSum; // negative gridPowerSum = export
        if (m_settings.notifyPvSurplus && s.batterySocPct >= 95.0f &&
            exportW >= static_cast<float>(m_settings.pvSurplusThresholdW) &&
            (nowSec - m_lastSurplusAlertSec) >= 1800) {
            m_lastSurplusAlertSec = nowSec;
            notify(QStringLiteral("PV-Überschuss verfügbar!"),
                   QStringLiteral("Akku bei %1 % und %2 W Einspeisung — ideal für Waschmaschine, Spüler oder E-Auto.")
                       .arg(s.batterySocPct, 0, 'f', 0).arg(exportW, 0, 'f', 0),
                   QSystemTrayIcon::Information);
        }
    }

    m_hasPrevState = true;
    m_prevIsGrid = s.isGrid;
    m_prevFaultBits = currentFaultBits;
}

} // namespace rct
