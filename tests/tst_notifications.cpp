#include <QtTest>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QSettings>
#include <QUuid>
#include <QJsonDocument>
#include "notificationplan.h"
#include "assignmentmanager.h"
#ifdef Q_OS_WIN
#include "windowsnotificationregistration.h"
#include <QProcess>
#include <QScopeGuard>
#endif

class NotificationTests : public QObject {
    Q_OBJECT
    QTemporaryDir m_settings;
    const qint64 now = 1800000000000;
    QJsonObject assignment(qint64 deadline) const {
        return {{"id", "12345678-1234-1234-1234-123456789abc"}, {"course", "Signals"},
                {"title", "Fourier <&> transforms"}, {"deadline", deadline}, {"isCompleted", false}};
    }
    QString path() const { return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/assignments.json"; }
private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("MashghBanNotificationTests");
        QCoreApplication::setApplicationName(QUuid::createUuid().toString(QUuid::WithoutBraces));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settings.path());
    }
    void intervalsAndTitles() {
        const qint64 deadline = now + 10LL * 86400000;
        const auto plan = NotificationPlan::build({assignment(deadline)}, "en", now);
        const auto reminders = plan["reminders"].toArray();
        QCOMPARE(reminders.size(), 5);
        const QList<qint64> seconds {604800,259200,86400,21600,3600};
        for (int i=0;i<5;++i) {
            const auto r = reminders[i].toObject();
            QCOMPARE(r["at"].toInteger(), deadline-seconds[i]*1000);
            QCOMPARE(r["title"].toString(), QString("Signals | Fourier <&> transforms"));
        }
    }
    void locales() {
        const QJsonArray tasks {assignment(now+10LL*86400000)};
        auto fa = NotificationPlan::build(tasks,"fa",now)["reminders"].toArray();
        auto en = NotificationPlan::build(tasks,"en",now)["reminders"].toArray();
        QCOMPARE(NotificationPlan::build(tasks,"de",now), NotificationPlan::build(tasks,"en",now));
        QCOMPARE(fa[4].toObject()["body"].toString(), QString::fromUtf8("یه ساعت مونده! داداش دیگه چت جی پی تی هم نمیتونه الان جمعش کنه، بجنب ناموسا"));
        QVERIFY(en[4].toObject()["body"].toString().startsWith("1 hour left!"));
        for (int i=0;i<5;++i) QCOMPARE(fa[i].toObject()["id"], en[i].toObject()["id"]);
    }
    void pastCompletedAndDuplicates() {
        auto a = assignment(now+7200000);
        QCOMPARE(NotificationPlan::build({a,a},"en",now)["reminders"].toArray().size(),1);
        a["isCompleted"]=true;
        QVERIFY(NotificationPlan::build({a},"en",now)["reminders"].toArray().isEmpty());
        QVERIFY(NotificationPlan::build({assignment(now+3600000)},"en",now)["reminders"].toArray().isEmpty());
    }
    void migratesAndPersistsIds() {
        QDir().mkpath(QFileInfo(path()).absolutePath());
        QFile file(path()); QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("[{\"title\":\"Old task\",\"course\":\"Math\",\"dueDate\":\"2027-06-01\",\"dueTime\":\"12:00\"}]"); file.close();
        AssignmentManager first;
        QCOMPARE(first.rowCount(),1);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto firstId = QJsonDocument::fromJson(file.readAll()).array()[0].toObject()["id"].toString(); file.close();
        QVERIFY(!QUuid(firstId).isNull());
        AssignmentManager second;
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(file.readAll()).array()[0].toObject()["id"].toString(),firstId); file.close();
        QVERIFY(!second.addAssignment("x","","Math",2027,6,1,25,0));
        QVERIFY(second.addAssignment("x","","Math",2027,6,1,13,0));
        second.toggleCompleted(0);
        QVERIFY(second.deleteAssignment(1));
        AssignmentManager third;
        QCOMPARE(third.rowCount(),1);
        QCOMPARE(third.data(third.index(0), AssignmentManager::IsCompletedRole).toBool(),true);
    }
#ifdef Q_OS_WIN
    void windowsSchedulesCancelsAndDeliversAfterHelperExits() {
        const QString appId = QStringLiteral("MashghBan.Tests.") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        QString error;
        QVERIFY2(registerWindowsNotifications(&error, appId), qPrintable(error));
        QVERIFY2(QFile::exists(qEnvironmentVariable("APPDATA") + "/Microsoft/Windows/Start Menu/Programs/" + appId + ".lnk"), "Notification shortcut is not in the physical Start Menu.");
        QTemporaryDir temp;
        const QString helper = QCoreApplication::applicationDirPath() + "/MashghBan.Reminders.exe";
        const QString snapshot = temp.filePath("snapshot.json");
        QVERIFY(QFile::exists(helper));
        auto write = [&](const QJsonArray &reminders) {
            QFile file(snapshot); if (!file.open(QIODevice::WriteOnly)) return false;
            return file.write(QJsonDocument(QJsonObject{{"reminders", reminders}}).toJson()) > 0;
        };
        auto run = [&](const QString &command = QString()) {
            QProcess process;
            process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) { args->flags |= 0x08000000; });
            process.setProcessChannelMode(QProcess::MergedChannels);
            process.start(helper, {command.isEmpty() ? snapshot : command,appId});
            if (!process.waitForFinished(20000)) return QByteArray("Helper timeout");
            return process.readAll();
        };
        auto cleanup = qScopeGuard([&] {
            write({}); run();
            run("--clear-history");
            QFile::remove(QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation) + '/' + appId + ".lnk");
            QSettings identity(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\AppUserModelId\\") + appId, QSettings::NativeFormat);
            identity.remove(QString()); identity.sync();
        });
        const auto at = QDateTime::currentMSecsSinceEpoch() + 86400000;
        QVERIFY(write({QJsonObject{{"assignmentId","test"},{"at",at},{"language","fa"},
            {"title","Test <&> | Persian فارسی"},{"body","یه ساعت مونده! <&>"}}}));
        const auto scheduled = run();
        QVERIFY2(scheduled.contains("OK:1"), scheduled.constData());
        // A fresh Windows identity must be initialized before scheduling.
        // Merely accepting AddToSchedule is insufficient: Windows otherwise
        // drops the toast at delivery with ERROR_NOT_FOUND.
        const auto initialized = QJsonDocument::fromJson(run("--inspect")).object();
        QCOMPARE(initialized["setting"].toString(), QString("Enabled"));
        QVERIFY(initialized["history"].toArray().isEmpty());
        QVERIFY(write({}));
        const auto canceled = run();
        QVERIFY2(canceled.contains("OK:0"), canceled.constData());
        QVERIFY(write({QJsonObject{{"assignmentId","delivery-check"},
            {"at",QDateTime::currentMSecsSinceEpoch()+4000},{"language","en"},
            {"title","MashghBan | Delivery check"},{"body","Windows delivered this reminder after its helper exited."}}}));
        const auto queuedForDelivery = run();
        QVERIFY2(queuedForDelivery.contains("OK:1"), queuedForDelivery.constData());
        // The scheduling process has exited. Inspect the Windows notification
        // history from a new process to prove OS delivery, including while closed.
        QElapsedTimer elapsed; elapsed.start();
        QJsonObject delivered;
        while (elapsed.elapsed() < 15000) {
            QTest::qWait(500);
            delivered = QJsonDocument::fromJson(run("--inspect")).object();
            if (!delivered["history"].toArray().isEmpty()) break;
        }
        QCOMPARE(delivered["scheduledCount"].toInt(-1), 0);
        const auto history = delivered["history"].toArray();
        QCOMPARE(history.size(), 1);
        QCOMPARE(history[0].toObject()["group"].toString(), QString("MashghBan"));
        QVERIFY(history[0].toObject()["xml"].toString().contains("MashghBan | Delivery check"));
    }
#endif
    void cleanupTestCase() { QFile::remove(path()); QDir().rmdir(QFileInfo(path()).absolutePath()); }
};
QTEST_GUILESS_MAIN(NotificationTests)
#include "tst_notifications.moc"
