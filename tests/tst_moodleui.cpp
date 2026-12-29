#include "assignmentmanager.h"
#include "moodleclient.h"
#include "moodlecredentials.h"
#include <QGuiApplication>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QtQml>

QByteArray MoodleCredentials::read() { return {}; }
bool MoodleCredentials::write(const QByteArray &) { return true; }
bool MoodleCredentials::clear() { return true; }
static QString dataPath;

class UiModel : public AssignmentManager
{
    Q_OBJECT
public:
    explicit UiModel(QObject *parent = nullptr) : AssignmentManager(parent, dataPath) {}
};

class UiClient : public MoodleClient
{
    Q_OBJECT
public:
    explicit UiClient(QObject *parent = nullptr) : MoodleClient(parent) {}
protected:
    bool openAuthorizationUrl(const QUrl &) override { return false; }
};

class MoodleUiTests : public QObject
{
    Q_OBJECT
private slots:
    void settingsAndModelWiring()
    {
        QTemporaryDir directory(QDir::current().filePath("moodle-ui-XXXXXX"));
        QVERIFY(directory.isValid());
        dataPath = directory.filePath("assignments.json");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
        const QString source = QStringLiteral(MOODLE_SOURCE_DIR);
        qmlRegisterType<UiModel>("AssignmentManager", 1, 0, "AssignmentManager");
        qmlRegisterType<UiClient>("AssignmentManager", 1, 0, "MoodleClient");
        qmlRegisterSingletonType(QUrl::fromLocalFile(source + "/Constants.qml"),
                                 "AssignmentManager", 1, 0, "Constants");
        QQmlApplicationEngine engine;
        engine.load(QUrl::fromLocalFile(source + "/Main.qml"));
        QVERIFY2(!engine.rootObjects().isEmpty(), "The main QML window must load.");
        QObject *window = engine.rootObjects().first();
        auto *model = window->findChild<UiModel *>();
        auto *client = window->findChild<UiClient *>();
        QVERIFY(model);
        QVERIFY(client);
        auto *url = window->findChild<QObject *>("moodleUrlField");
        QVERIFY(url);
        QCOMPARE(url->property("text").toString(), client->apiBaseUrl());
        QVERIFY(window->findChild<QObject *>("moodleConnectButton"));
        QVERIFY(window->findChild<QObject *>("moodleSyncButton"));
        QVERIFY(window->findChild<QObject *>("moodleDisconnectButton"));
        const QJsonArray assignments{QJsonObject{{"id", "moodle_assign_1"}, {"title", "From Moodle"},
            {"description", ""}, {"course", "Signal"}, {"deadline", "2027-01-01T12:00:00Z"},
            {"updatedAt", 1}}};
        // Exercise QJsonArray conversion across the actual QML signal/slot handlers.
        emit client->assignmentsReceived(assignments, "test-scope");
        QCOMPARE(model->rowCount(), 1);
        emit client->sessionCleared("test-scope");
        QCOMPARE(model->rowCount(), 0);
        // The button is really wired; the test client prevents any browser launch.
        auto *button = window->findChild<QObject *>("moodleConnectButton");
        QVERIFY(QMetaObject::invokeMethod(button, "clicked", Qt::DirectConnection));
        QVERIFY(!client->lastError().isEmpty());
        QCoreApplication::processEvents();
    }
};

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    QGuiApplication app(argc, argv);
    app.setOrganizationName("MashghBanTests");
    app.setApplicationName("MoodleUiTests");
    MoodleUiTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "tst_moodleui.moc"
