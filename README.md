<div align="center">

<img src="resources/openrct.svg" alt="OpenRCT Logo" width="76" height="76" />

# OpenRCT

**Steuerung, Monitoring & Proxy für RCT Power Photovoltaik-Wechselrichter und Batteriespeicher**

Desktop-App (Linux, Windows, macOS) &amp; Headless-Server mit Web-Oberfläche (Docker · AMD64 / ARM64) · Lokal über TCP Port `8899` · ohne Cloud

[![Release](https://img.shields.io/github/v/release/mastertryce/OpenRCT?style=flat-square&color=10b981)](https://github.com/mastertryce/OpenRCT/releases/latest)
[![Desktop CI](https://img.shields.io/github/actions/workflow/status/mastertryce/OpenRCT/release.yml?branch=main&style=flat-square&label=Desktop%20CI)](https://github.com/mastertryce/OpenRCT/actions/workflows/release.yml)
[![Server CI](https://img.shields.io/github/actions/workflow/status/mastertryce/OpenRCT/server-container.yml?branch=main&style=flat-square&label=Server%20Container)](https://github.com/mastertryce/OpenRCT/actions/workflows/server-container.yml)
[![Qt6 / C++20](https://img.shields.io/badge/Qt6-C%2B%2B20-3daee9?style=flat-square&logo=qt&logoColor=white)](https://www.qt.io/)
[![Lizenz: GPL-3.0](https://img.shields.io/badge/Lizenz-GPL--3.0-blue?style=flat-square)](LICENSE)

</div>

> **Hinweis zur Umbenennung:** Dieses Projekt hieß bis `v1.4.0` *RCT Power Control* und wird ab `v2.0.0` als **OpenRCT** weitergeführt (um Verwechslungen mit der gleichnamigen App zu vermeiden). Bestehende `/data`-Volumes und alle `RCT_*`-Umgebungsvariablen bleiben unverändert kompatibel; Desktop-Einstellungen werden beim ersten Start automatisch übernommen.

<br />

<table>
  <tr>
    <td width="50%" align="center" valign="top">
      <a href="docs/screenshots/web/01-overview-dark.png">
        <img src="docs/screenshots/web/01-overview-dark.png" alt="Web-Oberfläche (openrct-server) – Übersicht" width="100%" />
      </a>
      <br />
      <strong>Web-Oberfläche (<code>openrct-server</code>)</strong><br />
      <sub>Dauerbetrieb als Container auf NAS, Raspberry Pi, Proxmox oder MikroTik RB5009 — mit Web-UI, SQLite-Archiv und integriertem Proxy.</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <a href="docs/screenshots/01-overview.png">
        <img src="docs/screenshots/01-overview.png" alt="Desktop-App (OpenRCT) – Übersicht" width="100%" />
      </a>
      <br />
      <strong>Desktop-App (<code>openrct</code>)</strong><br />
      <sub>Native Qt6-Anwendung für Linux, Windows und macOS mit System-Tray, PDF-Bericht und direktem LAN-Zugriff.</sub>
    </td>
  </tr>
</table>

---

## Web-Oberfläche (`openrct-server`)

Die Weboberfläche nutzt ein offline eingebettetes Material-Design-3-Layout ohne externe CDNs und läuft auf Desktop und Smartphone gleichermaßen.

<table>
  <tr>
    <td width="50%" align="center" valign="top">
      <a href="docs/screenshots/web/04-energy-tariff.png">
        <img src="docs/screenshots/web/04-energy-tariff.png" alt="Dynamische Stromtarife (aWATTar / Tibber)" width="100%" />
      </a>
      <br />
      <strong>Dynamische Stromtarife</strong><br />
      <sub>aWATTar (DE/AT) und Tibber (Stunden- &amp; 15-Minuten-Preise) mit Schwellenlinien für Zwangsladung und Entladesperre.</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <a href="docs/screenshots/web/03-battery-heatmap.png">
        <img src="docs/screenshots/web/03-battery-heatmap.png" alt="96-Zellen-Heatmap in der Web-Oberfläche" width="100%" />
      </a>
      <br />
      <strong>Batterie &amp; 96-Zellen-Heatmap</strong><br />
      <sub>Alle Module und Einzelzellen mit Spannung (mV), Temperatur (°C) und Innenwiderstand (mΩ).</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <a href="docs/screenshots/web/05-settings-schedule.png">
        <img src="docs/screenshots/web/05-settings-schedule.png" alt="Wochenzeitplan und Einstellungen" width="100%" />
      </a>
      <br />
      <strong>Zeitpläne &amp; Einstellungen</strong><br />
      <sub>Grafischer 7-Tage-Editor für die 10 internen Zeitplan-Slots, SOC-Grenzen, Überschuss-Relais und Display.</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <a href="docs/screenshots/web/06-proxy-server.png">
        <img src="docs/screenshots/web/06-proxy-server.png" alt="Integrierter OpenRCT-Proxy und Server-Protokoll" width="100%" />
      </a>
      <br />
      <strong>Integrierter OpenRCT-Proxy (:8899)</strong><br />
      <sub>Bündelt Home Assistant, evcc und die RCT Power App über eine Verbindung mit Cache, Read-Only-Modus und Protokoll.</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <a href="docs/screenshots/web/02-overview-light.png">
        <img src="docs/screenshots/web/02-overview-light.png" alt="Hell-Design der Web-Oberfläche" width="100%" />
      </a>
      <br />
      <strong>Hell- &amp; Dunkel-Design</strong><br />
      <sub>Folgt automatisch dem System-Theme oder lässt sich direkt in der Kopfzeile umschalten.</sub>
    </td>
    <td width="50%" align="center" valign="middle">
      <a href="docs/screenshots/web/07-mobile-overview.png">
        <img src="docs/screenshots/web/07-mobile-overview.png" alt="Smartphone-Ansicht" width="190" />
      </a>
      <br />
      <strong>Mobile Ansicht</strong><br />
      <sub>Angepasstes Layout mit Bottom-Navigation für Smartphones und Tablets.</sub>
    </td>
  </tr>
</table>

---

## Desktop-App (`openrct`)

Die native Desktop-Anwendung bietet denselben Funktionsumfang inklusive System-Tray, direktem PDF-Bericht und nativem System-Theme.

<table>
  <tr>
    <td width="50%" align="center" valign="top">
      <a href="docs/screenshots/02-battery-cells.png">
        <img src="docs/screenshots/02-battery-cells.png" alt="Desktop – Batterie & 96-Zellen-Heatmap" width="100%" />
      </a>
      <br />
      <strong>Batterie &amp; Zellen</strong><br />
      <sub>96-Zellen-Heatmap (mV, °C, mΩ), BMS-Daten und PDF/HTML-Zustandsbericht.</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <a href="docs/screenshots/08-energy-mgmt.png">
        <img src="docs/screenshots/08-energy-mgmt.png" alt="Desktop – Energiemanagement & Tarife" width="100%" />
      </a>
      <br />
      <strong>Energiemanagement</strong><br />
      <sub>1-Klick-Szenarien (Sommer, Winter, Wallbox, Notstrom, Zwangsladung) und Strompreis-Automatik.</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <a href="docs/screenshots/09-analytics.png">
        <img src="docs/screenshots/09-analytics.png" alt="Desktop – Euro-Rechner & SQLite-Archiv" width="100%" />
      </a>
      <br />
      <strong>Euro &amp; Archiv</strong><br />
      <sub>Ersparnis- und Amortisationsrechnung sowie lokales SQLite-Archiv mit CSV-Export.</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <a href="docs/screenshots/05-settings-roles.png">
        <img src="docs/screenshots/05-settings-roles.png" alt="Desktop – Einstellungen, Relais & Zeitpläne" width="100%" />
      </a>
      <br />
      <strong>Einstellungen &amp; Zeitpläne</strong><br />
      <sub>Kalibrierung, Einspeisegrenzen, Überschuss-Relais, Zeitpläne und Rollenstufen.</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <a href="docs/screenshots/03-history.png">
        <img src="docs/screenshots/03-history.png" alt="Desktop – Verlaufsdaten" width="100%" />
      </a>
      <br />
      <strong>Verlaufsdaten</strong><br />
      <sub>Minuten-, Tages-, Monats- und Jahreswerte direkt aus dem Wechselrichter mit CSV-/JSON-Export.</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <a href="docs/screenshots/11-event-log.png">
        <img src="docs/screenshots/11-event-log.png" alt="Desktop – Ereignis- & Fehlerhistorie" width="100%" />
      </a>
      <br />
      <strong>Ereignis- &amp; Fehlerhistorie</strong><br />
      <sub>Störungsmeldungen im Klartext und Parameteränderungen inkl. Nachladen älterer Einträge.</sub>
    </td>
  </tr>
</table>

<details>
  <summary>Weitere Ansichten der Desktop-App (Proxy, Netz &amp; Diagnose, Parameter-Explorer, Hell-Design)</summary>
  <br />
  <table>
    <tr>
      <td width="50%" align="center" valign="top">
        <img src="docs/screenshots/10-rct-proxy.png" alt="Desktop – OpenRCT-Proxy" width="100%" /><br />
        <sub><strong>OpenRCT-Proxy</strong> — Eingebauter Multiplexing-Proxy mit Cache und Read-Only-Modus.</sub>
      </td>
      <td width="50%" align="center" valign="top">
        <img src="docs/screenshots/04-grid-diagnostics.png" alt="Desktop – Netz & Diagnose" width="100%" /><br />
        <sub><strong>Netz &amp; Diagnose</strong> — 3-Phasen-Werte, Temperaturen, Isolation und Netzwerkstatus.</sub>
      </td>
    </tr>
    <tr>
      <td width="50%" align="center" valign="top">
        <img src="docs/screenshots/06-oid-explorer.png" alt="Desktop – Parameter-Explorer" width="100%" /><br />
        <sub><strong>Parameter-Explorer</strong> — Alle 897 RCT-Register durchsuchbar lesen und schreiben.</sub>
      </td>
      <td width="50%" align="center" valign="top">
        <img src="docs/screenshots/07-overview-light.png" alt="Desktop – Hell-Design" width="100%" /><br />
        <sub><strong>Hell-Design</strong> — Übernimmt automatisch das Farbschema des Systems.</sub>
      </td>
    </tr>
  </table>
</details>

---

## Funktionsumfang

* **Lokale Kommunikation ohne Cloud:** Direkte Verbindung über TCP Port `8899` inkl. LAN-Suche und Polling-Pause.
* **Monitoring & Diagnose:** Live-Energiefluss, Leistungsverlauf, 3-Phasen-Werte, 96-Zellen-Heatmap, Verlaufsdaten (19 Logger-Kanäle mit CSV-/JSON-Export), Ereignis-Historie und PDF/HTML-Bericht.
* **Energiemanagement:** 1-Klick-Szenarien (Sommer, Winter, Wallbox-Sperre, Notstrom, Zwangsladung), grafischer 7-Tage-Zeitplan-Editor (`schedule[0..9]`), Überschuss-Relais und `use_grid_power_enable`.
* **Dynamische Stromtarife:** Automatische Steuerung über **aWATTar (DE/AT)** oder **Tibber** (inkl. 15-Minuten-Slots) mit konfigurierbarer Ladegrenze, Ziel-SOC und Entladesperre; Aktualisierung im Serverbetrieb alle 15 Minuten.
* **Eingebauter TCP-Proxy:** Bündelt mehrere Clients (z. B. Home Assistant, evcc, RCT Power App) über eine einzige Wechselrichter-Verbindung mit TTL-Cache, Request-Coalescing, Write-Retry und optionalem Read-Only-Modus + IP-Allowlist.
* **Langzeitarchiv & Wirtschaftlichkeit:** Lokales SQLite-Archiv (Tages-/Monatswerte), Energiebilanzen sowie Ersparnis- und Amortisationsrechner.
* **Sicherheit & Backups:** 3 Rollenstufen (*Benutzer*, *Installateur*, *Heiphoss*), Passwortschutz in der Web-UI (`PBKDF2-SHA256`), automatische Vor-Schreib-Backups mit Ein-Klick-Rollback sowie Konfigurations-Snapshots mit Diff-Ansicht.
* **Desktop-Komfort:** System-Tray mit aktuellem SOC, Schnellmenü und optionale Hinweise bei Störungen, Netzausfall oder Zell-Drift.

> **Hinweis:** Firmware-Updates und Erstinbetriebnahme sollten weiterhin über die offizielle RCT Power App durchgeführt werden. Änderungen im Installateur- oder Heiphoss-Modus erfolgen auf eigene Verantwortung.

---

## Installation & Schnellstart

Alle fertigen Pakete und Offline-Container-Images stehen auf der [**Releases-Seite**](https://github.com/mastertryce/OpenRCT/releases/latest) bereit.

### 1. Server-Container mit Web-UI & Proxy (`linux/amd64` & `linux/arm64`)

```bash
docker pull ghcr.io/mastertryce/openrct-server:latest
docker run -d --name openrct-server --restart unless-stopped \
  -p 8080:8080 -p 8899:8899 \
  -v ./data:/data \
  -e RCT_UPSTREAM=192.168.178.100:8899 \
  -e TZ=Europe/Berlin \
  ghcr.io/mastertryce/openrct-server:latest
```

* Web-Oberfläche: `http://<SERVER-IP>:8080` (Passwort beim ersten Öffnen im Browser setzen oder via `RCT_ADMIN_PASSWORD` vorgeben)
* Integrierter TCP-Proxy: `<SERVER-IP>:8899`
* Vollständige Anleitung für **Umgebungsvariablen, Docker Compose und MikroTik RB5009 (RouterOS 7)**: [docker/openrct-server/README.md](docker/openrct-server/README.md)

### 2. Minimaler OpenRCT-Proxy Container (`linux/amd64` & `linux/arm64`)

Für Setups, die ausschließlich einen schlanken TCP-Proxy ohne Web-UI und Archiv benötigen:

```bash
docker pull ghcr.io/mastertryce/openrct-proxy:latest
```

Anleitung für Docker und MikroTik RB5009: [docker/openrct-proxy/README.md](docker/openrct-proxy/README.md)

### 3. Desktop-App — Linux

**AppImage (Ubuntu 22.04+, Debian, Mint, Fedora, Arch, CachyOS):**
```bash
chmod +x OpenRCT-x86_64.AppImage
./OpenRCT-x86_64.AppImage
```
Oder mit Startmenü-Eintrag installieren:
```bash
./install.sh --appimage
```

**Arch Linux / CachyOS:**
```bash
# Fertiges Paket aus den Releases:
sudo pacman -U openrct-*-x86_64.pkg.tar.zst

# Oder selbst bauen:
cd packaging/arch
makepkg -si
```

**Aus den Quellen:**
```bash
./install.sh
# Deinstallieren:
./uninstall.sh
```

**Eigenes AppImage via Docker:**
```bash
./packaging/appimage/build-appimage.sh
```

### 4. Desktop-App — Windows (Portable ZIP)

1. `OpenRCT-win64-portable.zip` von den [Releases](https://github.com/mastertryce/OpenRCT/releases/latest) herunterladen und entpacken.
2. `openrct.exe` starten — kein Installer und keine zusätzlichen Laufzeitpakete nötig.
3. Beim ersten Start ggf. SmartScreen bestätigen und den LAN-Zugriff in der Firewall erlauben.

### 5. Desktop-App — macOS (experimentell, aus den Quellen)

```bash
brew install qtbase qtsvg
./packaging/macos/build-macos.sh
open dist   # enthält "OpenRCT.app"
```
Das Paket enthält Qt und läuft ohne Homebrew. Es ist ad hoc signiert und an die macOS-Version des Build-Rechners gebunden; beim ersten Start fragt macOS nach dem Zugriff auf das lokale Netzwerk.

---

## Lizenz

GNU General Public License v3.0 ([GPL-3.0-or-later](LICENSE)) — Protokolldefinitionen basierend auf [python-rctclient](https://github.com/svalouch/python-rctclient). Eingebettete Windows-Fallback-Icons basieren auf den KDE Breeze Icons (LGPL-3.0-or-later).
