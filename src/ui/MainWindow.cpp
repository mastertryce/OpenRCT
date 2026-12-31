#include "MainWindow.h"
#include "PlatformUi.h"
#include "../features/HealthReportGenerator.h"
#include "../features/SnapshotManager.h"
#include "../rct/RctProtocol.h"
#include "../rct/RctRegistryData.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QSpinBox>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>

namespace rct {

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("OpenRCT"));
    resize(1320, 840);
    setMinimumSize(1020, 680);

    m_controller = new RctController(this);
    m_proxyServer = new RctProxyServer(this);
    m_tariffManager = new TariffManager(this);
    m_tray = new TrayNotifier(this);
    m_postWritePollTimer = new QTimer(this);
    m_postWritePollTimer->setSingleShot(true);
    m_postWritePollTimer->setInterval(1200);
    connect(m_postWritePollTimer, &QTimer::timeout, this, [this] {
        m_controller->requestImmediatePoll(true, false);
    });
    m_archive.open();

    buildMenuBar();
    buildToolbar();
    buildCentralUi();
    wireSignals();
    loadSettings();

    m_analyticsPage->refreshArchive(&m_archive);
    m_controller->setTarget(m_hostEdit->text(), m_portSpin->value());
    m_controller->requestImmediatePoll(true, true);
}

void MainWindow::closeEvent(QCloseEvent* event) {
    saveSettings();
    if (!m_quitting && m_alertSettings.minimizeToTray && m_tray && m_tray->isAvailable()) {
        hide();
        event->ignore();
        return;
    }
    m_quitting = true;
    if (m_postWritePollTimer) m_postWritePollTimer->stop();
    if (m_proxyServer && m_proxyServer->isRunning()) {
        m_proxyServer->stop();
    }
    if (m_tray) m_tray->hide();
    QMainWindow::closeEvent(event);
    QCoreApplication::quit();
}

void MainWindow::quitApplication() {
    if (m_quitting) return;
    m_quitting = true;
    saveSettings();
    if (m_postWritePollTimer) m_postWritePollTimer->stop();
    if (m_proxyServer && m_proxyServer->isRunning()) {
        m_proxyServer->stop();
    }
    if (m_tray) m_tray->hide();
    hide();
    QCoreApplication::quit();
}

void MainWindow::buildMenuBar() {
    auto* fileMenu = menuBar()->addMenu(QStringLiteral("&Datei"));
    auto* reportAct = fileMenu->addAction(themeIcon(QStringLiteral("application-pdf")),
                                          QStringLiteral("Gesundheitsbericht exportieren (PDF/HTML)…"));
    connect(reportAct, &QAction::triggered, this, &MainWindow::exportHealthReportDialog);

    auto* snapAct = fileMenu->addAction(themeIcon(QStringLiteral("document-save-as")),
                                        QStringLiteral("Komplett-Snapshot erstellen…"));
    connect(snapAct, &QAction::triggered, this, [this] {
        bool ok = false;
        const QString lbl = QInputDialog::getText(
            this, QStringLiteral("Komplett-Snapshot erstellen"),
            QStringLiteral("Bezeichnung (z. B. Vor FW-Update):"), QLineEdit::Normal,
            QStringLiteral("Snapshot_%1").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd"))), &ok);
        if (ok) m_controller->requestCaptureSnapshot(SnapshotManager::curatedConfigOids(), lbl);
    });

    fileMenu->addSeparator();
    auto* trayAct = fileMenu->addAction(themeIcon(QStringLiteral("window-minimize")),
                                        QStringLiteral("In System-Tray minimieren"));
    connect(trayAct, &QAction::triggered, this, [this] {
        if (m_tray && m_tray->isAvailable()) hide();
        else showMinimized();
    });

    auto* quitAct = fileMenu->addAction(themeIcon(QStringLiteral("application-exit")),
                                        QStringLiteral("Beenden"));
    quitAct->setShortcut(QKeySequence::Quit);
    quitAct->setMenuRole(QAction::QuitRole); // macOS: moves it to the application menu
    connect(quitAct, &QAction::triggered, this, &MainWindow::quitApplication);

    auto* cfgMenu = menuBar()->addMenu(QStringLiteral("&Einstellungen"));
    auto* alertAct = cfgMenu->addAction(themeIcon(QStringLiteral("preferences-desktop-notification")),
                                        QStringLiteral("Tray & Benachrichtigungen…"));
    connect(alertAct, &QAction::triggered, this, &MainWindow::openAlertSettingsDialog);

    auto* helpMenu = menuBar()->addMenu(QStringLiteral("&Hilfe"));
    auto* aboutAct = helpMenu->addAction(themeIcon(QStringLiteral("help-about")),
                                         QStringLiteral("Über OpenRCT"));
    aboutAct->setMenuRole(QAction::AboutRole);
    connect(aboutAct, &QAction::triggered, this, [this] {
        QMessageBox::about(
            this,
            QStringLiteral("Über OpenRCT v2.0.0"),
            QStringLiteral("<b>OpenRCT v2.0.0</b><br><br>"
                           "Native C++20 / Qt6 Desktop-Anwendung für RCT Power Wechselrichter &amp; Batteriespeicher "
                           "(lokal über TCP Port 8899, ohne Cloud).<br><br>"
                           "• 897 RCT-Register &amp; 96-Zellen-Heatmap<br>"
                           "• Eingebauter OpenRCT-Proxy / Multiplexer (+ ARM64 MikroTik RB5009 Container)<br>"
                           "• 1-Klick-Szenarien, aWATTar/Tibber-Tarife &amp; Euro-Rechner<br>"
                           "• SQLite-Langzeitarchiv, PDF/HTML-Bericht &amp; Komplett-Snapshots<br>"
                           "• Überschuss-Relais, Zeitpläne &amp; Netzwerk-/Datenschutz-Check<br><br>"
                           "Lizenz: GPL-3.0-or-later"));
    });
}

void MainWindow::buildToolbar() {
    auto* tb = addToolBar(QStringLiteral("Steuerung"));
    tb->setMovable(false);
    tb->setFloatable(false);

    tb->addWidget(new QLabel(QStringLiteral(" Host: "), tb));
    m_hostEdit = new QLineEdit(QStringLiteral("192.168.178.100"), tb);
    m_hostEdit->setMaximumWidth(145);
    m_hostEdit->setPlaceholderText(QStringLiteral("IP-Adresse"));
    tb->addWidget(m_hostEdit);

    tb->addWidget(new QLabel(QStringLiteral(" : "), tb));
    m_portSpin = new QSpinBox(tb);
    m_portSpin->setRange(1, 65535);
    m_portSpin->setValue(8899);
    m_portSpin->setMaximumWidth(75);
    tb->addWidget(m_portSpin);

    auto* connectBtn = new QPushButton(themeIcon(QStringLiteral("network-connect")), QStringLiteral("Verbinden"), tb);
    connect(connectBtn, &QPushButton::clicked, this, [this] {
        saveSettings();
        m_settingsPage->clearAllDirty();
        m_overviewPage->clearChart();
        m_controller->setTarget(m_hostEdit->text(), m_portSpin->value());
        m_controller->requestImmediatePoll(true, true);
    });
    tb->addWidget(connectBtn);

    auto* scanBtn = new QPushButton(themeIcon(QStringLiteral("edit-find")), QStringLiteral("LAN-Scan"), tb);
    scanBtn->setToolTip(QStringLiteral("Sucht automatisch nach RCT Power Wechselrichtern im lokalen Netzwerk (Port 8899)"));
    connect(scanBtn, &QPushButton::clicked, this, [this] {
        m_statusConnLbl->setText(QStringLiteral("Suche im LAN (Port 8899)…"));
        m_controller->requestLanDiscovery();
    });
    tb->addWidget(scanBtn);

    tb->addSeparator();

    tb->addWidget(new QLabel(QStringLiteral(" Intervall: "), tb));
    m_intervalCombo = new QComboBox(tb);
    m_intervalCombo->addItem(QStringLiteral("3 s"), 3000);
    m_intervalCombo->addItem(QStringLiteral("5 s"), 5000);
    m_intervalCombo->addItem(QStringLiteral("10 s"), 10000);
    m_intervalCombo->addItem(QStringLiteral("30 s"), 30000);
    m_intervalCombo->addItem(QStringLiteral("Manuell"), 0);
    m_intervalCombo->setCurrentIndex(1);
    connect(m_intervalCombo, &QComboBox::currentIndexChanged, this, [this] {
        m_controller->setPollingIntervalMs(m_intervalCombo->currentData().toInt());
        saveSettings();
    });
    tb->addWidget(m_intervalCombo);

    m_pauseBtn = new QPushButton(themeIcon(QStringLiteral("media-playback-pause")), QStringLiteral("Polling pausieren"), tb);
    m_pauseBtn->setCheckable(true);
    m_pauseBtn->setToolTip(QStringLiteral("Pausiert automatische Abfragen, damit Home Assistant oder TV-App ungestört zugreifen können."));
    connect(m_pauseBtn, &QPushButton::toggled, this, [this](bool paused) {
        m_controller->setPollingPaused(paused);
        m_tray->setPausedState(paused);
        m_pauseBtn->setText(paused ? QStringLiteral("Polling fortsetzen") : QStringLiteral("Polling pausieren"));
        m_pauseBtn->setIcon(themeIcon(paused ? QStringLiteral("media-playback-start") : QStringLiteral("media-playback-pause")));
    });
    tb->addWidget(m_pauseBtn);

    auto* syncBtn = new QPushButton(themeIcon(QStringLiteral("view-refresh")), QStringLiteral("Jetzt lesen"), tb);
    connect(syncBtn, &QPushButton::clicked, this, [this] {
        m_settingsPage->clearAllDirty();
        m_controller->requestImmediatePoll(true, true);
    });
    tb->addWidget(syncBtn);

    tb->addSeparator();

    auto* spacer = new QWidget(tb);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tb->addWidget(spacer);

    tb->addWidget(new QLabel(QStringLiteral(" Berechtigung: "), tb));
    m_roleCombo = new QComboBox(tb);
    m_roleCombo->addItem(themeIcon(QStringLiteral("user-identity")), QStringLiteral("Benutzer (User)"), static_cast<int>(AccessRole::User));
    m_roleCombo->addItem(themeIcon(QStringLiteral("configure")), QStringLiteral("Installateur (Installer)"), static_cast<int>(AccessRole::Installer));
    m_roleCombo->addItem(themeIcon(QStringLiteral("dialog-warning")), QStringLiteral("Heiphoss (Experte)"), static_cast<int>(AccessRole::Heiphoss));
    connect(m_roleCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (m_updatingRoleCombo) return;
        const auto target = static_cast<AccessRole>(m_roleCombo->itemData(idx).toInt());
        if (!trySetRole(target)) {
            m_updatingRoleCombo = true;
            m_roleCombo->setCurrentIndex(static_cast<int>(m_role));
            m_updatingRoleCombo = false;
        }
    });
    tb->addWidget(m_roleCombo);
}

void MainWindow::buildCentralUi() {
    auto* central = new QWidget(this);
    auto* outerLay = new QVBoxLayout(central);
    outerLay->setContentsMargins(0, 0, 0, 0);
    outerLay->setSpacing(0);

    // Subtle elevated-role warning banner (hidden in User mode)
    m_roleBanner = new QFrame(central);
    m_roleBanner->setFrameShape(QFrame::StyledPanel);
    m_roleBanner->setVisible(false);
    auto* rbLay = new QHBoxLayout(m_roleBanner);
    rbLay->setContentsMargins(12, 6, 12, 6);
    m_roleBannerLbl = new QLabel(m_roleBanner);
    m_roleBannerLbl->setWordWrap(true);
    auto* dropBtn = new QPushButton(themeIcon(QStringLiteral("object-locked")), QStringLiteral("Zurück zu Benutzer"), m_roleBanner);
    connect(dropBtn, &QPushButton::clicked, this, [this] { trySetRole(AccessRole::User); });
    rbLay->addWidget(m_roleBannerLbl, 1);
    rbLay->addWidget(dropBtn);
    outerLay->addWidget(m_roleBanner);

    auto* body = new QHBoxLayout();
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);

    m_sidebar = new QListWidget(central);
    m_sidebar->setFixedWidth(220);
    m_sidebar->setIconSize(QSize(20, 20));
    m_sidebar->setSpacing(2);
    m_sidebar->setFrameShape(QFrame::NoFrame);

    auto addNav = [&](const QString& icon, const QString& title) {
        auto* item = new QListWidgetItem(themeIcon(icon), title, m_sidebar);
        item->setSizeHint(QSize(205, 36));
    };
    addNav(QStringLiteral("view-statistics"), QStringLiteral("Übersicht"));
    addNav(QStringLiteral("battery"), QStringLiteral("Batterie & Zellen"));
    addNav(QStringLiteral("flash"), QStringLiteral("Energiemanagement"));
    addNav(QStringLiteral("view-calendar-timeline"), QStringLiteral("Historie & Log"));
    addNav(QStringLiteral("office-chart-bar"), QStringLiteral("Euro & Archiv"));
    addNav(QStringLiteral("network-wired"), QStringLiteral("Netz & Diagnose"));
    addNav(QStringLiteral("configure"), QStringLiteral("Einstellungen (WR)"));
    addNav(QStringLiteral("system-search"), QStringLiteral("OID-Explorer (895)"));
    addNav(QStringLiteral("network-server"), QStringLiteral("RCT-Proxy"));
    addNav(QStringLiteral("document-revert"), QStringLiteral("Backups & Protokoll"));

    m_stack = new QStackedWidget(central);
    m_overviewPage = new OverviewPage(m_stack);
    m_batteryPage = new BatteryCellsPage(m_stack);
    m_energyPage = new EnergyMgmtPage(m_stack);
    m_historyPage = new HistoryPage(m_stack);
    m_analyticsPage = new AnalyticsPage(m_stack);
    m_gridPage = new GridInverterPage(m_stack);
    m_settingsPage = new SettingsPage(m_stack);
    m_explorerPage = new OidExplorerPage(m_stack);
    m_proxyPage = new ProxyPage(m_stack);
    m_backupPage = new BackupLogPage(m_stack);

    m_stack->addWidget(m_overviewPage);
    m_stack->addWidget(m_batteryPage);
    m_stack->addWidget(m_energyPage);
    m_stack->addWidget(m_historyPage);
    m_stack->addWidget(m_analyticsPage);
    m_stack->addWidget(m_gridPage);
    m_stack->addWidget(m_settingsPage);
    m_stack->addWidget(m_explorerPage);
    m_stack->addWidget(m_proxyPage);
    m_stack->addWidget(m_backupPage);

    auto* vline = new QFrame(central);
    vline->setFrameShape(QFrame::VLine);
    vline->setFrameShadow(QFrame::Sunken);

    body->addWidget(m_sidebar);
    body->addWidget(vline);
    body->addWidget(m_stack, 1);
    outerLay->addLayout(body, 1);

    setCentralWidget(central);

    connect(m_sidebar, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);
    m_sidebar->setCurrentRow(0);

    m_statusConnLbl = new QLabel(QStringLiteral("Verbinde…"), this);
    m_statusDevLbl = new QLabel(QStringLiteral("—"), this);
    statusBar()->addWidget(m_statusConnLbl, 1);
    statusBar()->addPermanentWidget(m_statusDevLbl);
}

void MainWindow::wireSignals() {
    connect(m_controller, &RctController::telemetryUpdated, this, [this](const TelemetrySnapshot& s) {
        m_lastSnapshot = s;
        m_overviewPage->updateSnapshot(s);
        m_batteryPage->updateSnapshot(s);
        m_energyPage->updateSnapshot(s);
        m_analyticsPage->updateSnapshot(s);
        m_gridPage->updateSnapshot(s);
        m_settingsPage->updateSnapshot(s);
        m_backupPage->setLiveSnapshot(s);
        m_tray->onTelemetry(s);

        if (m_archiveRecording && m_archive.isOpen()) {
            m_archive.recordSnapshot(s, m_analyticsPage->economicsConfig(), 300);
        }

        // Optional tariff automation evaluation (only acts if explicitly enabled AND state changes)
        const TariffAutomationConfig tcfg = m_energyPage->tariffConfig();
        if (tcfg.enabled && !m_energyPage->prices().isEmpty()) {
            const qint64 nowSec = QDateTime::currentSecsSinceEpoch();
            const TariffDecision dec = TariffManager::evaluateAutomation(tcfg, m_energyPage->prices(), s, nowSec);
            m_energyPage->setAutomationStatusText(dec.reason);
            if (!dec.writes.isEmpty() && dec.action != m_lastTariffAction && (nowSec - m_lastTariffAutoWriteSec) >= 60) {
                m_lastTariffAction = dec.action;
                m_lastTariffAutoWriteSec = nowSec;
                m_backupPage->appendLog(QStringLiteral("TARIFF"), dec.reason);
                m_controller->requestWriteBatch(dec.writes, AccessRole::User);
            }
        } else if (!tcfg.enabled) {
            m_energyPage->setAutomationStatusText(QStringLiteral("Deaktiviert (keine automatischen Schreibvorgänge)."));
        }

        const QString tStr = QDateTime::fromMSecsSinceEpoch(s.updatedAtMs).toString(QStringLiteral("HH:mm:ss"));
        m_statusConnLbl->setText(QStringLiteral("Verbunden (%1:%2) · Letzte Aktualisierung %3")
            .arg(m_hostEdit->text()).arg(m_portSpin->value()).arg(tStr));
        m_statusDevLbl->setText(QStringLiteral("%1 · SN %2 · FW %3 · %4")
            .arg(s.deviceName, s.serialNumber, s.firmwareVersion, s.inverterStateLabel));
    });

    connect(m_controller, &RctController::connectionError, this, [this](const QString& err) {
        m_statusConnLbl->setText(QStringLiteral("Verbindungsfehler: %1").arg(err));
    });

    connect(m_controller, &RctController::logMessage, m_backupPage, &BackupLogPage::appendLog);
    connect(m_controller, &RctController::oidsRead, m_explorerPage, &OidExplorerPage::onOidsRead);
    connect(m_controller, &RctController::timeseriesReady, m_historyPage, &HistoryPage::onTimeseriesLoaded);
    connect(m_controller, &RctController::eventLogReady, m_historyPage, &HistoryPage::onEventLogLoaded);

    connect(m_controller, &RctController::writeCompleted, this, [this](quint32 oid, bool ok, const QString& msg, const QVariant&) {
        m_backupPage->refreshBackups();
        if (ok) {
            m_settingsPage->clearDirtyForOid(oid);
            statusBar()->showMessage(msg, 6000);
            m_postWritePollTimer->start();
        } else {
            QMessageBox::warning(this, QStringLiteral("Schreibvorgang fehlgeschlagen"), msg);
        }
    });

    connect(m_controller, &RctController::batchWriteCompleted, this, [this](bool allOk, const QString& summary) {
        m_backupPage->refreshBackups();
        if (allOk) {
            m_settingsPage->clearAllDirty();
            statusBar()->showMessage(QStringLiteral("Szenario / Batch erfolgreich geschrieben."), 6000);
            m_postWritePollTimer->start();
        } else {
            QMessageBox::warning(this, QStringLiteral("Batch-Schreibvorgang unvollständig"), summary);
        }
    });

    connect(m_controller, &RctController::configSnapshotCaptured, this, [this](const ConfigSnapshot& snap, const QString& err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Snapshot fehlgeschlagen"), err);
            return;
        }
        QString savedPath;
        if (SnapshotManager::saveSnapshot(snap, &savedPath)) {
            m_backupPage->refreshSnapshots();
            QMessageBox::information(
                this, QStringLiteral("Komplett-Snapshot gespeichert"),
                QStringLiteral("Snapshot „%1“ mit %2 Parametern gespeichert:\n%3")
                    .arg(snap.label).arg(snap.entries.size()).arg(savedPath));
        } else {
            QMessageBox::warning(this, QStringLiteral("Snapshot"), QStringLiteral("Datei konnte nicht geschrieben werden."));
        }
    });

    connect(m_controller, &RctController::flashSaveCompleted, this, [this](bool ok, const QString& msg) {
        if (ok) {
            QMessageBox::information(this, QStringLiteral("Im Flash gespeichert"), msg);
            m_controller->requestImmediatePoll(true, false);
        } else {
            QMessageBox::warning(this, QStringLiteral("Flash-Speicherung fehlgeschlagen"), msg);
        }
    });

    connect(m_controller, &RctController::lanDiscoveryFinished, this, [this](const QVector<DiscoveredInverter>& devices) {
        if (devices.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("LAN-Scan"),
                                     QStringLiteral("Kein RCT Power Wechselrichter auf TCP-Port 8899 gefunden."));
            return;
        }
        QStringList items;
        for (const auto& d : devices) {
            items.append(QStringLiteral("%1:%2 — %3 (SN %4)").arg(d.ip).arg(d.port).arg(d.deviceName, d.serialNumber));
        }
        bool ok = false;
        const QString chosen = QInputDialog::getItem(this, QStringLiteral("Gefundene RCT-Geräte"),
                                                     QStringLiteral("Wechselrichter auswählen:"), items, 0, false, &ok);
        if (ok && !chosen.isEmpty()) {
            const int idx = items.indexOf(chosen);
            if (idx >= 0 && idx < devices.size()) {
                m_hostEdit->setText(devices[idx].ip);
                m_portSpin->setValue(devices[idx].port);
                saveSettings();
                m_overviewPage->clearChart();
                m_controller->setTarget(devices[idx].ip, devices[idx].port);
                m_controller->requestImmediatePoll(true, true);
            }
        }
    });

    // Page -> Controller signals
    connect(m_batteryPage, &BatteryCellsPage::requestReadLiveCells, this, [this] {
        m_controller->requestImmediatePoll(true, true);
    });
    connect(m_batteryPage, &BatteryCellsPage::requestExportHealthReport, this, &MainWindow::exportHealthReportDialog);
    connect(m_historyPage, &HistoryPage::requestFetchTimeseries, m_controller, &RctController::requestTimeseries);
    connect(m_historyPage, &HistoryPage::requestFetchEventLog, m_controller, &RctController::requestEventLog);
    connect(m_explorerPage, &OidExplorerPage::requestReadOids, m_controller, &RctController::requestReadOids);

    connect(m_settingsPage, &SettingsPage::requestWrite, this, &MainWindow::confirmAndWrite);
    connect(m_settingsPage, &SettingsPage::requestWriteBatch, this, &MainWindow::confirmAndWriteBatch);
    connect(m_settingsPage, &SettingsPage::requestSaveFlash, this, &MainWindow::confirmAndSaveFlash);
    connect(m_settingsPage, &SettingsPage::requestElevateRole, this, &MainWindow::trySetRole);
    connect(m_settingsPage, &SettingsPage::requestRefreshSchedules, this, [this] {
        for (int i = 0; i < 10; ++i) {
            m_settingsPage->clearDirtyForOid(RctProtocol::scheduleOidForSlot(i));
        }
        m_controller->requestImmediatePoll(true, false);
    });
    connect(m_explorerPage, &OidExplorerPage::requestWrite, this, &MainWindow::confirmAndWrite);

    connect(m_energyPage, &EnergyMgmtPage::requestWriteBatch, this, &MainWindow::confirmAndWriteBatch);
    connect(m_energyPage, &EnergyMgmtPage::requestFetchPrices, m_tariffManager, &TariffManager::fetchPrices);
    connect(m_energyPage, &EnergyMgmtPage::tariffConfigChanged, this, [this](const TariffAutomationConfig&) {
        m_lastTariffAction = TariffAction::None;
        saveSettings();
    });
    connect(m_tariffManager, &TariffManager::pricesUpdated, m_energyPage, &EnergyMgmtPage::setTariffPrices);

    connect(m_analyticsPage, &AnalyticsPage::economicsConfigChanged, this, [this](const EconomicsConfig&) {
        saveSettings();
    });
    connect(m_analyticsPage, &AnalyticsPage::archiveRecordingToggled, this, [this](bool enabled) {
        m_archiveRecording = enabled;
        saveSettings();
    });
    connect(m_analyticsPage, &AnalyticsPage::requestRefreshArchive, this, [this] {
        m_analyticsPage->refreshArchive(&m_archive);
    });
    connect(m_analyticsPage, &AnalyticsPage::requestExportArchiveCsv, this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("SQLite-Archiv als CSV exportieren"),
                                                          QStringLiteral("rct_archive_daily.csv"), QStringLiteral("CSV (*.csv)"));
        if (!path.isEmpty() && m_archive.exportDailyCsv(path)) {
            statusBar()->showMessage(QStringLiteral("Archiv exportiert nach %1").arg(path), 6000);
        }
    });

    connect(m_backupPage, &BackupLogPage::requestRestoreBackup, this, [this](quint32 oid, const QVariant& oldVal, const QString& oldDisp) {
        confirmAndWrite(oid, oldVal, QStringLiteral("(aktueller Live-Wert) → Rollback auf %1").arg(oldDisp), m_role);
    });
    connect(m_backupPage, &BackupLogPage::requestCaptureSnapshot, this, [this](const QString& label) {
        m_controller->requestCaptureSnapshot(SnapshotManager::curatedConfigOids(), label);
    });

    // Embedded RCT Proxy signals
    connect(m_proxyServer, &RctProxyServer::statsUpdated, m_proxyPage, &ProxyPage::updateStats);
    connect(m_proxyServer, &RctProxyServer::logMessage, m_backupPage, &BackupLogPage::appendLog);
    connect(m_proxyPage, &ProxyPage::requestCopyUpstreamFromMain, this, [this] {
        m_proxyPage->setUpstreamFields(m_hostEdit->text(), m_portSpin->value());
    });
    connect(m_proxyPage, &ProxyPage::requestLiveConfigUpdate, this, [this](const ProxyConfig& cfg) {
        m_proxyServer->updateConfig(cfg);
        saveSettings();
    });
    connect(m_proxyPage, &ProxyPage::requestStartProxy, this, [this](const ProxyConfig& cfg, bool routeSelf) {
        QString err;
        if (!m_proxyServer->start(cfg, &err)) {
            QMessageBox::warning(this, QStringLiteral("RCT-Proxy konnte nicht gestartet werden"), err);
            return;
        }
        const quint16 bp = m_proxyServer->boundPort();
        m_proxyPage->setRunningState(true, bp);
        saveSettings();
        if (routeSelf) {
            m_savedDirectHost = m_hostEdit->text().trimmed();
            m_savedDirectPort = m_portSpin->value();
            m_routedThroughOwnProxy = true;
            m_hostEdit->setText(QStringLiteral("127.0.0.1"));
            m_portSpin->setValue(bp);
            m_controller->setTarget(QStringLiteral("127.0.0.1"), bp);
            m_controller->requestImmediatePoll(true, true);
        }
    });
    connect(m_proxyPage, &ProxyPage::requestStopProxy, this, [this] {
        m_proxyServer->stop();
        m_proxyPage->setRunningState(false, 0);
        if (m_routedThroughOwnProxy) {
            m_routedThroughOwnProxy = false;
            m_hostEdit->setText(m_savedDirectHost);
            m_portSpin->setValue(m_savedDirectPort);
            m_controller->setTarget(m_savedDirectHost, m_savedDirectPort);
            m_controller->requestImmediatePoll(true, false);
        }
    });

    // System tray signals
    connect(m_tray, &TrayNotifier::toggleWindowRequested, this, [this] {
        if (isVisible()) hide();
        else { showNormal(); raise(); activateWindow(); }
    });
    connect(m_tray, &TrayNotifier::pausePollingToggled, this, [this](bool paused) {
        m_pauseBtn->setChecked(paused);
    });
    connect(m_tray, &TrayNotifier::presetRequested, this, [this](const QString& id) {
        showNormal();
        raise();
        activateWindow();
        m_energyPage->triggerPresetById(id);
    });
    connect(m_tray, &TrayNotifier::quitRequested, this, &MainWindow::quitApplication);
}

bool MainWindow::trySetRole(AccessRole newRole) {
    if (newRole == m_role) return true;

    if (newRole == AccessRole::Installer) {
        const auto res = QMessageBox::warning(
            this,
            QStringLiteral("Installateur-Modus aktivieren"),
            QStringLiteral("<b>Hinweis – Erweiterte Anlagenparameter (Installateur)</b><br><br>"
                           "Im Installateur-Modus kannst du Einspeisebegrenzung (EEG), Anlagen-Peakleistung, "
                           "externe Erzeuger, Überschuss-Relais, Zeitpläne und Batterie-Kalibrierparameter verändern.<br><br>"
                           "Vor jeder Änderung wird automatisch ein JSON-Backup gespeichert.<br><br>"
                           "Möchtest du den Installateur-Modus aktivieren?"),
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel);
        if (res != QMessageBox::Yes) return false;
    } else if (newRole == AccessRole::Heiphoss) {
        const auto res = QMessageBox::critical(
            this,
            QStringLiteral("Warnung: Heiphoss / Experten-Modus"),
            QStringLiteral("<b>SICHERHEITSHINWEIS – HEIPHOSS / EXPERTEN-ZUGRIFF</b><br><br>"
                           "Dieser Modus schaltet Service-Befehle (Flash, WLAN-Neustart) sowie direkte "
                           "Schreibzugriffe auf alle beschreibbaren Register im 895-OID-Parameter-Explorer frei.<br><br>"
                           "• Unsachgemäße Werte können <b>VDE-AR-N 4105 / Netzschutz</b> verletzen.<br>"
                           "• Es besteht Risiko für <b>Batterie, Wechselrichter oder Gewährleistung</b>.<br>"
                           "• Häufiges Flash-Schreiben erhöht den Flash-Verschleiß.<br><br>"
                           "Auf eigene Verantwortung fortfahren?"),
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel);
        if (res != QMessageBox::Yes) return false;
    }

    m_role = newRole;
    m_updatingRoleCombo = true;
    m_roleCombo->setCurrentIndex(static_cast<int>(m_role));
    m_updatingRoleCombo = false;

    m_settingsPage->setActiveRole(m_role);
    m_explorerPage->setActiveRole(m_role);

    if (m_role == AccessRole::User) {
        m_roleBanner->setVisible(false);
    } else if (m_role == AccessRole::Installer) {
        m_roleBanner->setVisible(true);
        m_roleBannerLbl->setText(QStringLiteral("<b>Installateur-Modus aktiv:</b> Erweiterte Einspeise-, Relais-, Zeitplan- & Kalibrierparameter sind freigeschaltet."));
    } else {
        m_roleBanner->setVisible(true);
        m_roleBannerLbl->setText(QStringLiteral("<b>WARNUNG – Heiphoss / Experten-Modus aktiv:</b> Voller Schreibzugriff inkl. 895-OID-Explorer & Service-Befehlen."));
    }
    m_backupPage->appendLog(QStringLiteral("ROLE"), QStringLiteral("Berechtigungsstufe gewechselt zu: %1").arg(accessRoleName(m_role)));
    return true;
}

void MainWindow::confirmAndWrite(quint32 oid, const QVariant& newValue, const QString& currentDisplay, AccessRole requiredRole) {
    if (static_cast<int>(m_role) < static_cast<int>(requiredRole)) {
        if (!trySetRole(requiredRole)) return;
    }

    const RctOidInfo* info = findOidById(oid);
    const QString name = info ? info->name : QStringLiteral("0x%1").arg(oid, 8, 16, QLatin1Char('0'));
    const QString newDisp = info ? RctProtocol::formatValue(*info, newValue) : newValue.toString();

    const QString text = QStringLiteral(
        "<b>Änderung an den Wechselrichter senden?</b><br><br>"
        "<b>Parameter:</b> %1 (<code>0x%2</code>)<br>"
        "<b>Aktive Rolle:</b> %3<br>"
        "<b>Bisheriger Wert:</b> %4<br>"
        "<b>Neuer Wert:</b> <b>%5</b><br><br>"
        "Vor dem Schreiben wird der aktuelle Live-Wert ausgelesen und automatisch als JSON-Backup gesichert.")
        .arg(name)
        .arg(oid, 8, 16, QLatin1Char('0')).toUpper()
        .arg(accessRoleName(m_role), currentDisplay, newDisp);

    const auto res = QMessageBox::question(this, QStringLiteral("Parameter schreiben bestätigen"),
                                           text, QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (res == QMessageBox::Yes) {
        m_controller->requestWriteParameter(oid, newValue, m_role);
    }
}

void MainWindow::confirmAndWriteBatch(const QString& title, const QVector<BatchWriteItem>& items, AccessRole requiredRole) {
    if (items.isEmpty()) return;
    if (static_cast<int>(m_role) < static_cast<int>(requiredRole)) {
        if (!trySetRole(requiredRole)) return;
    }

    QString rowsHtml;
    for (const auto& it : items) {
        const RctOidInfo* info = findOidById(it.oid);
        const QString name = info ? info->name : QStringLiteral("0x%1").arg(it.oid, 8, 16, QLatin1Char('0'));
        const QString newDisp = info ? RctProtocol::formatValue(*info, it.value) : it.value.toString();
        rowsHtml += QStringLiteral("<tr><td><code>%1</code></td><td>%2</td><td><b>%3</b></td></tr>")
            .arg(name.toHtmlEscaped(), it.currentDisplay.toHtmlEscaped(), newDisp.toHtmlEscaped());
    }

    const QString html = QStringLiteral(
        "<b>%1</b><br><br>"
        "Folgende <b>%2 Parameter</b> werden nacheinander an den Wechselrichter geschrieben "
        "(vor jedem einzelnen Wert wird automatisch ein JSON-Backup gespeichert):<br><br>"
        "<table border=\"1\" cellspacing=\"0\" cellpadding=\"4\">"
        "<tr><th>Parameter</th><th>Bisher</th><th>Neu</th></tr>%3</table>")
        .arg(title.toHtmlEscaped()).arg(items.size()).arg(rowsHtml);

    const auto res = QMessageBox::question(this, QStringLiteral("Szenario / Batch bestätigen"),
                                           html, QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (res == QMessageBox::Yes) {
        m_controller->requestWriteBatch(items, m_role);
    }
}

void MainWindow::confirmAndSaveFlash() {
    if (static_cast<int>(m_role) < static_cast<int>(AccessRole::Installer)) {
        if (!trySetRole(AccessRole::Installer)) return;
    }
    const auto res = QMessageBox::warning(
        this,
        QStringLiteral("Parameter dauerhaft im Flash sichern"),
        QStringLiteral("Möchtest du die aktuellen RAM-Parameter dauerhaft im Flash-Speicher des Wechselrichters sichern (<code>com_service = 5</code>)?<br><br>"
                       "Bitte nur ausführen, wenn du alle gewünschten Änderungen abgeschlossen hast, um Flash-Schreibzyklen zu schonen."),
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Cancel);
    if (res == QMessageBox::Yes) {
        m_controller->requestSaveFlash();
    }
}

void MainWindow::exportHealthReportDialog() {
    if (!m_lastSnapshot.valid) {
        QMessageBox::information(this, QStringLiteral("Gesundheitsbericht"),
                                 QStringLiteral("Bitte zuerst warten, bis Live-Daten vom Wechselrichter geladen wurden."));
        return;
    }
    const QString defaultName = QStringLiteral("RCT_Gesundheitsbericht_%1.pdf")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd")));
    QString selectedFilter;
    const QString path = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("Wartungs- & Gesundheitsbericht speichern"),
        defaultName,
        QStringLiteral("PDF-Dokument (*.pdf);;HTML-Bericht (*.html)"),
        &selectedFilter);
    if (path.isEmpty()) return;

    const EconomicsConfig econ = m_analyticsPage->economicsConfig();
    bool ok = false;
    QString err;
    if (path.endsWith(QStringLiteral(".html"), Qt::CaseInsensitive) || selectedFilter.contains(QStringLiteral("HTML"))) {
        ok = HealthReportGenerator::exportToHtml(path, m_lastSnapshot, econ);
    } else {
        ok = HealthReportGenerator::exportToPdf(path, m_lastSnapshot, econ, &err);
    }

    if (ok) {
        QMessageBox::information(this, QStringLiteral("Bericht erstellt"),
                                 QStringLiteral("Wartungs- & Gesundheitsbericht gespeichert:\n%1").arg(path));
    } else {
        QMessageBox::warning(this, QStringLiteral("Export fehlgeschlagen"),
                             err.isEmpty() ? QStringLiteral("Datei konnte nicht geschrieben werden.") : err);
    }
}

void MainWindow::openAlertSettingsDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("System-Tray & Benachrichtigungen"));
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout();

    auto* minTray = new QCheckBox(QStringLiteral("Beim Schließen in System-Tray minimieren"), &dlg);
    minTray->setChecked(m_alertSettings.minimizeToTray);
    auto* socBadge = new QCheckBox(QStringLiteral("SOC-% Badge auf Tray-Icon anzeigen"), &dlg);
    socBadge->setChecked(m_alertSettings.showSocBadge);
    auto* nFaults = new QCheckBox(QStringLiteral("Bei neuem Fehler-Bit (fault[0..3]) benachrichtigen"), &dlg);
    nFaults->setChecked(m_alertSettings.notifyFaults);
    auto* nGrid = new QCheckBox(QStringLiteral("Bei Netzausfall / Inselbetrieb (island_flag) benachrichtigen"), &dlg);
    nGrid->setChecked(m_alertSettings.notifyGridLoss);
    auto* nDerate = new QCheckBox(QStringLiteral("Bei Derating-Temperatur benachrichtigen"), &dlg);
    nDerate->setChecked(m_alertSettings.notifyDerating);
    auto* nSpread = new QCheckBox(QStringLiteral("Bei hohem Zellspannungs-Drift benachrichtigen"), &dlg);
    nSpread->setChecked(m_alertSettings.notifyCellSpread);
    auto* spreadSpin = new QSpinBox(&dlg);
    spreadSpin->setRange(15, 200);
    spreadSpin->setValue(m_alertSettings.cellSpreadThresholdMv);
    spreadSpin->setSuffix(QStringLiteral(" mV"));
    auto* nSurplus = new QCheckBox(QStringLiteral("Bei PV-Überschuss & vollem Akku (≥ 95 %) hinweisen"), &dlg);
    nSurplus->setChecked(m_alertSettings.notifyPvSurplus);
    auto* surplusSpin = new QSpinBox(&dlg);
    surplusSpin->setRange(500, 15000);
    surplusSpin->setSingleStep(250);
    surplusSpin->setValue(m_alertSettings.pvSurplusThresholdW);
    surplusSpin->setSuffix(QStringLiteral(" W"));

    form->addRow(minTray);
    form->addRow(socBadge);
    form->addRow(nFaults);
    form->addRow(nGrid);
    form->addRow(nDerate);
    form->addRow(nSpread);
    form->addRow(QStringLiteral("Drift-Schwellwert:"), spreadSpin);
    form->addRow(nSurplus);
    form->addRow(QStringLiteral("Überschuss ab:"), surplusSpin);
    lay->addLayout(form);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(buttons);

    if (dlg.exec() == QDialog::Accepted) {
        m_alertSettings.minimizeToTray = minTray->isChecked();
        m_alertSettings.showSocBadge = socBadge->isChecked();
        m_alertSettings.notifyFaults = nFaults->isChecked();
        m_alertSettings.notifyGridLoss = nGrid->isChecked();
        m_alertSettings.notifyDerating = nDerate->isChecked();
        m_alertSettings.notifyCellSpread = nSpread->isChecked();
        m_alertSettings.cellSpreadThresholdMv = spreadSpin->value();
        m_alertSettings.notifyPvSurplus = nSurplus->isChecked();
        m_alertSettings.pvSurplusThresholdW = surplusSpin->value();
        m_tray->setAlertSettings(m_alertSettings);
        saveSettings();
    }
}

void MainWindow::loadSettings() {
    QSettings cfg(QStringLiteral("OpenRCT"), QStringLiteral("OpenRCT"));
    if (!cfg.contains(QStringLiteral("host"))) {
        QSettings legacy(QStringLiteral("RCTPowerDesktop"), QStringLiteral("RCTPowerControl"));
        if (legacy.contains(QStringLiteral("host"))) {
            for (const QString& key : legacy.allKeys()) {
                cfg.setValue(key, legacy.value(key));
            }
            cfg.sync();
        }
    }
    m_hostEdit->setText(cfg.value(QStringLiteral("host"), QStringLiteral("192.168.178.100")).toString());
    m_portSpin->setValue(cfg.value(QStringLiteral("port"), 8899).toInt());
    const int iv = cfg.value(QStringLiteral("interval_ms"), 5000).toInt();
    const int idx = m_intervalCombo->findData(iv);
    if (idx >= 0) m_intervalCombo->setCurrentIndex(idx);
    m_controller->setPollingIntervalMs(iv);

    EconomicsConfig econ;
    econ.gridPriceCtKwh = cfg.value(QStringLiteral("econ/grid_price_ct"), 32.0).toDouble();
    econ.feedInCtKwh = cfg.value(QStringLiteral("econ/feed_in_ct"), 8.2).toDouble();
    econ.systemCostEur = cfg.value(QStringLiteral("econ/system_cost_eur"), 0.0).toDouble();
    m_analyticsPage->setEconomicsConfig(econ);

    m_archiveRecording = cfg.value(QStringLiteral("archive/enabled"), true).toBool();
    m_analyticsPage->setArchiveRecordingEnabled(m_archiveRecording);

    TariffAutomationConfig tc;
    tc.enabled = cfg.value(QStringLiteral("tariff/enabled"), false).toBool();
    tc.provider = static_cast<TariffProvider>(cfg.value(QStringLiteral("tariff/provider"), 0).toInt());
    tc.surchargeCtKwh = cfg.value(QStringLiteral("tariff/surcharge_ct"), 14.5).toDouble();
    tc.vatPct = cfg.value(QStringLiteral("tariff/vat_pct"), 19.0).toDouble();
    tc.tibberToken = cfg.value(QStringLiteral("tariff/tibber_token")).toString();
    tc.chargeMaxCt = cfg.value(QStringLiteral("tariff/charge_max_ct"), 20.0).toDouble();
    tc.chargeTargetSoc = cfg.value(QStringLiteral("tariff/charge_target_soc"), 85.0).toDouble();
    tc.chargePowerW = cfg.value(QStringLiteral("tariff/charge_power_w"), 2500).toInt();
    tc.holdDischargeEnabled = cfg.value(QStringLiteral("tariff/hold_enabled"), true).toBool();
    tc.holdMaxCt = cfg.value(QStringLiteral("tariff/hold_max_ct"), 25.0).toDouble();
    m_energyPage->setTariffConfig(tc);

    m_alertSettings.minimizeToTray = cfg.value(QStringLiteral("alerts/minimize_tray"), false).toBool();
    m_alertSettings.showSocBadge = cfg.value(QStringLiteral("alerts/soc_badge"), true).toBool();
    m_alertSettings.notifyFaults = cfg.value(QStringLiteral("alerts/faults"), true).toBool();
    m_alertSettings.notifyGridLoss = cfg.value(QStringLiteral("alerts/grid_loss"), true).toBool();
    m_alertSettings.notifyDerating = cfg.value(QStringLiteral("alerts/derating"), true).toBool();
    m_alertSettings.notifyCellSpread = cfg.value(QStringLiteral("alerts/cell_spread"), true).toBool();
    m_alertSettings.cellSpreadThresholdMv = cfg.value(QStringLiteral("alerts/cell_spread_mv"), 35).toInt();
    m_alertSettings.notifyPvSurplus = cfg.value(QStringLiteral("alerts/pv_surplus"), false).toBool();
    m_alertSettings.pvSurplusThresholdW = cfg.value(QStringLiteral("alerts/pv_surplus_w"), 2500).toInt();
    m_tray->setAlertSettings(m_alertSettings);

    ProxyConfig pc;
    pc.upstreamHost = cfg.value(QStringLiteral("proxy/upstream_host"), m_hostEdit->text()).toString();
    pc.upstreamPort = cfg.value(QStringLiteral("proxy/upstream_port"), m_portSpin->value()).toInt();
    pc.listenAddress = cfg.value(QStringLiteral("proxy/listen_addr"), QStringLiteral("0.0.0.0")).toString();
    pc.listenPort = cfg.value(QStringLiteral("proxy/listen_port"), 8899).toInt();
    pc.liveCacheMs = cfg.value(QStringLiteral("proxy/live_cache_ms"), 2500).toInt();
    pc.slowCacheMs = cfg.value(QStringLiteral("proxy/slow_cache_ms"), 30000).toInt();
    pc.readOnly = cfg.value(QStringLiteral("proxy/read_only"), true).toBool();
    pc.writeAllowIps = cfg.value(QStringLiteral("proxy/write_allow_ips"), QStringList{QStringLiteral("127.0.0.1")}).toStringList();
    m_proxyPage->setProxyConfig(pc);
    m_proxyPage->setConnectAppThroughProxy(cfg.value(QStringLiteral("proxy/route_self"), true).toBool());
}

void MainWindow::saveSettings() {
    QSettings cfg(QStringLiteral("OpenRCT"), QStringLiteral("OpenRCT"));
    cfg.setValue(QStringLiteral("host"), m_hostEdit->text().trimmed());
    cfg.setValue(QStringLiteral("port"), m_portSpin->value());
    cfg.setValue(QStringLiteral("interval_ms"), m_intervalCombo->currentData().toInt());

    const EconomicsConfig econ = m_analyticsPage->economicsConfig();
    cfg.setValue(QStringLiteral("econ/grid_price_ct"), econ.gridPriceCtKwh);
    cfg.setValue(QStringLiteral("econ/feed_in_ct"), econ.feedInCtKwh);
    cfg.setValue(QStringLiteral("econ/system_cost_eur"), econ.systemCostEur);
    cfg.setValue(QStringLiteral("archive/enabled"), m_archiveRecording);

    const TariffAutomationConfig tc = m_energyPage->tariffConfig();
    cfg.setValue(QStringLiteral("tariff/enabled"), tc.enabled);
    cfg.setValue(QStringLiteral("tariff/provider"), static_cast<int>(tc.provider));
    cfg.setValue(QStringLiteral("tariff/surcharge_ct"), tc.surchargeCtKwh);
    cfg.setValue(QStringLiteral("tariff/vat_pct"), tc.vatPct);
    cfg.setValue(QStringLiteral("tariff/tibber_token"), tc.tibberToken);
    cfg.setValue(QStringLiteral("tariff/charge_max_ct"), tc.chargeMaxCt);
    cfg.setValue(QStringLiteral("tariff/charge_target_soc"), tc.chargeTargetSoc);
    cfg.setValue(QStringLiteral("tariff/charge_power_w"), tc.chargePowerW);
    cfg.setValue(QStringLiteral("tariff/hold_enabled"), tc.holdDischargeEnabled);
    cfg.setValue(QStringLiteral("tariff/hold_max_ct"), tc.holdMaxCt);

    cfg.setValue(QStringLiteral("alerts/minimize_tray"), m_alertSettings.minimizeToTray);
    cfg.setValue(QStringLiteral("alerts/soc_badge"), m_alertSettings.showSocBadge);
    cfg.setValue(QStringLiteral("alerts/faults"), m_alertSettings.notifyFaults);
    cfg.setValue(QStringLiteral("alerts/grid_loss"), m_alertSettings.notifyGridLoss);
    cfg.setValue(QStringLiteral("alerts/derating"), m_alertSettings.notifyDerating);
    cfg.setValue(QStringLiteral("alerts/cell_spread"), m_alertSettings.notifyCellSpread);
    cfg.setValue(QStringLiteral("alerts/cell_spread_mv"), m_alertSettings.cellSpreadThresholdMv);
    cfg.setValue(QStringLiteral("alerts/pv_surplus"), m_alertSettings.notifyPvSurplus);
    cfg.setValue(QStringLiteral("alerts/pv_surplus_w"), m_alertSettings.pvSurplusThresholdW);

    const ProxyConfig pc = m_proxyPage->proxyConfig();
    cfg.setValue(QStringLiteral("proxy/upstream_host"), pc.upstreamHost);
    cfg.setValue(QStringLiteral("proxy/upstream_port"), pc.upstreamPort);
    cfg.setValue(QStringLiteral("proxy/listen_addr"), pc.listenAddress);
    cfg.setValue(QStringLiteral("proxy/listen_port"), pc.listenPort);
    cfg.setValue(QStringLiteral("proxy/live_cache_ms"), pc.liveCacheMs);
    cfg.setValue(QStringLiteral("proxy/slow_cache_ms"), pc.slowCacheMs);
    cfg.setValue(QStringLiteral("proxy/read_only"), pc.readOnly);
    cfg.setValue(QStringLiteral("proxy/write_allow_ips"), pc.writeAllowIps);
    cfg.setValue(QStringLiteral("proxy/route_self"), m_proxyPage->connectAppThroughProxy());
}

} // namespace rct
