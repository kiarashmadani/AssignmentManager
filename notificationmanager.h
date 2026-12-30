#pragma once
#include <QObject>
#include <QJsonArray>
#ifdef Q_OS_WIN
#include <QProcess>
#endif

class NotificationManager : public QObject {
    Q_OBJECT
public:
    explicit NotificationManager(QObject *parent = nullptr);
    void update(const QJsonArray &assignments);
    void setLanguage(const QString &language);
    void enable();
    void disable();
    bool enabled() const;
    bool connected() const;
    QString status() const { return m_status; }
signals:
    void changed();
private:
    void synchronize();
    void refreshStatus();
    void setStatus(const QString &status);
    void setConnected(bool connected);
    QString text(const char *english, const char *persian) const;
    QJsonArray m_assignments;
    QString m_language = QStringLiteral("en");
    QString m_status;
    bool m_enabled = false;
    bool m_connected = false;
    bool m_windowsPending = false;
#ifdef Q_OS_WIN
    QProcess *m_windowsProcess = nullptr;
    bool m_windowsProcessEnabled = false;
#endif
};
