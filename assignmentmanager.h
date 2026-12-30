#ifndef ASSIGNMENTMANAGER_H
#define ASSIGNMENTMANAGER_H

#include <QAbstractListModel>
#include <qqml.h>
#include <QVector>
#include <QDate>
#include <QTime>
#include <QDateTime>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QByteArray>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QStandardPaths>
#include <QDir>

#ifdef Q_OS_ANDROID
#include <QJniObject>
#include <QCoreApplication>
#endif

class NotificationManager;

struct Assignment {
    QString id;
    qint64 deadlineTimestamp = 0;
    QString title;
    QString description;
    QString course;
    QDate dueDate;
    QTime dueTime;
    bool isCompleted = false;
    bool isUrgent = false;
};

class AssignmentManager : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(int      totalCount              READ totalCount             NOTIFY statesChanged FINAL)
    Q_PROPERTY(int      totalCompleted          READ totalCompleted         NOTIFY statesChanged FINAL)
    Q_PROPERTY(int      dueCompleteToday        READ dueCompleteToday       NOTIFY statesChanged FINAL)
    Q_PROPERTY(int      overdueCount            READ overdueCount           NOTIFY statesChanged FINAL)
    Q_PROPERTY(int      urgentCount             READ urgentCount            NOTIFY statesChanged FINAL)
    Q_PROPERTY(int      urgentPendingCount      READ urgentPendingCount     NOTIFY statesChanged FINAL)
    Q_PROPERTY(int      completionPercentage    READ completionPercentage   NOTIFY statesChanged FINAL)
    Q_PROPERTY(qreal    completionRatio         READ completionRatio        NOTIFY statesChanged FINAL)
    Q_PROPERTY(qreal    overdueRatio            READ overdueRatio           NOTIFY statesChanged FINAL)
    Q_PROPERTY(qreal    urgentRatio             READ urgentRatio            NOTIFY statesChanged FINAL)
    Q_PROPERTY(qreal    urgentPendingRatio      READ urgentPendingRatio     NOTIFY statesChanged FINAL)

    Q_PROPERTY(bool notificationEnabled READ notificationEnabled NOTIFY notificationChanged)
    Q_PROPERTY(bool notificationConnected READ notificationConnected NOTIFY notificationChanged)
    Q_PROPERTY(QString notificationStatus READ notificationStatus NOTIFY notificationChanged)
public:
    bool notificationEnabled() const;
    bool notificationConnected() const;
    QString notificationStatus() const;
    enum Roles {
        TitleRole = Qt::UserRole + 1,
        DescriptionRole,
        CourseRole,
        DayRole,
        DeadlineHoursRole,
        DeadlineMinutesRole,
        IsCompletedRole,
        IsOverdueRole,
        IsUrgentRole
    };

    explicit AssignmentManager(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QHash<int, QByteArray> roleNames() const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    int totalCount() const;
    int totalCompleted() const;
    int dueCompleteToday() const;
    int overdueCount() const;
    int urgentCount() const;
    int urgentPendingCount() const;
    int completionPercentage() const;
    qreal completionRatio() const;
    qreal overdueRatio() const;
    qreal urgentRatio() const;
    qreal urgentPendingRatio() const;

public slots:
    bool addAssignment(
        const QString &title,
        const QString &description,
        const QString &course,
        int year, int month, int day,
        int hour, int minute,
        bool isUrgent = false);

    void toggleCompleted(int row);
    bool deleteAssignment(int row);
    void getCalendarOnline();
    void setNotificationLanguage(const QString &language);
    void enableNotifications();
    void disableNotifications();
    void saveToFiles();
    void loadFromFiles();
    void syncThemeToWeb(int themeIndex, const QString &languageCode, const QString &bg, const QString &primary, const QString &accent, const QString &secondary, bool isDark);
    int getSavedThemeIndex() const;
    QString getSavedLanguage() const;

private:
    QVector<Assignment> m_assignments;
    QNetworkAccessManager *m_netManager = nullptr;

    NotificationManager *m_notifications = nullptr;
    void updateNotifications();

signals:
    void notificationChanged();
    void validationError(const QString& msg);
    void onlineCalendarReady(int year, int month, int day, int hour, int minute);
    void statesChanged();
    void assignmentToggled(const QString &title, bool isCompleted);
    void assignmentDeleted(const QString &title);
};

#endif // ASSIGNMENTMANAGER_H
