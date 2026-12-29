#ifndef MOODLECLIENT_H
#define MOODLECLIENT_H

#include <QObject>
#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

class MoodleClient : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString apiBaseUrl READ apiBaseUrl WRITE setApiBaseUrl NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool connected READ connected NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool pairing READ pairing NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool syncing READ syncing NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString fullName READ fullName NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString sourceScope READ sourceScope NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString lastError READ lastError NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY stateChanged FINAL)
    Q_PROPERTY(QDateTime lastSuccessfulSync READ lastSuccessfulSync NOTIFY stateChanged FINAL)

public:
    explicit MoodleClient(QObject *parent = nullptr);
    QString apiBaseUrl() const { return m_apiBaseUrl; }
    bool connected() const { return !m_token.isEmpty(); }
    bool pairing() const { return m_pairing; }
    bool syncing() const { return m_syncing; }
    QString fullName() const { return m_fullName; }
    QString sourceScope() const { return m_sourceScope; }
    QString lastError() const { return m_lastError; }
    QString statusMessage() const { return m_statusMessage; }
    QDateTime lastSuccessfulSync() const { return m_lastSuccessfulSync; }

    Q_INVOKABLE void setApiBaseUrl(const QString &url);
    Q_INVOKABLE void connectToMoodle();
    Q_INVOKABLE void cancelConnection();
    Q_INVOKABLE void syncNow();
    Q_INVOKABLE void disconnectFromMoodle();
    Q_INVOKABLE void restoreSession();

signals:
    void stateChanged();
    void assignmentsReceived(const QJsonArray &assignments, const QString &sourceScope);
    void sessionCleared(const QString &sourceScope);
    void errorOccurred(const QString &message);
    void syncSucceeded(int count);

protected:
    // Separate the OS browser handoff so protocol tests can use a local fake server.
    virtual bool openAuthorizationUrl(const QUrl &url);

private:
    void pollAuthorization();
    void syncAssignments(bool interactive);
    void stopPairing();
    void abortRequests();
    bool saveSession();
    void clearSession();
    void fail(const QString &message, bool notify = true);
    QNetworkRequest request(const QString &endpoint, const QByteArray &token = {}) const;
    void guardReply(QNetworkReply *reply);
    QString responseError(QNetworkReply *reply) const;

    QNetworkAccessManager m_network;
    QTimer m_pollTimer;
    QTimer m_pairingTimeout;
    QElapsedTimer m_pairingClock;
    QPointer<QNetworkReply> m_pollReply;
    QPointer<QNetworkReply> m_syncReply;
    QPointer<QNetworkReply> m_revokeReply;
    quint64 m_generation = 0;
    QString m_apiBaseUrl = QStringLiteral("http://localhost/moodle/local/mashghban");
    QByteArray m_secret;
    QByteArray m_token;
    QString m_fullName;
    QString m_sourceScope;
    QString m_lastError;
    QString m_statusMessage;
    QDateTime m_lastSuccessfulSync;
    bool m_pairing = false;
    bool m_syncing = false;
    bool m_restored = false;
};

#endif
