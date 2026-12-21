# Spotify and YouTube Music in Aoide

Feasibility review · 21 December 2026 · [Aoide 1.4.2](../VERSION)

**Prototype a desktop remote first.** A listener would start music in Spotify
or YouTube Music, select the running player in Aoide and use Aoide's transport
buttons. The service would keep its own queue and audio output. Aoide could
stay account-free. Linux and Windows expose controls for participating players.

Neither service documents a public way to feed its subscription audio into
Aoide's existing audio engine. A single queue combining both services also
conflicts with [Spotify's developer policy](https://developer.spotify.com/policy).
This review covers the public interfaces and Aoide's source. No live accounts
or desktop sessions were tested.

## What a desktop remote could do

| Platform | Feasibility and first check |
| --- | --- |
| Linux | [MPRIS](https://specifications.freedesktop.org/mpris/latest/Player_Interface.html) exposes track details, transport commands and flags such as `CanGoNext`. [Aoide already links Qt D-Bus when available](../CMakeLists.txt). Test outside Flatpak first, then check the [D-Bus permissions](https://docs.flatpak.org/en/latest/sandbox-permissions.html) needed to reach other players in both packages. |
| Windows | [Enumerate sessions](https://learn.microsoft.com/en-us/uwp/api/windows.media.control.globalsystemmediatransportcontrolssessionmanager) and [request playback changes](https://learn.microsoft.com/en-us/uwp/api/windows.media.control.globalsystemmediatransportcontrolssession) on the selected one. Check access to `globalMediaControl` in both the EXE and MSIX. |
| macOS | [MPRemoteCommandCenter](https://developer.apple.com/documentation/MediaPlayer/MPRemoteCommandCenter) receives commands for the app's own player. I found no equivalent public session picker. [Scripting Bridge](https://developer.apple.com/documentation/scriptingbridge/sbapplication) depends on the target app's scripting support and [Automation permission](https://support.apple.com/en-au/guide/mac-help/mchl07817563/mac). |

**First test.** Run Spotify, the [YouTube Music web app](https://support.google.com/youtubemusic/answer/9231765?co=GENIE.Platform%3DDesktop&hl=en)
and a second media tab together. Check the displayed title, play/pause, next
and previous, then switch tabs and close the chosen player. The
[browser chooses its active media session](https://www.w3.org/TR/mediasession/#routing),
so the target may only be identifiable as the browser. Label it accordingly.
Disable unavailable commands, never silently select another player on
disconnect and verify that the local playlist and resume position survive.

## Spotify

- **Public integration.** The [Web API](https://developer.spotify.com/business/documentation/web-api/reference/get-playlists-items)
  can list accessible playlist items and [start playback on a Spotify device](https://developer.spotify.com/business/documentation/web-api/reference/start-a-users-playback)
  for Premium listeners. A desktop app can use [OAuth with PKCE](https://developer.spotify.com/personal/documentation/web-api/concepts/authorization).
  [Personal access](https://developer.spotify.com/personal/documentation/web-api/concepts/access-tiers)
  covers a Premium owner and up to five invited users. Public access requires a
  registered business, verification and approval. Spotify [removed the 250,000
  monthly user threshold on 8 December](https://developer.spotify.com/blog/2026-12-08-updates-to-spotify-for-developers).
- **Policy matters even for a remote.** Spotify's [terms](https://developer.spotify.com/terms)
  count controlling a background client through its platform as streaming.
  Its [developer policy, sections II–IV](https://developer.spotify.com/policy)
  requires attribution, artwork and metadata during streaming, prohibits
  integration with another service's content and bars mixing or overlapping
  audio. Commercial streaming is also restricted. Seek Spotify's guidance on
  the whole product before planning a public Spotify API integration alongside
  YouTube Music, even in separate tabs. The [December announcement](https://developer.spotify.com/blog/2026-12-08-updates-to-spotify-for-developers)
  applies the updated rules at signup for new developers and from 7 January
  2027 for existing developers.
- **Personal experiment.** [Spotify Soloist](https://developer.spotify.com/personal/documentation/soloist)
  is an official headless player for Linux, Apple silicon Macs and x86-64 Windows.
  Each user needs their own key and [Premium for setup](https://developer.spotify.com/personal/documentation/soloist/tutorials/getting-started).
  Spotify forbids redistributing the binary. Aoide could control a separate
  installation using its [local WebSocket API](https://developer.spotify.com/personal/documentation/soloist/howtos/basic-integration).
  Keep it on loopback because it lacks authentication. Soloist handles [audio output](https://developer.spotify.com/personal/documentation/soloist/concepts/audio-output).
- **Embedded playback.** The [Web Playback SDK](https://developer.spotify.com/personal/documentation/web-playback-sdk)
  creates a Spotify Connect player in a browser. It relies on [encrypted media support](https://developer.spotify.com/personal/documentation/web-playback-sdk/reference).
  Aoide would need to validate an embedded browser across its packages.
  [Qt WebEngine ships without Widevine](https://doc.qt.io/qt-6.11/qtwebengine-features.html).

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
