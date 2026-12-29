# Moodle client integration

The app connects to the documented local_mashghban plugin. It does not use
Moodle's built-in REST service or a shared API key, and never collects a Moodle
username or password.

## Try it

1. Build and run the updated app, then open **Settings → University connection**.
2. Enter the plugin base address, including /local/mashghban, for example
   http://localhost/moodle/local/mashghban.
3. Select **Connect Moodle**. Complete Moodle login and approve **Connect
   MashghBan** in the browser. Return to the app within three minutes.
4. The app imports assignments automatically. **Sync now** fetches them again.
5. **Disconnect Moodle** clears the local session and imported cards, preserves
   manual cards, and requests server-side token revocation. If revocation cannot
   be confirmed, the Settings panel explains that local logout still succeeded.

For the supplied test data, the handoff expects seven imported assignments for
student1. Existing manual cards increase the total visible card count. To test
student2, also switch the Moodle account in the login browser: revoking the app
token does not log the browser out of Moodle.

Localhost refers to the machine running the browser/app. For joint testing,
serve the WASM build on the same PC as XAMPP, or use a reachable LAN/tunnel
address and match Moodle's wwwroot to that address. The plugin must handle
CORS/OPTIONS when the WASM app and API use different origins. HTTPS production
frontends should use an HTTPS API.

Android debug builds allow HTTP for local XAMPP/LAN testing. Release builds
require HTTPS. The default HTTP address is a development value; change it in
Settings before connecting to a production deployment. No university server
has been contacted or modified by this implementation.

## Implementation

- moodleclient.h/.cpp: configurable endpoint, synchronous browser opening,
  secure challenge generation, one-at-a-time polling every approximately two
  seconds, three-minute expiry, cancellation, Bearer requests, sync and logout.
- moodleassignment.h/.cpp: validates the complete JSON assignment batch before
  any cards change. Deadlines require their ISO-8601 timezone offset.
- assignmentmanager.h/.cpp: merges by connection scope and external ID,
  persists imported metadata, and preserves local completion/urgency flags and
  manual cards. Older assignment files remain readable. Cached writes are atomic.
- moodlecredentials.h/.cpp: Windows DPAPI storage; Android Keystore-backed
  encrypted preferences through MoodleSessionStore.java; browser sessionStorage.
- Main.qml, MainScreen.ui.qml, SettingsPage.ui.qml: profile, URL field,
  Connect/Cancel/Sync/Disconnect controls, progress, last-sync time and errors.

The token is sent only as an Authorization: Bearer header to assignments.php
and revoke.php. The pairing secret is sent only in the JSON body to poll.php.
Neither is logged or written to assignments.json. API redirects are rejected
so credentials are not forwarded to a different server. All outstanding
authentication/sync replies are invalidated when their session is cancelled.

The application restores the saved session and cached cards before background
sync. Background network errors leave cached cards available without a popup.
Manual failures appear in Settings. HTTP 401 clears the session and imported
cards and asks the user to reconnect.

On WASM, reloading the same tab restores its token. Closing the tab ends that
browser session; a new tab requires reconnecting. This deliberately avoids a
long-lived bearer token in localStorage. Browser-side storage remains accessible
to scripts from the app's origin.

## Current API limitations

The handoff returns fullName but no stable user ID. Every new authorization
therefore gets a fresh locally generated connection scope. State survives app
restarts while the same session is restored, but disconnecting/reconnecting
starts fresh imported cards. Returning a stable user ID would allow a future
per-account archive across separate logins.

The API has no deletion/tombstone contract. A remote assignment absent from a
later response is retained locally. Deleting an imported card inside the app
does not delete it in Moodle; a later sync imports it again. Completion and
urgency are local app flags and are never uploaded as Moodle submissions.

## Tests

Configure tests/ as a separate CMake project with a desktop Qt 6.8 kit, build,
then run CTest or the test executables:

    cmake -S tests -B build-tests -DCMAKE_PREFIX_PATH=<desktop-Qt-path>
    cmake --build build-tests
    ctest --test-dir build-tests --output-on-failure

The tst_moodle executable uses a loopback fake server implementing the handoff
contract. It covers challenge matching, pending/authorized responses, Bearer
headers, deduplication, local state, legacy storage, timezone conversion,
malformed responses, cancellation, offline sync, 401, revocation, and redirect
rejection. The tst_moodleui executable loads the real QML offscreen and checks
controls and JSON signal wiring. Both tests isolate data/credentials from the
user's application state.

Live verification against the friend's installed plugin, a physical Android
device, and supported browsers is still needed. Compilation and mock-server
tests do not establish that a particular server is reachable or configured.
