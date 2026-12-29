#include "moodleclient.h"
#include "moodleassignment.h"
#include "moodlecredentials.h"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSettings>
#include <QUrlQuery>
#include <QUuid>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace {
constexpr int PairingTimeoutMs = 180000;
constexpr int PollIntervalMs = 2000;

QString normalizedBaseUrl(const QString &value)
{
    QUrl url(value.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https")
        || url.host().isEmpty() || !url.userInfo().isEmpty()
        || url.hasQuery() || url.hasFragment())
        return {};
    QString result = url.adjusted(QUrl::NormalizePathSegments).toString(QUrl::FullyEncoded);
    while (result.endsWith('/'))
        result.chop(1);
    return result;
}

bool validToken(const QByteArray &token)
{
    static const QRegularExpression pattern(QStringLiteral("^[a-f0-9]{64}$"));
    return pattern.match(QString::fromLatin1(token)).hasMatch();
}

QString savedBaseUrl()
{
#ifdef __EMSCRIPTEN__
    const int length = EM_ASM_INT({
        try { return new TextEncoder().encode(localStorage.getItem('mashghban_moodle_url') || String()).length; }
        catch (e) { return 0; }
    });
    if (length <= 0 || length > 65536)
        return {};
    QByteArray value(length, char(0));
    const bool copied = EM_ASM_INT({
        try {
            const bytes = new TextEncoder().encode(localStorage.getItem('mashghban_moodle_url') || String());
            if (bytes.length !== $1) return 0;
            HEAPU8.set(bytes, $0);
            return 1;
        } catch (e) { return 0; }
    }, value.data(), length);
    return copied ? QString::fromUtf8(value) : QString();
#else
    return QSettings().value(QStringLiteral("moodle/apiBaseUrl")).toString();
#endif
}

void storeBaseUrl(const QString &url)
{
#ifdef __EMSCRIPTEN__
    const QByteArray bytes = url.toUtf8();
    EM_ASM({
        try { localStorage.setItem('mashghban_moodle_url', UTF8ToString($0)); }
        catch (e) {}
    }, bytes.constData());
#else
    QSettings().setValue(QStringLiteral("moodle/apiBaseUrl"), url);
#endif
}

QByteArray generateSecret()
{
#ifdef __EMSCRIPTEN__
    QByteArray bytes(32, '\0');
    const bool ok = EM_ASM_INT({
        try {
            const bytes = new Uint8Array(32);
            globalThis.crypto.getRandomValues(bytes);
            HEAPU8.set(bytes, $0);
            return 1;
        } catch (e) { return 0; }
    }, bytes.data());
    return ok ? bytes.toHex() : QByteArray();
#else
    quint32 words[8];
    QRandomGenerator::system()->fillRange(words);
    return QByteArray(reinterpret_cast<const char *>(words), sizeof(words)).toHex();
#endif
}
}

MoodleClient::MoodleClient(QObject *parent)
    : QObject(parent), m_network(this)
{
    const QString saved = normalizedBaseUrl(savedBaseUrl());
    if (!saved.isEmpty())
        m_apiBaseUrl = saved;
    m_pollTimer.setSingleShot(true);
    m_pairingTimeout.setSingleShot(true);
    connect(&m_pollTimer, &QTimer::timeout, this, &MoodleClient::pollAuthorization);
    connect(&m_pairingTimeout, &QTimer::timeout, this, [this] {
        if (!m_pairing)
            return;
        cancelConnection();
        fail(tr("Moodle authorization timed out. Please connect again."));
    });
    if (auto *application = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        connect(application, &QGuiApplication::applicationStateChanged, this,
                [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive && m_pairing)
                pollAuthorization();
        });
    }
}

void MoodleClient::setApiBaseUrl(const QString &value)
{
    if (connected() || m_pairing)
        return;
    const QString url = normalizedBaseUrl(value);
    if (url.isEmpty()) {
        fail(tr("Enter the plugin's HTTP or HTTPS address, without credentials or query parameters."));
        return;
    }
    m_apiBaseUrl = url;
    storeBaseUrl(url);
    m_lastError.clear();
    emit stateChanged();
}

QNetworkRequest MoodleClient::request(const QString &endpoint, const QByteArray &token) const
{
    QNetworkRequest result(QUrl(m_apiBaseUrl + '/' + endpoint));
    result.setRawHeader("Accept", "application/json");
    result.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    result.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    result.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    // Never follow a redirect carrying a token or pairing secret to another server.
    result.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    result.setTransferTimeout(15000);
    if (!token.isEmpty())
        result.setRawHeader("Authorization", "Bearer " + token);
    return result;
}

void MoodleClient::guardReply(QNetworkReply *reply)
{
    // Also works on WASM, where the browser implements the network transport.
    QTimer::singleShot(15000, reply, [reply] {
        if (!reply->isFinished())
            reply->abort();
    });
}

QString MoodleClient::responseError(QNetworkReply *reply) const
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status >= 300 && status < 400)
        return tr("Moodle redirected the API request. Check the plugin address and Moodle's wwwroot setting.");
    if (status >= 400)
        return tr("Moodle request failed (HTTP %1).").arg(status);
    if (reply->error() != QNetworkReply::NoError)
        return tr("Cannot reach Moodle. Check your connection and the plugin address.");
    if (status != 200)
        return tr("Moodle returned an unexpected HTTP response.");
    return {};
}

void MoodleClient::fail(const QString &message, bool notify)
{
    m_lastError = message;
    emit stateChanged();
    if (notify)
        emit errorOccurred(message);
}

bool MoodleClient::openAuthorizationUrl(const QUrl &url)
{
#ifdef __EMSCRIPTEN__
    const QByteArray address = url.toEncoded();
    return EM_ASM_INT({
        try {
            const tab = window.open(UTF8ToString($0), '_blank');
            if (!tab) return 0;
            tab.opener = null;
            return 1;
        } catch (e) { return 0; }
    }, address.constData());
#else
    return QDesktopServices::openUrl(url);
#endif
}

void MoodleClient::connectToMoodle()
{
    if (connected() || m_pairing)
        return;
    abortRequests();
    m_secret = generateSecret();
    if (m_secret.isEmpty()) {
        fail(tr("Secure random generation is unavailable in this environment."));
        return;
    }
    // PHP hashes this exact encoded string, not the original 32 random bytes.
    const QByteArray challenge = QCryptographicHash::hash(m_secret, QCryptographicHash::Sha256).toHex();
    QUrl url(m_apiBaseUrl + QStringLiteral("/connect.php"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("challenge"), QString::fromLatin1(challenge));
    url.setQuery(query);
    // Keep this before every asynchronous operation, inside the QML click gesture.
    if (!openAuthorizationUrl(url)) {
        m_secret.fill('\0');
        m_secret.clear();
        fail(tr("Could not open Moodle login. Allow popups and try again."));
        return;
    }
    m_pairing = true;
    m_lastError.clear();
    m_statusMessage = tr("Waiting for Moodle authorization. Return here after approving the connection.");
    m_pairingClock.start();
    m_pairingTimeout.start(PairingTimeoutMs);
    emit stateChanged();
    pollAuthorization();
}

void MoodleClient::pollAuthorization()
{
    if (!m_pairing)
        return;
    if (m_pairingClock.elapsed() >= PairingTimeoutMs) {
        cancelConnection();
        fail(tr("Moodle authorization timed out. Please connect again."));
        return;
    }
    if (m_pollReply)
        return;
    m_pollTimer.stop();
    auto req = request(QStringLiteral("poll.php"));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    const QJsonObject body{{"secret", QString::fromLatin1(m_secret)}};
    QNetworkReply *reply = m_network.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    m_pollReply = reply;
    const quint64 generation = m_generation;
    guardReply(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation] {
        reply->deleteLater();
        if (generation != m_generation || !m_pairing)
            return;
        m_pollReply.clear();
        if (m_pairingClock.elapsed() >= PairingTimeoutMs) {
            cancelConnection();
            fail(tr("Moodle authorization timed out. Please connect again."));
            return;
        }
        const QString error = responseError(reply);
        if (!error.isEmpty()) {
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status == 0 || status >= 500) {
                fail(error, false);
                m_pollTimer.start(PollIntervalMs);
            } else {
                stopPairing();
                fail(error);
            }
            return;
        }
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(reply->readAll(), &parseError);
        const QJsonObject object = document.object();
        const QString status = object.value("status").toString();
        if (parseError.error != QJsonParseError::NoError || !document.isObject()
            || (status != "pending" && status != "authorized")) {
            stopPairing();
            fail(tr("Moodle returned an invalid login response. Check the plugin address."));
            return;
        }
        m_lastError.clear();
        if (status == "pending") {
            emit stateChanged();
            m_pollTimer.start(PollIntervalMs);
            return;
        }
        const QByteArray token = object.value("token").toString().toLatin1();
        if (!validToken(token) || !object.value("fullName").isString()) {
            stopPairing();
            fail(tr("Moodle returned an invalid access token or profile."));
            return;
        }
        stopPairing();
        // The current API has no stable user ID; a fresh scope isolates every login.
        m_sourceScope = QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_token = token;
        m_fullName = object.value("fullName").toString();
        m_statusMessage = tr("Connected to Moodle.");
        saveSession();
        emit stateChanged();
        syncAssignments(false);
    });
}

void MoodleClient::stopPairing()
{
    m_pollTimer.stop();
    m_pairingTimeout.stop();
    m_pairing = false;
    m_secret.fill('\0');
    m_secret.clear();
}

void MoodleClient::abortRequests()
{
    ++m_generation;
    // A pending revocation may finish even if the user starts a new login.
    for (auto *pointer : {&m_pollReply, &m_syncReply}) {
        QPointer<QNetworkReply> reply = *pointer;
        pointer->clear();
        if (reply)
            reply->abort();
    }
    m_syncing = false;
}

void MoodleClient::cancelConnection()
{
    if (!m_pairing)
        return;
    stopPairing();
    abortRequests();
    m_statusMessage = tr("Connection cancelled.");
    m_lastError.clear();
    emit stateChanged();
}

void MoodleClient::syncNow()
{
    syncAssignments(true);
}

void MoodleClient::syncAssignments(bool interactive)
{
    if (!connected() || m_syncing)
        return;
    m_syncing = true;
    m_lastError.clear();
    m_statusMessage = tr("Syncing assignments…");
    emit stateChanged();
    QNetworkReply *reply = m_network.get(request(QStringLiteral("assignments.php"), m_token));
    m_syncReply = reply;
    const quint64 generation = m_generation;
    guardReply(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation, interactive] {
        reply->deleteLater();
        if (generation != m_generation)
            return;
        m_syncReply.clear();
        m_syncing = false;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 401) {
            clearSession();
            fail(tr("Your Moodle connection has expired or was revoked. Please connect again."));
            return;
        }
        const QString error = responseError(reply);
        if (!error.isEmpty()) {
            m_statusMessage = tr("Sync failed. Your saved assignments are still available.");
            fail(error, interactive);
            return;
        }
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(reply->readAll(), &parseError);
        const QJsonObject object = document.object();
        QVector<MoodleAssignment> parsed;
        QString validationError;
        if (parseError.error != QJsonParseError::NoError || !document.isObject()
            || !object.value("fullName").isString() || !object.value("assignments").isArray()) {
            validationError = tr("Moodle returned invalid JSON or a login page. Your saved cards were kept.");
        } else {
            parseMoodleAssignments(object.value("assignments").toArray(), &parsed, &validationError);
        }
        if (!validationError.isEmpty()) {
            m_statusMessage = tr("Sync failed.");
            fail(validationError, interactive);
            return;
        }
        m_fullName = object.value("fullName").toString();
        emit assignmentsReceived(object.value("assignments").toArray(), m_sourceScope);
        m_lastSuccessfulSync = QDateTime::currentDateTimeUtc();
        m_statusMessage = tr("Synced %1 Moodle assignments.").arg(parsed.size());
        saveSession();
        emit stateChanged();
        emit syncSucceeded(parsed.size());
    });
}

bool MoodleClient::saveSession()
{
    const QJsonObject session{
        {"apiBaseUrl", m_apiBaseUrl}, {"token", QString::fromLatin1(m_token)},
        {"fullName", m_fullName}, {"sourceScope", m_sourceScope},
        {"lastSuccessfulSync", m_lastSuccessfulSync.toString(Qt::ISODate)}
    };
    if (MoodleCredentials::write(QJsonDocument(session).toJson(QJsonDocument::Compact)))
        return true;
    fail(tr("Connected, but the session could not be saved. You may need to reconnect next time."));
    return false;
}

void MoodleClient::restoreSession()
{
    if (m_restored || connected() || m_pairing)
        return;
    m_restored = true;
    const QByteArray saved = MoodleCredentials::read();
    const QJsonDocument document = QJsonDocument::fromJson(saved);
    const QJsonObject object = document.object();
    const QString url = normalizedBaseUrl(object.value("apiBaseUrl").toString());
    const QByteArray token = object.value("token").toString().toLatin1();
    const QString scope = object.value("sourceScope").toString();
    if (!document.isObject() || url.isEmpty() || !validToken(token)
        || QUuid(scope).isNull() || !object.value("fullName").isString()) {
        // A new browser tab has no session token: don't display another login's cache.
        MoodleCredentials::clear();
        emit sessionCleared(QString());
        return;
    }
    m_apiBaseUrl = url;
    m_token = token;
    m_fullName = object.value("fullName").toString();
    m_sourceScope = scope;
    m_lastSuccessfulSync = QDateTime::fromString(object.value("lastSuccessfulSync").toString(), Qt::ISODate);
    m_statusMessage = tr("Restored Moodle connection.");
    emit stateChanged();
    // Let QML finish constructing and attaching the assignment model first.
    QTimer::singleShot(0, this, [this] { syncAssignments(false); });
}

void MoodleClient::clearSession()
{
    stopPairing();
    abortRequests();
    const QString oldScope = m_sourceScope;
    m_token.fill('\0');
    m_token.clear();
    m_fullName.clear();
    m_sourceScope.clear();
    m_lastSuccessfulSync = {};
    m_statusMessage = tr("Disconnected from Moodle.");
    m_lastError.clear();
    const bool cleared = MoodleCredentials::clear();
    emit sessionCleared(oldScope);
    emit stateChanged();
    if (!cleared)
        fail(tr("The saved Moodle session could not be removed from this device."));
}

void MoodleClient::disconnectFromMoodle()
{
    const QByteArray token = m_token;
    clearSession();
    if (token.isEmpty())
        return;
    QNetworkReply *reply = m_network.post(request(QStringLiteral("revoke.php"), token), QByteArray());
    m_revokeReply = reply;
    const quint64 generation = m_generation;
    guardReply(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation] {
        reply->deleteLater();
        if (generation != m_generation)
            return;
        m_revokeReply.clear();
        QJsonParseError parseError;
        const auto document = QJsonDocument::fromJson(reply->readAll(), &parseError);
        if (!responseError(reply).isEmpty() || parseError.error != QJsonParseError::NoError
            || document.object().value("status").toString() != "revoked")
            fail(tr("Disconnected on this device, but server revocation could not be confirmed."));
    });
}
