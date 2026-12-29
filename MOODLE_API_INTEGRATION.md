# MashghBan ↔ IUST Moodle 4.5 (`lms.iust.ac.ir`) Integration Guide

> **Purpose:** Technical specification and complete Moodle 4.5 `local_mashghban` plugin architecture for connecting **MashghBan** (Qt 6.8 — Windows, Android, and WebAssembly) to **IUST LMS (`lms.iust.ac.ir`)** with central OAuth2 SSO (`its.iust.ac.ir`).

---

## 1. Architecture Overview & Goals

1. **Zero external database access:** All queries run strictly inside Moodle PHP via Moodle's `$DB`, `enrol_get_users_courses()`, and `get_fast_modinfo()`. No MySQL/PostgreSQL ports or credentials leave the LMS server.
2. **Zero changes needed to `its.iust.ac.ir`:** The plugin relies on Moodle's native `require_login()`, so Moodle handles the security check and `its.iust.ac.ir` OAuth2 handshake natively.
3. **Zero user passwords stored in MashghBan:** MashghBan authenticates once via browser SSO and stores only a revocable, per-user **Bearer API token** (stored SHA-256-hashed on the Moodle database).
4. **Works identically across Windows, Android, and WebAssembly (iOS Safari):** Uses a **Challenge-Poll pairing flow** instead of OS custom URL schemes (`mashghban://`) or `localhost` callback servers.

---

## 2. Authentication & Data Flow

### How `its.iust.ac.ir` SSO Connects to MashghBan

```text
[MashghBan App (Qt)]                     [User Browser]                  [Moodle Plugin: local/mashghban]
        │                                       │                                       │
        │ 1. User clicks "Login via IUST"       │                                       │
        │    Generate 256-bit secret S          │                                       │
        │    Compute C = SHA-256(S) (hex)       │                                       │
        ├── opens URL synchronously ───────────►│                                       │
        │                                       ├── GET connect.php?challenge=C ───────►│
        │                                       │                                       ├─ calls require_login()
        │                                       │◄─ Redirects to WAF + login + its.iust ┤
        │                                       │   User logs in at its.iust.ac.ir      │
        │                                       │   OAuth2 returns verified $USER       │
        │ 2. Poll every ~2s:                    │◄─ Back on connect.php ($USER known) ──┤
        │    POST poll.php { "secret": S }      │   User clicks "Connect MashghBan"     │
        ├───────────────────────────────────────┼──────────────────────────────────────►│
        │    (returns "pending" until approved) │                                       ├─ creates apiToken T
        │                                       │                                       ├─ stores SHA256(T) in tokens table
        │                                       │                                       └─ stores C -> T (3m TTL) in claims
        │ 3. Next poll tick with { secret: S }  │                                       │
        ├───────────────────────────────────────┼──────────────────────────────────────►│
        │◄── { status:"authorized", token: T,   │                                       ├─ verifies SHA256(S) == C
        │      fullName: "Ali Rezaei" }         │                                       └─ deletes temporary claim row
        │                                       │
        │ 4. On every future app startup:       │
        │    GET assignments.php                │
        │    Header: Authorization: Bearer T    │
        ├───────────────────────────────────────┼──────────────────────────────────────►│
        │◄── { fullName, assignments: [...] } ──┼───────────────────────────────────────┘
```

### Why This Design Works & Stays Secure

- **Where `its.iust.ac.ir` is invoked:** Never by Qt directly. Opening `connect.php?challenge=C` triggers Moodle's built-in `require_login()`, which passes the user through the LMS security check, redirects to `lms.iust.ac.ir/login/index.php` → `its.iust.ac.ir`, verifies identity via OAuth2, populates `$USER`, and brings the user right back to `connect.php`.
- **Why `C = SHA-256(S)` prevents token hijacking:** Anyone seeing `C` in browser history or server access logs cannot invert SHA-256 to find `S`. Only the MashghBan instance holding `S` in memory can claim the token from `poll.php`.
- **Why URL opening happens synchronously on click:** iOS Safari blocks popups opened from inside async network callbacks (`fetch`/`QNetworkReply`). Generating `S` locally and computing `C` immediately on button click allows WebAssembly to open `connect.php?challenge=C` inside the user gesture without popup blocking.
- **Why Bearer header instead of `?authorization_key=...`:** Sending the token in `Authorization: Bearer <token>` over HTTPS prevents the token from appearing in web server URL logs, proxy logs, or browser history.

---

## 3. Moodle 4.5 Plugin Implementation (`local/mashghban`)

Place this folder at: `moodle/local/mashghban/`

```text
moodle/local/mashghban/
├── version.php
├── lang/
│   └── en/
│       └── local_mashghban.php
├── db/
│   └── install.xml
├── cors.php
├── connect.php
├── poll.php
├── assignments.php
└── revoke.php              (optional, for client logout)
```

### 3.1 `version.php`

```php
<?php
defined('MOODLE_INTERNAL') || die();

$plugin->component = 'local_mashghban';
$plugin->version   = 2026120100;
$plugin->requires  = 2024100700; // Moodle 4.5 minimum
$plugin->maturity  = MATURITY_STABLE;
$plugin->release   = '1.0.0';
```

### 3.2 `lang/en/local_mashghban.php`

```php
<?php
defined('MOODLE_INTERNAL') || die();

$string['pluginname'] = 'MashghBan Sync';
```

### 3.3 `db/install.xml`

Creates two tables automatically via Moodle XMLDB when the admin runs **Site administration → Notifications**:
1. `mdl_local_mashghban_tokens`: permanent revocable tokens (`tokenhash = SHA-256(apiToken)` mapped to `userid`).
2. `mdl_local_mashghban_claims`: temporary 3-minute login handoff storage mapped by `challenge`.

```xml
<?xml version="1.0" encoding="UTF-8" ?>
<XMLDB PATH="local/mashghban/db" VERSION="20261201" COMMENT="Tables for MashghBan Sync"
    xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance"
    xsi:noNamespaceSchemaLocation="../../../lib/xmldb/xmldb.xsd">
  <TABLES>
    <TABLE NAME="local_mashghban_tokens" COMMENT="Long-lived app API tokens per user">
      <FIELDS>
        <FIELD NAME="id" TYPE="int" LENGTH="10" NOTNULL="true" SEQUENCE="true"/>
        <FIELD NAME="userid" TYPE="int" LENGTH="10" NOTNULL="true" SEQUENCE="false"/>
        <FIELD NAME="tokenhash" TYPE="char" LENGTH="64" NOTNULL="true" SEQUENCE="false"/>
        <FIELD NAME="timecreated" TYPE="int" LENGTH="10" NOTNULL="true" DEFAULT="0" SEQUENCE="false"/>
        <FIELD NAME="lastused" TYPE="int" LENGTH="10" NOTNULL="true" DEFAULT="0" SEQUENCE="false"/>
        <FIELD NAME="revoked" TYPE="int" LENGTH="1" NOTNULL="true" DEFAULT="0" SEQUENCE="false"/>
      </FIELDS>
      <KEYS>
        <KEY NAME="primary" TYPE="primary" FIELDS="id"/>
      </KEYS>
      <INDEXES>
        <INDEX NAME="tokenhash_idx" UNIQUE="true" FIELDS="tokenhash"/>
        <INDEX NAME="userid_idx" UNIQUE="false" FIELDS="userid"/>
      </INDEXES>
    </TABLE>

    <TABLE NAME="local_mashghban_claims" COMMENT="Short-lived login pairing handoff claims">
      <FIELDS>
        <FIELD NAME="id" TYPE="int" LENGTH="10" NOTNULL="true" SEQUENCE="true"/>
        <FIELD NAME="challenge" TYPE="char" LENGTH="64" NOTNULL="true" SEQUENCE="false"/>
        <FIELD NAME="userid" TYPE="int" LENGTH="10" NOTNULL="true" SEQUENCE="false"/>
        <FIELD NAME="token" TYPE="char" LENGTH="128" NOTNULL="true" SEQUENCE="false"/>
        <FIELD NAME="expiresat" TYPE="int" LENGTH="10" NOTNULL="true" DEFAULT="0" SEQUENCE="false"/>
      </FIELDS>
      <KEYS>
        <KEY NAME="primary" TYPE="primary" FIELDS="id"/>
      </KEYS>
      <INDEXES>
        <INDEX NAME="challenge_idx" UNIQUE="true" FIELDS="challenge"/>
      </INDEXES>
    </TABLE>
  </TABLES>
</XMLDB>
```

### 3.4 `cors.php`

Shared helper for JSON responses, Bearer header extraction, and WebAssembly CORS support:

```php
<?php
defined('MOODLE_INTERNAL') || die();

function mashghban_send_cors(): void {
    // In production, restrict this to the deployed MashghBan WebAssembly origin(s),
    // e.g. check $_SERVER['HTTP_ORIGIN'] against an allowlist.
    $allowedorigins = [
        // 'https://your-webapp-domain.example',
    ];

    $origin = $_SERVER['HTTP_ORIGIN'] ?? '';
    if (empty($allowedorigins)) {
        header('Access-Control-Allow-Origin: *');
    } else if (in_array($origin, $allowedorigins, true)) {
        header('Access-Control-Allow-Origin: ' . $origin);
        header('Vary: Origin');
    }

    header('Access-Control-Allow-Methods: GET, POST, OPTIONS');
    header('Access-Control-Allow-Headers: Content-Type, Authorization');
    header('Content-Type: application/json; charset=utf-8');

    // Browser preflight check when sending Authorization or Content-Type: application/json
    if ($_SERVER['REQUEST_METHOD'] === 'OPTIONS') {
        http_response_code(204);
        exit;
    }
}

function mashghban_json_response(array $data, int $status = 200): void {
    http_response_code($status);
    echo json_encode($data, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
    exit;
}

function mashghban_extract_bearer_token(): ?string {
    $authheader = $_SERVER['HTTP_AUTHORIZATION'] ?? $_SERVER['REDIRECT_HTTP_AUTHORIZATION'] ?? '';
    if (empty($authheader) && function_exists('getallheaders')) {
        foreach (getallheaders() as $k => $v) {
            if (strcasecmp($k, 'Authorization') === 0) {
                $authheader = $v;
                break;
            }
        }
    }

    if (preg_match('/^Bearer\s+([a-f0-9]{64})$/i', trim($authheader), $m)) {
        return strtolower($m[1]);
    }
    return null;
}
```

### 3.5 `connect.php` (Browser SSO & Confirmation)

```php
<?php
require_once(__DIR__ . '/../../config.php');

$challenge = required_param('challenge', PARAM_ALPHANUM);
if (!preg_match('/^[a-f0-9]{64}$/', $challenge)) {
    throw new moodle_exception('invalidparameter', 'debug');
}

// Automatically passes user through LMS security check and its.iust.ac.ir SSO if needed.
require_login();
if (isguestuser($USER)) {
    throw new moodle_exception('noguest');
}

$PAGE->set_url(new moodle_url('/local/mashghban/connect.php', ['challenge' => $challenge]));
$PAGE->set_context(context_system::instance());
$PAGE->set_title('Connect MashghBan');
$PAGE->set_heading('Connect MashghBan');

$confirm = optional_param('confirm', 0, PARAM_INT);
$connected = false;

if ($confirm === 1 && confirm_sesskey()) {
    // Purge expired unclaimed pairing rows
    $DB->delete_records_select('local_mashghban_claims', 'expiresat < ?', [time()]);

    // Issue random 256-bit personal API token (64 hex chars)
    $apitoken = bin2hex(random_bytes(32));

    $tokenrow = (object)[
        'userid'      => $USER->id,
        'tokenhash'   => hash('sha256', $apitoken),
        'timecreated' => time(),
        'lastused'    => time(),
        'revoked'     => 0,
    ];
    $DB->insert_record('local_mashghban_tokens', $tokenrow);

    // Save short-lived claim (3 minutes) tied to the one-way challenge hash
    $DB->delete_records('local_mashghban_claims', ['challenge' => $challenge]);
    $claimrow = (object)[
        'challenge' => $challenge,
        'userid'    => $USER->id,
        'token'     => $apitoken,
        'expiresat' => time() + 180,
    ];
    $DB->insert_record('local_mashghban_claims', $claimrow);
    $connected = true;
}

echo $OUTPUT->header();

if ($connected) {
    echo $OUTPUT->notification(
        'MashghBan is now connected to ' . s(fullname($USER)) . '. You can close this tab and return to MashghBan.',
        \core\output\notification::NOTIFY_SUCCESS
    );
} else {
    $formurl = new moodle_url('/local/mashghban/connect.php', [
        'challenge' => $challenge,
        'confirm'   => 1,
        'sesskey'   => sesskey(),
    ]);
    echo html_writer::tag('p', 'Authorize MashghBan to read your assignments as: ' . html_writer::tag('strong', s(fullname($USER))));
    echo $OUTPUT->single_button($formurl, 'Connect MashghBan', 'post');
}

echo $OUTPUT->footer();
```

### 3.6 `poll.php` (App Claims Authorized Token)

```php
<?php
define('NO_MOODLE_COOKIES', true); // Avoid creating session cookies for stateless API requests
require_once(__DIR__ . '/../../config.php');
require_once(__DIR__ . '/cors.php');

mashghban_send_cors();

$body = json_decode(file_get_contents('php://input'), true);
$secret = is_array($body) ? ($body['secret'] ?? '') : '';

if (!is_string($secret) || !preg_match('/^[a-zA-Z0-9_-]{16,128}$/', $secret)) {
    mashghban_json_response(['error' => 'Invalid secret'], 400);
}

$challenge = hash('sha256', $secret);
$claim = $DB->get_record('local_mashghban_claims', ['challenge' => $challenge]);

if (!$claim || $claim->expiresat < time()) {
    if ($claim) {
        $DB->delete_records('local_mashghban_claims', ['id' => $claim->id]);
    }
    mashghban_json_response(['status' => 'pending']);
}

// One-time claim: remove immediately before returning token
$DB->delete_records('local_mashghban_claims', ['id' => $claim->id]);

$user = $DB->get_record('user', ['id' => $claim->userid, 'deleted' => 0, 'suspended' => 0]);
if (!$user) {
    mashghban_json_response(['error' => 'User unavailable'], 403);
}

mashghban_json_response([
    'status'   => 'authorized',
    'token'    => $claim->token,
    'fullName' => fullname($user),
]);
```

### 3.7 `assignments.php` (Startup Assignments Fetch)

```php
<?php
define('NO_MOODLE_COOKIES', true);
require_once(__DIR__ . '/../../config.php');
require_once(__DIR__ . '/cors.php');

mashghban_send_cors();

$token = mashghban_extract_bearer_token();
if (!$token) {
    mashghban_json_response(['error' => 'Missing or invalid Bearer token'], 401);
}

$tokenhash = hash('sha256', $token);
$tokenrow = $DB->get_record('local_mashghban_tokens', ['tokenhash' => $tokenhash, 'revoked' => 0]);
if (!$tokenrow) {
    mashghban_json_response(['error' => 'Token invalid or revoked'], 401);
}

$user = $DB->get_record('user', ['id' => $tokenrow->userid, 'deleted' => 0, 'suspended' => 0]);
if (!$user) {
    mashghban_json_response(['error' => 'User inactive'], 401);
}

$DB->set_field('local_mashghban_tokens', 'lastused', time(), ['id' => $tokenrow->id]);

$result = [];
$courses = enrol_get_users_courses($user->id, true, 'id, fullname, shortname, visible');

foreach ($courses as $course) {
    $coursecontext = context_course::instance($course->id);
    if (!$course->visible && !has_capability('moodle/course:viewhiddencourses', $coursecontext, $user->id)) {
        continue;
    }

    $modinfo = get_fast_modinfo($course, $user->id);
    $cms = $modinfo->get_instances_of('assign');
    if (empty($cms)) {
        continue;
    }

    $usergroups = groups_get_user_groups($course->id, $user->id)[0] ?? [];

    foreach ($cms as $cm) {
        if (!$cm->uservisible) {
            continue;
        }

        $assign = $DB->get_record('assign', ['id' => $cm->instance], 'id, name, intro, duedate, timemodified');
        if (!$assign) {
            continue;
        }

        $duedate = (int)$assign->duedate;

        // Apply student-specific or group-specific deadline overrides if present
        $useroverride = $DB->get_record('assign_overrides', [
            'assignid' => $assign->id,
            'userid'   => $user->id,
        ]);
        if ($useroverride && !is_null($useroverride->duedate)) {
            $duedate = (int)$useroverride->duedate;
        } else if (!empty($usergroups)) {
            [$insql, $inparams] = $DB->get_in_or_equal($usergroups, SQL_PARAMS_NAMED);
            $inparams['assignid'] = $assign->id;
            $groupoverrides = $DB->get_records_select(
                'assign_overrides',
                "assignid = :assignid AND groupid $insql AND duedate IS NOT NULL",
                $inparams
            );
            foreach ($groupoverrides as $go) {
                $duedate = max($duedate, (int)$go->duedate);
            }
        }

        // Skip assignments without a due date (MashghBan cards require a deadline)
        if ($duedate <= 0) {
            continue;
        }

        $result[] = [
            'id'          => 'moodle_assign_' . $assign->id,
            'title'       => trim(format_string($assign->name, true, ['context' => $cm->context])),
            'description' => trim(html_to_text($assign->intro ?? '', 0, false)),
            'course'      => trim(format_string($course->fullname, true, ['context' => $coursecontext])),
            'deadline'    => date('c', $duedate), // ISO-8601 timestamp with server timezone
            'updatedAt'   => (int)$assign->timemodified,
        ];
    }
}

mashghban_json_response([
    'fullName'    => fullname($user),
    'assignments' => $result,
]);
```

### 3.8 `revoke.php` (Optional — Server-Side Logout)

Allows MashghBan to invalidate a token on logout:

```php
<?php
define('NO_MOODLE_COOKIES', true);
require_once(__DIR__ . '/../../config.php');
require_once(__DIR__ . '/cors.php');

mashghban_send_cors();

$token = mashghban_extract_bearer_token();
if ($token) {
    $DB->set_field('local_mashghban_tokens', 'revoked', 1, ['tokenhash' => hash('sha256', $token)]);
}

mashghban_json_response(['status' => 'revoked']);
```

---

## 4. API Contract Reference

| Endpoint | Method | Auth | Request | Response (`200 OK`) | Error Codes |
|---|---|---|---|---|---|
| `/local/mashghban/connect.php` | `GET` / `POST` | Moodle Browser Session (`require_login`) | Query: `?challenge=<64-hex>` | HTML confirmation page | `400` invalid challenge |
| `/local/mashghban/poll.php` | `POST` | Challenge-Secret SHA-256 | JSON: `{"secret": "<S>"}` | `{"status":"pending"}` or `{"status":"authorized","token":"...","fullName":"..."}` | `400` invalid secret, `403` user suspended/deleted |
| `/local/mashghban/assignments.php` | `GET` | Header: `Authorization: Bearer <token>` | *(none)* | `{"fullName":"...","assignments":[...]}` | `401` missing/invalid/revoked token |
| `/local/mashghban/revoke.php` | `POST` | Header: `Authorization: Bearer <token>` | *(none)* | `{"status":"revoked"}` | `200` always safe |

### Assignment Object Schema

```json
{
  "fullName": "Ali Rezaei",
  "assignments": [
    {
      "id": "moodle_assign_4512",
      "title": "HW 3 - Graphs",
      "description": "Implement Dijkstra and submit report PDF.",
      "course": "Data Structures & Algorithms",
      "deadline": "2026-12-10T23:59:00+03:30",
      "updatedAt": 1796000000
    }
  ]
}
```

> **Note on urgency:** MashghBan keeps urgency (`isUrgent`) and completion (`isCompleted`) purely client-side per student preference; the API does not need to provide an urgency field.

---

## 5. Server / Admin Deployment Checklist

Before testing with the Qt desktop, Android, and WebAssembly clients, please verify these 4 infrastructure items:

1. **Install Plugin Tables:**
   Copy files to `moodle/local/mashghban/`, log in as Moodle Admin, and open **Site administration → Notifications** → **Upgrade Moodle database now**.
2. **WAF / Security Check Exemption for API Endpoints:**
   `connect.php` runs in a real browser so it passes the interactive security check automatically. However, **`poll.php`, `assignments.php`, and `revoke.php`** are called directly by Qt's C++ HTTP client (`QNetworkAccessManager`) on Windows/Android without browser cookies. Those endpoints must be exempted from JS/CAPTCHA anti-bot challenges (keep HTTPS + rate-limiting enabled).
3. **Ensure `Authorization` Header Reaches PHP:**
   Under Apache / PHP-FPM / FastCGI, `Authorization` headers are sometimes stripped before reaching `$_SERVER`. Enable `CGIPassAuth On` (or an equivalent FastCGI/Nginx header pass-through) if `assignments.php` returns `401 Missing or invalid Bearer token`.
4. **Restrict CORS Origin in Production:**
   Once MashghBan's WebAssembly hosting origin is finalized, add that exact origin to `$allowedorigins` inside `cors.php`.

---

## 6. MashghBan Client Behavior (Qt / C++ / QML)

Once connected, the client performs the following logic:

1. **Settings Profile Card (`SettingsPage.ui.qml`):**
   - Replaces the default `"Academic Scholar"` title with `fullName` returned by the plugin.
   - Displays a **Login via IUST** button directly below the profile card (switching to **Sync Now** + **Log Out** once authenticated).
2. **Startup Sync & Deduplication (`AssignmentManager` C++):**
   - On startup, if a saved token exists, sends `GET <apiBaseUrl>/assignments.php` with `Authorization: Bearer <token>`.
   - Matches each remote item against stored assignments using `externalId` (e.g. `"moodle_assign_4512"`; user-created cards via `+` have empty `externalId` and remain untouched):
     - **New (`externalId` not found):** Inserts a new card (`isUrgent: false`, `isCompleted: false`) and schedules reminders.
     - **Unchanged (all synced fields match):** Ignores without touching the card.
     - **Updated (title, course, description, or deadline changed on LMS):** Updates the card with the new LMS values while preserving local `isCompleted` / `isUrgent` state, and updates deadline notifications.
   - **Offline / `401` handling:** Network errors on startup fail silently keeping local cached cards; `401 Unauthorized` clears the stale token and prompts the user to log in again.
