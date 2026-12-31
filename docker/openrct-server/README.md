# openrct-server — Web-UI, Archiv & TCP-Proxy (AMD64 & ARM64)

`openrct-server` bündelt die Funktionen von **OpenRCT** in einem Headless-Container (ohne GUI-Bibliotheken):

* **Web-Oberfläche & API (Port `8080`):** Responsive Material-Design-3-Oberfläche für Desktop und Smartphone (komplett offline, keine externen CDNs).
* **Integrierter TCP-Proxy (Port `8899`):** Hält genau eine TCP-Verbindung zum Wechselrichter und teilt sie zwischen Web-UI, Archiv, Home Assistant, evcc und der RCT Power App (inkl. TTL-Cache, Request-Coalescing, Prioritäts-Warteschlange und Write-Retry).
* **Dauerhafte Speicherung (`/data`):** SQLite-Langzeitarchiv (`archive.db`), Server-Konfiguration (`server.json`), Passwort-Hash (`auth.json`), Backups und Snapshots.
* **Architekturen:** `linux/amd64` und `linux/arm64` (z. B. Raspberry Pi, NAS, Proxmox, MikroTik RB5009 mit angehängtem USB-Speicher).

*Hinweis:* Wer ausschließlich einen minimalen TCP-Proxy (~2–3 MB) ohne Web-UI und Archiv benötigt, kann den separaten Container `ghcr.io/mastertryce/openrct-proxy` nutzen (siehe [docker/openrct-proxy/README.md](../openrct-proxy/README.md)). Alle `RCT_*`-Umgebungsvariablen und bestehende `/data`-Volumes von `rct-power-control-server` bleiben unverändert kompatibel.

<p align="center">
  <img src="../../docs/screenshots/web/01-overview-dark.png" alt="Web-Oberfläche – Übersicht" width="96%" />
</p>

<table>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="../../docs/screenshots/web/04-energy-tariff.png" alt="Dynamische Stromtarife (Tibber / aWATTar)" width="100%" /><br />
      <sub><strong>Dynamische Stromtarife</strong> (aWATTar &amp; Tibber)</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="../../docs/screenshots/web/03-battery-heatmap.png" alt="96-Zellen-Heatmap" width="100%" /><br />
      <sub><strong>Batterie &amp; 96-Zellen-Heatmap</strong></sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="../../docs/screenshots/web/05-settings-schedule.png" alt="Wochenzeitplan und Einstellungen" width="100%" /><br />
      <sub><strong>Zeitpläne &amp; Einstellungen</strong></sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="../../docs/screenshots/web/06-proxy-server.png" alt="OpenRCT-Proxy & Protokoll" width="100%" /><br />
      <sub><strong>OpenRCT-Proxy &amp; Protokoll</strong></sub>
    </td>
  </tr>
</table>

---

## Umgebungsvariablen

| Variable | Standard | Beschreibung |
| --- | --- | --- |
| `RCT_UPSTREAM` | *(leer)* | `IP:Port` des RCT-Wechselrichters (z. B. `192.168.178.100:8899`) |
| `RCT_HTTP_HOST` | `0.0.0.0` | Listen-Adresse für Web-UI und REST-/SSE-API |
| `RCT_HTTP_PORT` | `8080` | Port für Web-UI und API |
| `RCT_PROXY_ENABLED` | `true` | Integrierten TCP-Proxy aktivieren |
| `RCT_PROXY_PORT` | `8899` | Listen-Port des integrierten TCP-Proxys |
| `RCT_PROXY_READ_ONLY` | `false` | Blockiert externe Konfig-Writes (`logger.*` bleibt erlaubt) |
| `RCT_PROXY_WRITE_ALLOW_IPS` | *(leer)* | Komma-getrennte IP-Liste, die trotz Read-Only schreiben darf |
| `RCT_POLL_MS` | `3000` | Abfrage-Intervall in ms (`0` = pausiert) |
| `RCT_DATA_DIR` | `/data` | Verzeichnis für SQLite-Archiv, Auth, Backups und Snapshots |
| `RCT_ADMIN_PASSWORD` | *(leer)* | Optionales Admin-Passwort (überspringt die Browser-Ersteinrichtung) |
| `RCT_REQUIRE_AUTH_READ` | `false` | Bei `true` ist auch für den Lesezugriff eine Anmeldung nötig |
| `RCT_AUTH` | *(leer)* | Bei `disabled` wird die Authentifizierung komplett abgeschaltet |
| `TZ` | `Europe/Berlin` | Zeitzone für Zeitstempel und Archiv |

---

## Passwort-Einrichtung

1. **Standard (Browser):** Beim ersten Öffnen ist der Lesezugriff im LAN offen. Nach Klick auf **„Passwort setzen“** wird das Passwort (mind. 8 Zeichen) direkt im Browser vergeben. Gespeichert wird ausschließlich ein gesalzener `PBKDF2-SHA256`-Hash in `/data/auth.json`.
2. **Vorab per Umgebungsvariable:** Wird `RCT_ADMIN_PASSWORD` gesetzt, ist das Passwort ab dem Start aktiv und die Ersteinrichtung entfällt.
3. **Passwort vergessen:** `/data/auth.json` löschen (oder `RCT_ADMIN_PASSWORD` neu setzen) und den Container neu starten.

---

## Schnellstart mit Docker Compose

```bash
cd docker/openrct-server
docker compose up -d
```

Danach ist die Web-UI unter `http://<SERVER-IP>:8080` und der Proxy unter `<SERVER-IP>:8899` erreichbar.

### Lokal selbst bauen

Der Build-Context ist das Repository-Hauptverzeichnis:

```bash
docker build -f docker/openrct-server/Dockerfile -t openrct-server:latest .
```

---

## Installation auf dem MikroTik RB5009 (RouterOS 7)

> **Beispiel-IPs anpassen:**
> * Wechselrichter: `192.168.178.100`
> * Gateway (RB5009 Bridge): `192.168.178.1`
> * Freie IP für den Container: `192.168.178.251`
> * Externer Speicher (USB-HDD/SSD): `usb1`

### 1. Virtuelle Netzwerkkarte (`veth`) & Mount anlegen
```routeros
/interface/veth/add name=veth-openrct-server address=192.168.178.251/24 gateway=192.168.178.1
/interface/bridge/port/add bridge=bridge interface=veth-openrct-server
/container/mounts/add list=openrct-server-data src=usb1/openrct-server-data dst=/data
```

### 2. Umgebungsvariablen anlegen (RouterOS ≥ 7.20)
```routeros
/container/envs/add list=openrct-server key=RCT_UPSTREAM value=192.168.178.100:8899
/container/envs/add list=openrct-server key=RCT_PROXY_ENABLED value=true
/container/envs/add list=openrct-server key=RCT_PROXY_READ_ONLY value=false
/container/envs/add list=openrct-server key=TZ value=Europe/Berlin
```
> *Hinweis für ältere RouterOS-Versionen (`< 7.20`):* `name=` statt `list=` (bei `envs` und `mounts`) sowie `envlist=` / `mounts=` statt `envlists=` / `mountlists=` verwenden.

### 3a. Container aus GHCR laden
```routeros
/container/config/set registry-url=https://ghcr.io tmpdir=usb1/tmp-container
/container/add remote-image=mastertryce/openrct-server:latest \
  interface=veth-openrct-server envlists=openrct-server mountlists=openrct-server-data \
  root-dir=usb1/openrct-server-root start-on-boot=yes logging=yes
```

### 3b. Alternative: Offline-`.tar` aus den GitHub Releases
Lade `openrct-server-arm64.tar` von den [Releases](https://github.com/mastertryce/OpenRCT/releases/latest) herunter, kopiere sie auf `usb1/` und importiere sie:
```routeros
/container/add file=usb1/openrct-server-arm64.tar \
  interface=veth-openrct-server envlists=openrct-server mountlists=openrct-server-data \
  root-dir=usb1/openrct-server-root start-on-boot=yes logging=yes
```

### 4. Starten & prüfen
```routeros
/container/start [find where interface=veth-openrct-server]
/log/print where topics~"container"
```

* Web-Oberfläche: **`http://192.168.178.251:8080`**
* TCP-Proxy (für Home Assistant, evcc, RCT Power App): **`192.168.178.251:8899`**
