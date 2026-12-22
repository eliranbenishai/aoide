# Spotify and YouTube Music in Aoide

Feasibility review · Updated 22 December 2026 · [Aoide 1.4.2](../VERSION)

**For playlist browsing and full-track playback, start with a dedicated
[Spotify source](#spotify-playlists-and-streaming).** The listener would
choose music in Aoide and Spotify would stream it. If the goal is only to
operate an already playing app, a [desktop remote](#what-a-desktop-remote-could-do)
needs less integration but cannot supply the playlist browser.

Neither service documents a public way to feed its subscription audio into
Aoide's existing audio engine. A single queue combining both services also
conflicts with [Spotify's developer policy](https://developer.spotify.com/policy).
This review covers the public interfaces and Aoide's source. No live accounts
or desktop sessions were tested.

## Spotify playlists and streaming

**Proposed experience.** Choose Spotify in the playlist manager, sign in
through the system browser with [OAuth and PKCE](https://developer.spotify.com/personal/documentation/web-api/concepts/authorization),
then browse playlists on the left and their tracks on the right. Double-click
a track to start there and let Spotify advance the playlist. Start with
read-only playlist access. Keep local files available without an account.

### Reading and playing a playlist

After sign-in, page through [owned and followed playlists](https://developer.spotify.com/personal/documentation/web-api/reference/get-a-list-of-current-users-playlists).
Request [`playlist-read-private` and `playlist-read-collaborative`](https://developer.spotify.com/personal/documentation/web-api/concepts/scopes)
to include private and collaborative lists. Spotify’s [December correction](https://developer.spotify.com/personal/documentation/web-api/references/changes/december-2026)
confirms both tiers can read user-created playlists the listener can access,
including someone else’s. For inaccessible [algorithmic and editorial playlists](https://developer.spotify.com/blog/2024-11-27-changes-to-the-web-api),
offer “Open in Spotify”. [Personal](https://developer.spotify.com/personal/documentation/web-api/concepts/playlists)
returns 404 for Spotify-owned lists’ items even when details are visible.
[Business](https://developer.spotify.com/business/documentation/web-api/concepts/playlists) access depends on permission.

Page through [playlist items](https://developer.spotify.com/personal/documentation/web-api/reference/get-playlists-items).
Keep each original position across pages, disabling local files, unavailable
items and unsupported types. For a Premium listener, use
[`user-modify-playback-state`](https://developer.spotify.com/personal/documentation/web-api/reference/start-a-users-playback)
to send the playlist’s `context_uri` and zero-based `offset.position` to
`PUT /v1/me/player/play`. This distinguishes repeated songs. If the playlist’s
`snapshot_id` changes, reload and confirm the row. Playback cannot pin a
snapshot, so a concurrent edit may still move it. Show the [required metadata and
unaltered artwork](https://developer.spotify.com/policy) with Spotify’s logo
and links back to Spotify.

### Where the audio plays

| Route | What the listener needs | What to verify |
| --- | --- | --- |
| [Spotify Connect](https://developer.spotify.com/personal/documentation/web-api/reference/get-a-users-available-devices) | Premium and a controllable device, such as the Spotify app running on the same Mac | **Start here.** Let the listener choose a device. Send its ID with the playlist and position. If the device disappears or is restricted, ask them to pick another. |
| [Web Playback SDK](https://developer.spotify.com/business/documentation/web-playback-sdk) | Premium and a compatible browser player. The Spotify desktop app could stay closed. | The SDK creates a Connect device. Spotify lists supported browsers but gives no assurance for Qt WebEngine. Test actual encrypted playback and user-initiated starts in a packaged build. |
| [Spotify Soloist](https://developer.spotify.com/personal/documentation/soloist) | A separate player that runs without a window on Linux, Apple silicon Macs and x86-64 Windows. [Setup](https://developer.spotify.com/personal/documentation/soloist/concepts/authentication) requires Premium, a personal key and initial pairing. | Its [local WebSocket](https://developer.spotify.com/personal/documentation/soloist/reference/websocket-api) accepts a playlist URI in normal mode. There is no documented starting offset. Test whether Connect exposes it as a controllable device. |

Soloist is a [personal-use option](https://developer.spotify.com/blog/2026-12-08-updates-to-spotify-for-developers).
Spotify [prohibits bundling it and builds expire after 90 days](https://developer.spotify.com/personal/documentation/soloist).
Keep the [unauthenticated WebSocket](https://developer.spotify.com/personal/documentation/soloist/howtos/basic-integration)
on loopback. Soloist handles [audio output](https://developer.spotify.com/personal/documentation/soloist/concepts/audio-output).

For Connect, request `user-read-playback-state` to discover devices and
[confirm playback](https://developer.spotify.com/personal/documentation/web-api/reference/get-information-about-the-users-current-playback).
Use Spotify's reported song, position and restrictions. For the SDK, add
the [streaming scope](https://developer.spotify.com/business/documentation/web-api/concepts/scopes)
and target the device ID from its [ready event](https://developer.spotify.com/business/documentation/web-playback-sdk/reference).
The SDK can fail on encrypted media or autoplay. [Qt WebEngine ships without
Widevine](https://doc.qt.io/qt-6.11/qtwebengine-features.html) and is absent
from [Aoide's build](../CMakeLists.txt). No route here exposes decoded audio
to libmpv. In Spotify mode, replace the [spectrum](../src/chrome_bodies.cpp)
with cover art, disable local EQ, mono and output controls, and exclude
Spotify tracks from local spin counts and M3U saves.

**First test.** On a Mac with Spotify Premium, choose a private playlist
containing a repeated song. Start the second occurrence, check that Next
continues from the right place with shuffle off, then disconnect and resume
the original local file. If closing the Spotify app is essential, test the
SDK first. Test on a clean machine to find out which browser or DRM components
the listener would have to install.

### Public release considerations

[Personal access](https://developer.spotify.com/personal/documentation/web-api/concepts/access-tiers)
covers a Premium owner and up to five invited users. Public access requires a
registered business, verification and approval. Spotify [removed the 250,000
monthly user threshold on 8 December](https://developer.spotify.com/blog/2026-12-08-updates-to-spotify-for-developers).

**Policy matters even for a remote.** Spotify's [terms](https://developer.spotify.com/terms)
count controlling a background client through its platform as streaming.
Its [developer policy, sections II–IV](https://developer.spotify.com/policy)
requires attribution, artwork and metadata during streaming, prohibits
integration with another service's content and bars mixing or overlapping
audio. Commercial streaming is also restricted. Seek Spotify's guidance on
the whole product before planning a public Spotify API integration alongside
YouTube Music, even in separate tabs. The [December announcement](https://developer.spotify.com/blog/2026-12-08-updates-to-spotify-for-developers)
applies the updated rules at signup for new developers and from 7 January
2027 for existing developers.

Keep Spotify playback separate from the local queue. The [policy](https://developer.spotify.com/policy)
also restricts playback analysis and requires prior written permission to
replicate Spotify's core experience. Confirm the proposed playlist view
and independent local mode with Spotify before release. Plan for
[branding and artwork rules](https://developer.spotify.com/personal/documentation/design),
the [user agreement and privacy notice](https://developer.spotify.com/terms),
and disconnect with deletion of Spotify personal data within five days.

## What a desktop remote could do

| Platform | Feasibility and first check |
| --- | --- |
| Linux | [MPRIS](https://specifications.freedesktop.org/mpris/latest/Player_Interface.html) exposes track details, transport commands and flags such as `CanGoNext`. [Aoide already links Qt D-Bus when available](../CMakeLists.txt). Test outside Flatpak first, then check the [D-Bus permissions](https://docs.flatpak.org/en/latest/sandbox-permissions.html) needed to reach other players in both packages. |
| Windows | [Enumerate sessions](https://learn.microsoft.com/en-us/uwp/api/windows.media.control.globalsystemmediatransportcontrolssessionmanager) and [request playback changes](https://learn.microsoft.com/en-us/uwp/api/windows.media.control.globalsystemmediatransportcontrolssession) on the selected one. Check access to `globalMediaControl` in both the EXE and MSIX. |
| macOS | [Control a running Spotify instance](#macos-remote-control) through Apple events after consent. Offer an external link for browser playback. A separate third-party YouTube Music player exposes a companion API. |

**First test on Linux and Windows.** Run Spotify, the [YouTube Music web app](https://support.google.com/youtubemusic/answer/9231765?co=GENIE.Platform%3DDesktop&hl=en)
and a second media tab together. Check the displayed title, play/pause, next
and previous, then switch tabs and close the chosen player. The
[browser chooses its active media session](https://www.w3.org/TR/mediasession/#routing),
so the target may only be identifiable as the browser. Label it accordingly.
Disable unavailable commands, never silently select another player on
disconnect and verify that the local playlist and resume position survive.

## YouTube Music

I found no public YouTube Music playback or remote-control API in
[Google's developer catalog](https://developers.google.com/youtube).
[User playlists appear in both YouTube and YouTube Music](https://support.google.com/youtubemusic/answer/7205933?hl=en).
The YouTube Data API can list [playlists](https://developers.google.com/youtube/data/reference/rest/v3/playlists/list)
and [items](https://developers.google.com/youtube/data/reference/rest/v3/playlistItems/list)
for supported lists. Private lists require OAuth. This gives partial access to
playlist metadata without guaranteeing access to the full Music library.

The [IFrame API](https://developers.google.com/youtube/iframe_api_reference)
could power a visible YouTube video panel. [Player requirements](https://developers.google.com/youtube/terms/required-minimum-functionality)
include an unobscured viewport of at least 200 × 200 pixels and client
identification. [YouTube's policies](https://developers.google.com/youtube/terms/developer-policies)
prohibit hidden background players, separating or modifying audio, blocking
ads, using undocumented APIs without permission and embedding API credentials
in open-source projects. An audio extractor would be unsuitable for release.

## How external playback would affect Aoide

The [v1 spec](aoide-v1-spec.md#non-goals-v1) leaves streaming on the roadmap.
The [README](../README.md#your-music-stays-yours) promises account-free local
playback and privacy. Any action that sends a song title or artist to a service
should be explicit. The simplest cross-platform option is to open a listener's
[Spotify](https://support.spotify.com/us/article/share-from-spotify/) or
[YouTube Music](https://support.google.com/youtubemusic/answer/9198182?hl=en)
share link using the same [desktop action](../src/session.cpp) as Aoide's website.

For a remote, route the [buttons](../src/chrome_command.cpp) and
[keyboard shortcuts](../src/main.cpp) through the same choice of player in
[`AoideSession`](../src/session.cpp). Test both paths. Pressing Space
currently goes straight to the local player through `togglePlayPause()`.

Aoide identifies a [track](../src/track.h) by file path.
[File intake](../src/files.cpp) checks for files on disk, the
[M3U reader](../src/m3u.cpp) resolves paths against the playlist folder, and
[Favorites](../src/collection.cpp) and [session resume](../src/persist.cpp)
store paths. Putting a service URL in a playlist would send it through those
file checks. Keep service IDs and remote playback state separate from local
playlists, resume and local spin counts.

The [playback controller](../src/playback.cpp) sends commands to a
[player engine](../src/player_engine.h). [libmpv](../src/mpv_engine.cpp)
applies EQ, preamp, mono and output-device settings. The
[spectrum analyzer](../src/pcm_decoder.cpp) decodes the track a second time
to a temporary WAV. When another player owns the audio, Aoide should disable
those features for that source and offer only the controls the player supports.

One packaging constraint applies to direct API calls. The
[local Flatpak](../packaging/flatpak/com.proximamagnifica.aoide.yml) grants
network access, while the [Flathub manifest](../packaging/flatpak/flathub/com.proximamagnifica.aoide.yml)
omits it.

## An offline option for playlists

Match a listener-provided export against files in folders they choose.
[Spotify's account export](https://support.spotify.com/us/article/understanding-your-data/)
includes playlist JSON with song, artist and album names. [Google's export
schema](https://developers.google.com/data-portability/schema-reference/youtube)
describes a YouTube Music library CSV with those fields and video IDs.
Verify sample exports before promising playlist order or coverage, especially
for Google where library songs and playlists are separate exports. Show
ambiguous and missing matches for review and write only confirmed local paths
to M3U8. This would preserve Aoide's full audio features for files the
listener already owns.

## macOS remote control

**Use a separate connection for each supported player.** I found no public
macOS API that lets Aoide choose another app in Control Center and operate it.
[MPRemoteCommandCenter](https://developer.apple.com/documentation/MediaPlayer/MPRemoteCommandCenter)
receives commands for an app's own player. The macOS 27 [MediaSession](https://developer.apple.com/documentation/nowplaying/mediasession)
publishes that app's playback. [RemoteMediaSession](https://developer.apple.com/documentation/nowplaying/remotemediasession)
represents playback on external devices. The macOS 27.2 SDK marks that class
unavailable on macOS in `NowPlaying.framework`'s public Swift interface.
Avoid private frameworks and simulated media keys. A system-wide media key
could interrupt an unrelated tab.

### Spotify desktop

[Spotify Engineering](https://engineering.atspotify.com/2022/04/spotifys-player-api)
describes the Mac app's public scripting interface. I checked the signature
and read `Spotify.app/Contents/Resources/Spotify.sdef` in the
[Apple silicon distribution](https://www.spotify.com/us/download/mac/),
version 1.3.14.3042. The dictionary declares the following capabilities.
Actual responses still need testing.

| Aoide control | What Spotify exposes | Recommendation |
| --- | --- | --- |
| Play, Pause, Space, Next, Previous | Separate play and pause commands, a toggle, next and previous | Start here. Use explicit commands for the buttons and the toggle for Space. |
| Track display | Player state, track ID, name, artist and album | Display only for the selected player. Clear stale information when it exits. |
| Timeline | Writable player position and read-only duration, both documented in seconds | Compare each with Spotify's clock before enabling seek. |
| Volume, repeat and shuffle | Writable volume from 0 to 100 and two Boolean modes | Defer. The dictionary gives both availability flags the same event code, `pReE`. [Aoide has three repeat modes](../src/track.h). |
| Stop, queue browsing and device selection | No corresponding commands in this dictionary | Disable Stop and leave the queue and device picker in Spotify. [Spotify Connect](https://support.spotify.com/us/article/spotify-connect/) may direct sound to another device. |

### How Aoide would connect

Keep Apple events in a Mac-only Objective-C++ file. The [build](../CMakeLists.txt)
currently enables C and C++. Enable Objective-C++ and link AppKit and Scripting
Bridge only for the Mac target. Leave the local audio engine intact.

1. On explicit selection, find the [running application](https://developer.apple.com/documentation/appkit/nsrunningapplication)
   with bundle ID `com.spotify.client`. If absent, offer “Open Spotify” as
   a separate action. Use [Scripting Bridge with its process ID](https://developer.apple.com/documentation/scriptingbridge/sbapplication/init%28processidentifier%3A%29)
   so commands target the instance the listener selected.
2. Ask for [Automation permission](https://support.apple.com/guide/mac-help/mchl07817563/mac)
   to control Spotify. The macOS SDK's `AppleEvents.h` documents
   `AEDeterminePermissionToAutomateTarget`. Run it off the Qt UI thread
   because the consent dialog can wait indefinitely. Leave local playback
   alone on denial. If access is revoked, point the listener to System Settings
   → Privacy & Security → Automation.
3. Route transport actions in [AoideSession](../src/session.cpp) to the chosen
   player. Pause local playback on successful connection and keep its place.
   Serialize [Apple events](https://developer.apple.com/documentation/scriptingbridge/sbapplication)
   off the UI thread with a short reply timeout. Read state on connection
   and after commands. For live progress, advance the last confirmed position
   locally while playing and periodically check for changes in Spotify while
   selected. Ignore late replies from a previous connection. Keep remote
   [display values](../src/session_view.h) separate from local resume data.
4. If Spotify quits or access is revoked, show “Disconnected”. Require
   an explicit choice to reconnect or return to local files. Never redirect a
   pending command to a different player or resume music automatically.

The [hardened release build](../packaging/macos/notarize.sh) would need the
[Apple Events entitlement](https://developer.apple.com/documentation/bundleresources/entitlements/com.apple.security.automation.apple-events)
in [aoide.entitlements](../packaging/macos/aoide.entitlements) and
[NSAppleEventsUsageDescription](https://developer.apple.com/documentation/bundleresources/information-property-list/nsappleeventsusagedescription)
in [Info.plist.in](../packaging/macos/Info.plist.in). Both are absent.
The [staging script](../packaging/macos/stage_app.sh) signs ad hoc, so test
consent in a build signed with Developer ID.

Local scripting needs no Spotify Web API token. The
[terms](https://developer.spotify.com/terms) do not expressly classify Apple
events, and the [user guidelines](https://www.spotify.com/us/legal/user-guidelines/)
restrict automated information collection. Clarify periodic metadata reads and
distribution alongside a second service with Spotify before release.

### YouTube Music on Mac

**Browser or installed web app.** I checked the bundled dictionaries in
Chrome 159.0.8154.108 (`scripting.sdef`) and Safari 27.2 (`Safari.sdef`).
Both expose tab information and JavaScript execution. Neither declares
playback commands. Chrome's Stop cancels page loading. The
[Media Session API](https://www.w3.org/TR/mediasession/) lets pages register
handlers but gives Aoide no way to invoke a chosen tab's Next handler.
[Chrome](https://developer.chrome.com/docs/extensions/develop/concepts/native-messaging)
and [Safari](https://developer.apple.com/documentation/safariservices/messaging-between-the-app-and-javascript-in-a-safari-web-extension)
would require separate native messaging integrations for extensions. Prefer
opening the official web app over scripting its page, given the fragile
targeting and [YouTube's automation restrictions](https://www.youtube.com/static?template=terms).

**Optional third-party player.** [YTMDesktop v2.1.0](https://github.com/ytmdesktop/ytmdesktop/releases/tag/v2.1.0)
publishes a Darwin arm64 build. A listener already using it could enable its
[Companion Server](https://ytmdesktop.github.io/developer/companion-server/getting-started.html)
and [approve Aoide's pairing request](https://github.com/ytmdesktop/ytmdesktop/wiki/v2-%E2%80%90-Companion-Server-API-v1).
Use only the local connection, keep its revocable token in
[Keychain](https://developer.apple.com/documentation/security/keychain-services)
and read [player state](https://ytmdesktop.github.io/developer/companion-server/reference/v1/state.html)
or issue [transport commands](https://ytmdesktop.github.io/developer/companion-server/reference/v1/command.html).
This would control that specific app. Google does not document this interface
for its own web player. Verify compatibility and service terms independently.

### First prototype checks

Use [macOS 13 on Apple silicon](distribution.md) and a current macOS release.
Start with Spotify alone. Test allow, deny and revoke, switching tracks inside
Spotify, a Connect device change, and quitting Spotify with a command pending.
Keep another browser tab playing during the targeting test. Verify that only
Spotify receives commands, neither app freezes, and returning to local files
preserves the playlist, position and spin count. Test YTMDesktop separately
only if requiring another app makes sense for listeners.
