#pragma once

#include "playlist.h"
#include "settings.h"
#include "track.h"

#include <QMap>
#include <QSet>
#include <QString>
#include <QVector>
#include <optional>

namespace aoide {

struct UsageCounters {
  int spins = 0;
};

struct SessionResume {
  std::optional<int> playingIndex;
  /// The path on the transport. Needed when that file is off-list, because
  /// then playingIndex is empty and relaunch used to come back silent.
  QString playingPath;
  qint64 positionMs = 0;
  bool wasPlaying = false;
};

struct PlaylistSnapshot {
  QVector<Track> tracks;
  QString sourcePath;
  bool altered = true;
};

struct SavedPlaylist {
  QString path;
  QString name;
  int trackCount = 0;
  qint64 totalDurationMs = 0;
  qint64 modifiedMs = 0;
  QSet<int> groupIds;
  QString displayName() const;
};

struct PlaylistGroup {
  int id = 0;
  QString name;
};

QVector<PlaylistGroup> defaultPlaylistGroups();

using CachedTrackMeta = TrackMetadata;

struct CollectionTrackSets {
  QMap<QString, QStringList> byEntry;
  QMap<QString, qint64> durationsMs;
  QMap<QString, CachedTrackMeta> meta;
};

struct CollectionFigures {
  int playlists = 0;
  int tracks = 0;
  qint64 totalDurationMs = 0;
};

class SupportStore {
 public:
  explicit SupportStore(QString dir);

  QString dir() const { return dir_; }

  // Writes report whether the file actually landed. A failure leaves the
  // previous contents intact rather than truncating them.
  AoideSettings readSettings(bool* restored = nullptr) const;
  bool writeSettings(const AoideSettings& s) const;

  UsageCounters readUsage() const;
  bool writeUsage(const UsageCounters& u) const;

  SessionResume readResume() const;
  bool writeResume(const SessionResume& r) const;

  std::optional<PlaylistSnapshot> readPlaylistSnapshot() const;
  bool writePlaylistSnapshot(const PlaylistSnapshot& p) const;
  bool clearPlaylistSnapshot() const;

  QString readLastPlaylistPath() const;
  bool writeLastPlaylistPath(const QString& path) const;

  QVector<SavedPlaylist> readCollectionIndex() const;
  bool writeCollectionIndex(const QVector<SavedPlaylist>& entries) const;
  QVector<PlaylistGroup> readPlaylistGroups() const;
  bool writePlaylistGroups(const QVector<PlaylistGroup>& groups) const;
  QVector<Track> readFavorites() const;
  bool writeFavorites(const QVector<Track>& tracks) const;
  CollectionTrackSets readTrackSets() const;
  bool writeTrackSets(const CollectionTrackSets& sets) const;

 private:
  QString filePath(const QString& name) const;
  QJsonObject readObject(const QString& name) const;
  bool writeObject(const QString& name, const QJsonObject& o) const;

  QString dir_;
};

/// Last write of each session state file. A failure stays until that file lands.
struct PersistHealth {
  bool settingsOk = true;
  bool resumeOk = true;
  bool usageOk = true;
  bool alteredOk = true;
  bool lastPlaylistOk = true;
  bool collectionOk = true;
  bool groupsOk = true;
  bool trackSetsOk = true;

  bool anyFailed() const {
    return !settingsOk || !resumeOk || !usageOk || !alteredOk || !lastPlaylistOk ||
           !collectionOk || !groupsOk || !trackSetsOk;
  }
};

/// The write path `persistNow` uses. Each attempted file updates only its own
/// slot, so a later success on that file is what clears the mark.
void writeSessionPersist(const SupportStore& store, PersistHealth& health,
                         const AoideSettings& settings, const SessionResume& resume,
                         const UsageCounters& usage, const QString& lastPlaylistPath,
                         const PlaylistSnapshot* altered);

QString normalizePlaylistPath(const QString& path);
QString favoritesPlaylistPath();
bool isFavoritesPlaylist(const QString& path);
bool isReservedPlaylistName(const QString& name);

inline bool samePlaylistFile(const QString& a, const QString& b) {
  if (a.isEmpty() || b.isEmpty()) return false;
  return normalizePlaylistPath(a) == normalizePlaylistPath(b);
}

}  // namespace aoide
