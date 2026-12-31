#pragma once

#include "../rct/RctTypes.h"
#include <QByteArray>
#include <QHash>
#include <QString>

namespace rct {

/**
 * Password & session manager for openrct-server.
 * Uses PBKDF2-HMAC-SHA256 (pure QtCore) with random 16-byte salt.
 * Only salted hashes are persisted in <dataDir>/auth.json.
 */
class AuthManager {
public:
    static constexpr int kMinPasswordLength = 8;
    static constexpr int kDefaultIterations = 100000;
    static constexpr qint64 kSessionTtlSec = 7 * 24 * 3600; // 7 days

    void init(const QString& dataDir,
              const QString& envPassword = QString(),
              bool authDisabled = false,
              int envRequireAuthRead = -1); // -1 = keep stored/default(false), 0 = false, 1 = true

    bool authDisabled() const { return m_authDisabled; }
    bool hasPassword() const { return !m_passwordHash.isEmpty(); }
    bool needsSetup() const { return !m_authDisabled && !hasPassword(); }
    bool requireAuthRead() const { return !m_authDisabled && m_requireAuthRead; }

    QString authFilePath() const;

    // Creates initial password (fails if already configured). Returns new session token on success.
    QString setupInitialPassword(const QString& password, QString* errOut = nullptr);

    // Verifies password and creates a new session token (default role: User).
    QString login(const QString& password, QString* errOut = nullptr);

    void logout(const QString& token);

    bool changePassword(const QString& oldPassword, const QString& newPassword, QString* errOut = nullptr);

    bool setRequireAuthRead(bool required, QString* errOut = nullptr);

    bool validateSession(const QString& token) const;
    AccessRole sessionRole(const QString& token) const;
    bool setSessionRole(const QString& token, AccessRole role);

    bool canRead(const QString& token) const;
    bool canWrite(const QString& token) const;

    static QByteArray pbkdf2Sha256(const QByteArray& password, const QByteArray& salt, int iterations, int dkLen = 32);
    static bool constantTimeEqual(const QByteArray& a, const QByteArray& b);

private:
    struct Session {
        qint64 expiresAtSec = 0;
        AccessRole role = AccessRole::User;
    };

    bool loadFromDisk();
    bool saveToDisk(QString* errOut = nullptr) const;
    QString createSession();
    void setPasswordHash(const QString& password);
    bool verifyPassword(const QString& password) const;
    void pruneExpiredSessions(qint64 nowSec);

    QString m_dataDir;
    bool m_authDisabled = false;
    bool m_requireAuthRead = false;
    QByteArray m_salt;
    QByteArray m_passwordHash;
    int m_iterations = kDefaultIterations;
    mutable QHash<QString, Session> m_sessions;
};

} // namespace rct
