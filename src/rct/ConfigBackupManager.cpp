#include "ConfigBackupManager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>

namespace rct {

QString ConfigBackupManager::backupDir() {
    const QString envDir = qEnvironmentVariable("RCT_DATA_DIR").trimmed();
    QString base = envDir.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        : envDir;
    if (base.isEmpty()) {
        base = QDir::homePath() + QStringLiteral("/.local/share/openrct");
    }
    QString dir = base + QStringLiteral("/backups");
    QDir().mkpath(dir);
    return dir;
}

bool ConfigBackupManager::savePreWriteBackup(const BackupRecord& rec, QString* savedPathOut) {
    const QString dir = backupDir();
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz"));
    QString safeName = rec.oidName;
    safeName.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")), QStringLiteral("_"));
    const QString path = QStringLiteral("%1/%2_%3.json").arg(dir, stamp, safeName);

    auto toJsonVal = [](const QVariant& v) -> QJsonValue {
        if (v.metaType().id() == QMetaType::QByteArray) {
            return QJsonValue(QStringLiteral("hex:") + QString::fromLatin1(v.toByteArray().toHex()));
        }
        return QJsonValue::fromVariant(v);
    };

    QJsonObject obj;
    obj[QStringLiteral("timestamp")] = rec.timestampIso.isEmpty()
        ? QDateTime::currentDateTime().toString(Qt::ISODate)
        : rec.timestampIso;
    obj[QStringLiteral("host")] = rec.host;
    obj[QStringLiteral("role")] = rec.role;
    obj[QStringLiteral("oid_hex")] = QStringLiteral("0x%1").arg(rec.oid, 8, 16, QLatin1Char('0')).toUpper();
    obj[QStringLiteral("oid_name")] = rec.oidName;
    obj[QStringLiteral("data_type")] = rec.dataType;
    obj[QStringLiteral("old_value")] = toJsonVal(rec.oldValue);
    obj[QStringLiteral("new_value")] = toJsonVal(rec.newValue);
    obj[QStringLiteral("old_display")] = rec.oldDisplay;
    obj[QStringLiteral("new_display")] = rec.newDisplay;

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    file.close();
    if (savedPathOut) *savedPathOut = path;
    return true;
}

QVector<BackupRecord> ConfigBackupManager::listBackups() {
    QVector<BackupRecord> out;
    QDir dir(backupDir());
    const QFileInfoList files = dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name | QDir::Reversed);
    for (const QFileInfo& fi : files) {
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        if (!doc.isObject()) continue;
        QJsonObject o = doc.object();
        BackupRecord r;
        r.filePath = fi.absoluteFilePath();
        r.timestampIso = o.value(QStringLiteral("timestamp")).toString();
        r.host = o.value(QStringLiteral("host")).toString();
        r.role = o.value(QStringLiteral("role")).toString();
        bool ok = false;
        r.oid = o.value(QStringLiteral("oid_hex")).toString().toUInt(&ok, 16);
        r.oidName = o.value(QStringLiteral("oid_name")).toString();
        r.dataType = o.value(QStringLiteral("data_type")).toString();
        auto fromJsonVal = [](const QJsonValue& jv) -> QVariant {
            if (jv.isString() && jv.toString().startsWith(QStringLiteral("hex:"))) {
                return QVariant(QByteArray::fromHex(jv.toString().mid(4).toLatin1()));
            }
            return jv.toVariant();
        };
        r.oldValue = fromJsonVal(o.value(QStringLiteral("old_value")));
        r.newValue = fromJsonVal(o.value(QStringLiteral("new_value")));
        r.oldDisplay = o.value(QStringLiteral("old_display")).toString();
        r.newDisplay = o.value(QStringLiteral("new_display")).toString();
        out.append(r);
    }
    return out;
}

} // namespace rct
