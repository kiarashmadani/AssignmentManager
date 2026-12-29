#include "assignmentmanager.h"
#include "moodleassignment.h"
#include "moodleclient.h"
#include "moodlecredentials.h"

#include <QAbstractItemModelTester>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>
#include <functional>

// Session persistence is an in-memory test double; never touch real credentials.
static QByteArray session;
QByteArray MoodleCredentials::read() { return session; }
bool MoodleCredentials::write(const QByteArray &value) { session = value; return true; }
bool MoodleCredentials::clear() { session.clear(); return true; }

static QJsonObject assignment(QString title = QStringLiteral("Signal HW 1"))
{
    return {{"id", "moodle_assign_1"}, {"title", title}, {"description", ""},
            {"course", "Signal and Systems"}, {"deadline", "2026-12-27T02:30:00+03:30"},
            {"updatedAt", 1797770000}};
}

class FakeMoodle : public QTcpServer
{
public:
    struct Response { int status = 200; QByteArray body; int delay = 0; QByteArray extraHeaders; };
    std::function<Response(QByteArray, QByteArray, QByteArray)> handler;

    FakeMoodle()
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (hasPendingConnections()) {
                QTcpSocket *socket = nextPendingConnection();
                auto buffer = std::make_shared<QByteArray>();
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket, buffer] {
                    buffer->append(socket->readAll());
                    const int headerEnd = buffer->indexOf("\r\n\r\n");
                    if (headerEnd < 0 || socket->property("handled").toBool()) return;
                    const QByteArray headers = buffer->left(headerEnd);
                    int length = 0;
                    for (const auto &line : headers.split('\n'))
                        if (line.toLower().startsWith("content-length:"))
                            length = line.mid(15).trimmed().toInt();
                    if (buffer->size() < headerEnd + 4 + length) return;
                    socket->setProperty("handled", true);
                    const QByteArray path = headers.split(' ').value(1);
                    const auto response = handler(path, headers, buffer->mid(headerEnd + 4, length));
                    QTimer::singleShot(response.delay, socket, [socket, response] {
                        socket->write("HTTP/1.1 " + QByteArray::number(response.status)
                            + " Response\r\nContent-Type: application/json\r\nConnection: close\r\n"
                            + response.extraHeaders + "Content-Length: "
                            + QByteArray::number(response.body.size()) + "\r\n\r\n" + response.body);
                        socket->disconnectFromHost();
                    });
                });
            }
        });
    }
    QString baseUrl() const
    { return QStringLiteral("http://127.0.0.1:%1/moodle/local/mashghban").arg(serverPort()); }
};

class TestClient : public MoodleClient
{
public:
    QUrl loginUrl;
    bool browserOpens = true;
protected:
    bool openAuthorizationUrl(const QUrl &url) override { loginUrl = url; return browserOpens; }
};

class MoodleTests : public QObject
{
    Q_OBJECT
    QTemporaryDir m_directory{QDir::current().filePath(QStringLiteral("moodle-tests-XXXXXX"))};
private slots:
    void initTestCase()
    {
        QVERIFY(m_directory.isValid());
        QCoreApplication::setOrganizationName("MashghBanTests");
        QCoreApplication::setApplicationName("MoodleTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_directory.path());
    }
    void init() { session.clear(); QSettings().clear(); }

    void mergePreservesLocalStateAndPersists()
    {
        const QString path = m_directory.filePath("merge.json");
        AssignmentManager model(nullptr, path);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QVERIFY(model.addAssignment("Manual", "", "Local", 2027, 1, 1, 12, 0, true));
        QVERIFY(model.mergeMoodleAssignments({assignment()}, "account-a"));
        model.toggleCompleted(1);
        auto updated = assignment("Updated remotely");
        // Overrides can change a deadline without changing updatedAt.
        updated["deadline"] = "2026-12-28T09:00:00Z";
        QVERIFY(model.mergeMoodleAssignments({updated}, "account-a"));
        QVERIFY(model.mergeMoodleAssignments({updated}, "account-a"));
        QCOMPARE(model.rowCount(), 2);
        QVERIFY(model.data(model.index(1), AssignmentManager::IsCompletedRole).toBool());
        QVERIFY(model.data(model.index(0), AssignmentManager::IsUrgentRole).toBool());
        QCOMPARE(model.data(model.index(1), AssignmentManager::TitleRole).toString(), "Updated remotely");
        AssignmentManager restored(nullptr, path);
        QCOMPARE(restored.rowCount(), 2);
        QCOMPARE(restored.data(restored.index(1), AssignmentManager::ExternalIdRole).toString(), "moodle_assign_1");
        QVERIFY(restored.data(restored.index(1), AssignmentManager::IsCompletedRole).toBool());
        QCOMPARE(restored.data(restored.index(1), AssignmentManager::DeadlineRole).toDateTime(),
                 QDateTime::fromString("2026-12-28T09:00:00Z", Qt::ISODate));
        restored.clearMoodleAssignments("account-a");
        QCOMPARE(restored.rowCount(), 1);
        QCOMPARE(restored.data(restored.index(0), AssignmentManager::TitleRole).toString(), "Manual");
    }

    void invalidBatchIsAtomicAndScopesAreSeparate()
    {
        AssignmentManager model(nullptr, m_directory.filePath("atomic.json"));
        QVERIFY(model.mergeMoodleAssignments({assignment()}, "a"));
        model.toggleCompleted(0);
        QVERIFY(model.mergeMoodleAssignments({assignment()}, "b"));
        QCOMPARE(model.rowCount(), 2);
        QVERIFY(!model.data(model.index(1), AssignmentManager::IsCompletedRole).toBool());
        auto invalid = assignment();
        invalid["deadline"] = "2026-12-28T09:00:00"; // Offset is required by the API.
        QVERIFY(!model.mergeMoodleAssignments({assignment("Must not change"), invalid}, "a"));
        QCOMPARE(model.data(model.index(0), AssignmentManager::TitleRole).toString(), "Signal HW 1");
        QVERIFY(!model.mergeMoodleAssignments({assignment(), assignment()}, "a"));
        QVERIFY(model.mergeMoodleAssignments({}, "a"));
        QCOMPARE(model.rowCount(), 2); // Missing remote entries are retained.
        model.clearMoodleAssignments("a");
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.data(model.index(0), AssignmentManager::SourceScopeRole).toString(), "b");
    }

    void legacyFilesLoadAndTimezoneIsPreserved()
    {
        const QString path = m_directory.filePath("legacy.json");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"([{"title":"Old card","description":"","course":"Local","dueDate":"2027-01-01","dueTime":"12:00","isUrgent":true}])");
        file.close();
        AssignmentManager model(nullptr, path);
        QCOMPARE(model.rowCount(), 1);
        QVERIFY(model.data(model.index(0), AssignmentManager::ExternalIdRole).toString().isEmpty());
        QVERIFY(model.mergeMoodleAssignments({assignment()}, "scope"));
        QCOMPARE(model.data(model.index(1), AssignmentManager::DeadlineRole).toDateTime().toUTC(),
                 QDateTime::fromString("2026-12-26T23:00:00Z", Qt::ISODate));
        model.clearMoodleAssignments();
        QCOMPARE(model.rowCount(), 1);
    }

    void pairingFetchesJsonAndSendsBearerHeader()
    {
        FakeMoodle server;
        TestClient client;
        client.setApiBaseUrl(server.baseUrl());
        int polls = 0, fetches = 0;
        bool challengeMatches = false, bearerMatches = false;
        server.handler = [&](QByteArray path, QByteArray headers, QByteArray body) {
            if (path.endsWith("poll.php")) {
                const QByteArray secret = QJsonDocument::fromJson(body).object().value("secret").toString().toLatin1();
                challengeMatches = secret.size() == 64 && QUrlQuery(client.loginUrl).queryItemValue("challenge")
                    == QString::fromLatin1(QCryptographicHash::hash(secret, QCryptographicHash::Sha256).toHex());
                if (++polls == 1) return FakeMoodle::Response{200, R"({"status":"pending"})"};
                return FakeMoodle::Response{200, QJsonDocument(QJsonObject{{"status", "authorized"},
                    {"token", QString(64, 'a')}, {"fullName", "Ali Rezaei"}}).toJson()};
            }
            ++fetches;
            bearerMatches = headers.toLower().contains("authorization: bearer " + QByteArray(64, 'a'))
                && !path.contains("token=");
            return FakeMoodle::Response{200, QJsonDocument(QJsonObject{{"fullName", "Ali Rezaei"},
                {"assignments", QJsonArray{assignment()}}}).toJson()};
        };
        QSignalSpy received(&client, &MoodleClient::assignmentsReceived);
        client.connectToMoodle();
        QVERIFY(client.pairing());
        QTRY_COMPARE_WITH_TIMEOUT(received.count(), 1, 6000);
        QVERIFY(challengeMatches);
        QVERIFY(bearerMatches);
        QVERIFY(client.connected());
        QVERIFY(!client.pairing());
        QCOMPARE(client.fullName(), "Ali Rezaei");
        QCOMPARE(fetches, 1);
        QVERIFY(client.lastSuccessfulSync().isValid());
        QVERIFY(!session.isEmpty());
    }

    void cancelDiscardsLateAuthorization()
    {
        FakeMoodle server;
        server.handler = [](QByteArray, QByteArray, QByteArray) {
            return FakeMoodle::Response{200, QJsonDocument(QJsonObject{{"status", "authorized"},
                {"token", QString(64, 'a')}, {"fullName", "Ali"}}).toJson(), 150};
        };
        TestClient client;
        client.setApiBaseUrl(server.baseUrl());
        QSignalSpy received(&client, &MoodleClient::assignmentsReceived);
        client.connectToMoodle();
        QTest::qWait(30);
        client.cancelConnection();
        QTest::qWait(250);
        QVERIFY(!client.connected());
        QVERIFY(!client.pairing());
        QVERIFY(session.isEmpty());
        QCOMPARE(received.count(), 0);
    }

    void restoreOfflineRetainsCacheAndManualRetryReportsError()
    {
        FakeMoodle server;
        server.handler = [](QByteArray, QByteArray, QByteArray) {
            return FakeMoodle::Response{503, R"({"error":"Unavailable"})"};
        };
        session = savedSession(server.baseUrl());
        TestClient client;
        QSignalSpy received(&client, &MoodleClient::assignmentsReceived);
        QSignalSpy errors(&client, &MoodleClient::errorOccurred);
        client.restoreSession();
        QTRY_VERIFY(!client.lastError().isEmpty());
        QVERIFY(client.connected());
        QCOMPARE(errors.count(), 0);
        QCOMPARE(received.count(), 0);
        client.syncNow();
        QTRY_COMPARE(errors.count(), 1);
    }

    void invalidJsonDoesNotEmitAssignmentsAnd401ClearsSession()
    {
        FakeMoodle server;
        int responseStatus = 200;
        server.handler = [&](QByteArray, QByteArray, QByteArray) {
            return FakeMoodle::Response{responseStatus, "<html>Login</html>"};
        };
        session = savedSession(server.baseUrl());
        TestClient client;
        QSignalSpy received(&client, &MoodleClient::assignmentsReceived);
        QSignalSpy cleared(&client, &MoodleClient::sessionCleared);
        client.restoreSession();
        QTRY_VERIFY(!client.lastError().isEmpty());
        QVERIFY(client.connected());
        QCOMPARE(received.count(), 0);
        responseStatus = 401;
        client.syncNow();
        QTRY_VERIFY(!client.connected());
        QVERIFY(session.isEmpty());
        QCOMPARE(cleared.count(), 1);
    }

    void disconnectRevokesAndClearsOnlyImportedCards()
    {
        FakeMoodle server;
        int revoked = 0;
        server.handler = [&](QByteArray path, QByteArray headers, QByteArray) {
            if (path.endsWith("revoke.php")) {
                if (headers.toLower().contains("authorization: bearer " + QByteArray(64, 'a'))) ++revoked;
                return FakeMoodle::Response{200, R"({"status":"revoked"})"};
            }
            return FakeMoodle::Response{200, R"({"fullName":"Ali","assignments":[]})"};
        };
        session = savedSession(server.baseUrl());
        TestClient client;
        AssignmentManager model(nullptr, m_directory.filePath("logout.json"));
        QVERIFY(model.addAssignment("Manual", "", "Local", 2027, 1, 1, 0, 0));
        QObject::connect(&client, &MoodleClient::sessionCleared, &model, &AssignmentManager::clearMoodleAssignments);
        client.restoreSession();
        QVERIFY(model.mergeMoodleAssignments({assignment()}, client.sourceScope()));
        client.disconnectFromMoodle();
        QCOMPARE(model.rowCount(), 1);
        QVERIFY(!client.connected());
        QVERIFY(session.isEmpty());
        QTRY_COMPARE(revoked, 1);
    }

    void redirectsAreNotFollowedAndUrlsAreValidated()
    {
        FakeMoodle server;
        int requests = 0;
        server.handler = [&](QByteArray, QByteArray, QByteArray) {
            ++requests;
            return FakeMoodle::Response{302, "", 0, "Location: " + server.baseUrl().toUtf8() + "/elsewhere\r\n"};
        };
        session = savedSession(server.baseUrl());
        TestClient client;
        client.restoreSession();
        QTRY_VERIFY(!client.lastError().isEmpty());
        QCOMPARE(requests, 1);
        TestClient other;
        const QString original = other.apiBaseUrl();
        other.setApiBaseUrl("https://user:password@example.org/api?token=abc");
        QCOMPARE(other.apiBaseUrl(), original);
        QVERIFY(!other.lastError().isEmpty());
        other.browserOpens = false;
        other.connectToMoodle();
        QVERIFY(!other.pairing());
        QVERIFY(!other.connected());
    }

private:
    static QByteArray savedSession(const QString &url)
    {
        return QJsonDocument(QJsonObject{{"apiBaseUrl", url}, {"token", QString(64, 'a')},
            {"fullName", "Ali"}, {"sourceScope", "11111111-1111-4111-8111-111111111111"}}).toJson();
    }
};

QTEST_GUILESS_MAIN(MoodleTests)
#include "tst_moodle.moc"
