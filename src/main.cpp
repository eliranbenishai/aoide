#include "app_icon.h"
#include "chrome_bodies.h"
#include "chrome_layout.h"
#include "chrome_paint.h"
#include "host_shell_window.h"
#include "host_window.h"
#include "mockup_draw.h"
#include "native_file_dialog.h"
#include "panel_registry.h"
#include "playlist_groups_window.h"
#include "session.h"
#include "session_view.h"
#include "single_instance.h"
#include "support_dir.h"
#include "title_chrome.h"
#include "aoide_fonts.h"
#include "aoide_metrics.h"
#include "aoide_version.h"
#include "window_spec.h"

#include <QApplication>
#include <QCoreApplication>
#include <QContextMenuEvent>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileOpenEvent>
#include <QFileDialog>
#include <QGuiApplication>
#include <QImage>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QProcess>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVector>
#ifdef Q_OS_MACOS
#include <QAction>
#include <QMenu>
#include <QMenuBar>
#endif
#include <algorithm>
#include <clocale>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace {

QString dumpName(aoide::WindowId id) { return aoide::panelSpec(id).dumpName; }

int dumpChrome(const QString& dirPath) {
  QDir().mkpath(dirPath);
  aoide::loadAoideFonts();
  QImage logo = aoide::loadAoideLogo();
  const aoide::SessionView golden = aoide::goldenDemoView();

  auto shoot = [&](const aoide::WindowSpec& spec, const aoide::SessionView& view,
                   const QString& name) {
    QImage img(spec.logicalSize, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const auto title = aoide::TitleChromeLayout::forWindow(spec.id, spec.logicalSize);
    aoide::paintMockupWindow(p, spec.logicalSize, spec.id, title, &logo, view);
    p.end();
    const QRgb tl = img.pixel(0, 0);
    const QRgb tr = img.pixel(img.width() - 1, 0);
    if (qAlpha(tl) != 0 || qAlpha(tr) != 0) {
      std::fprintf(stderr, "dump-chrome: square title corners in %s (tl a=%d tr a=%d)\n",
                   qPrintable(name), qAlpha(tl), qAlpha(tr));
      return false;
    }
    return img.save(QDir(dirPath).filePath(name + QStringLiteral(".png")));
  };

  for (const aoide::WindowSpec& spec : aoide::windowSpecs()) {
    if (!shoot(spec, golden, dumpName(spec.id))) return 1;
    if (spec.id == aoide::WindowId::main) {
      // The pairing host withdraws zoom-in at the default three-panel stack.
      // The golden dump keeps the buttons live so that picture stays the
      // demo; this is the dead zoom-in face that dump has to watch.
      aoide::SessionView zoomDisabled = golden;
      zoomDisabled.zoomInEnabled = false;
      if (!shoot(spec, zoomDisabled, dumpName(spec.id) + QStringLiteral("_zoom_disabled")))
        return 1;
      // 62.5 is the one rung whose readout is five characters wide, so it is
      // the only one that can outgrow the slot the title cluster reserves.
      aoide::SessionView zoomFraction = golden;
      zoomFraction.zoomPercent = 62.5;
      if (!shoot(spec, zoomFraction, dumpName(spec.id) + QStringLiteral("_zoom_fraction")))
        return 1;
    }
    // Collapsing the collection is persisted, so a listener can spend every
    // session in it, and it lays the panel out differently. Dumping only the
    // default state left that layout with nothing watching it.
    if (spec.id == aoide::WindowId::playlist) {
      aoide::SessionView collapsed = golden;
      collapsed.collectionCollapsed = true;
      if (!shoot(spec, collapsed, dumpName(spec.id) + QStringLiteral("_collapsed"))) return 1;

      // The default well shows thirteen rows. At the size the panel clamps to it
      // shows fewer, which is what puts the track scrollbar, its thumb, and the
      // row the well's bottom edge clips under the gate. A disabled row of each
      // kind rides along: both paint faint, and neither had a picture either.
      aoide::WindowSpec smallest = spec;
      smallest.logicalSize = aoide::kPlaylistMinWithCollection;
      aoide::SessionView clamped = golden;
      clamped.collectionWidth = aoide::kPlaylistCollectionMinWidth;
      clamped.trackScroll = 2;
      clamped.tracks[3].disabled = true;
      clamped.collection[2].disabled = true;
      // A disabled track is left out of both footer readouts. The subtraction is
      // tracks[3]'s own length, so it tracks the demo list rather than a literal
      // that silently stops matching it.
      clamped.playlistTrackCount = golden.playlistTrackCount - 1;
      clamped.playlistTotalMs = golden.playlistTotalMs - 220000;
      if (!shoot(smallest, clamped, dumpName(spec.id) + QStringLiteral("_clamped"))) return 1;

      aoide::SessionView scrolled = clamped;
      while (scrolled.collection.size() < 40) {
        aoide::CollectionRowView row;
        row.name = QStringLiteral("Saved playlist %1").arg(scrolled.collection.size() + 1);
        row.count = 12;
        scrolled.collection.push_back(row);
      }
      scrolled.collectionScroll = 17;
      if (!shoot(smallest, scrolled,
                 dumpName(spec.id) + QStringLiteral("_collection_scrolled"))) return 1;

      aoide::SessionView grouped = golden;
      grouped.collection.prepend({QStringLiteral("Favorites"), 4, false, false, {}, true});
      if (grouped.collection.size() > 1) grouped.collection[1].groupIds = {1, 4, 5};
      if (grouped.collection.size() > 2) grouped.collection[2].groupIds = {0, 3};
      if (!grouped.tracks.isEmpty()) grouped.tracks[0].favorite = true;
      if (!shoot(spec, grouped, dumpName(spec.id) + QStringLiteral("_groups"))) return 1;

      // The demo list fills both wells. Ticket 15's empty-state copy lives
      // only when there are no tracks and no saved playlists, with the
      // collection column still open — a different view, not the golden
      // list with words painted over it.
      aoide::SessionView empty;
      empty.goldenDemo = true;
      empty.collectionCollapsed = false;
      if (!shoot(spec, empty, dumpName(spec.id) + QStringLiteral("_empty"))) return 1;
    }
    // Audio paints its own pane; it shares no pixel with General.
    if (spec.id == aoide::WindowId::settings) {
      aoide::SessionView audio = golden;
      audio.settingsTab = 1;
      if (!shoot(spec, audio, dumpName(spec.id) + QStringLiteral("_audio"))) return 1;
    }
    if (spec.id == aoide::WindowId::trackInfo) {
      aoide::SessionView empty = golden;
      empty.currentTrack.reset();
      if (!shoot(spec, empty, dumpName(spec.id) + QStringLiteral("_empty"))) return 1;

      aoide::SessionView longTags = golden;
      aoide::Track& track = *longTags.currentTrack;
      track.title = QStringLiteral("The Long Way Home Through the City After Midnight (Extended Mix)");
      track.artist = QStringLiteral("The Northern Lights Orchestra featuring Alexandra Nightingale");
      track.album = QStringLiteral("Letters from the Edge of the World — The Complete Recordings");
      track.albumArtist = QStringLiteral("The Northern Lights Orchestra and Friends");
      track.composer = QStringLiteral("Alexandra Nightingale / Sebastian Montgomery");
      track.genre = QStringLiteral("Electronic / Ambient / Contemporary Classical");
      track.year = 2024;
      track.discNumber = QStringLiteral("1 / 2");
      track.path = QStringLiteral("/Users/listener/Music/The Northern Lights Orchestra/Letters from the Edge of the World/01 - The Long Way Home Through the City After Midnight (Extended Mix).flac");
      longTags.formatChip = QStringLiteral("FLAC");
      if (!shoot(spec, longTags, dumpName(spec.id) + QStringLiteral("_long_tags"))) return 1;
    }
    // The Skins panel's matrix, scrollbar, footer glyphs and error line need a
    // picture of their own. The catalogue is longer than the viewport on purpose
    // — a grid that fits would leave the scrollbar unphotographed.
    if (spec.id == aoide::WindowId::skins) {
      aoide::SessionView skins = golden;
      skins.skins = {
          {QStringLiteral("builtin"), QStringLiteral("Aoide"),
           QStringLiteral("Proxima Magnifica")},
          {QStringLiteral("copper-rain"), QStringLiteral("Copper Rain"),
           QStringLiteral("Velvet Static")},
          {QStringLiteral("dusk-arcade"), QStringLiteral("Dusk Arcade"),
           QStringLiteral("Halogen Youth")},
          {QStringLiteral("fluorescent-hymn"), QStringLiteral("Fluorescent Hymn"),
           QStringLiteral("Nightbus Choir")},
          {QStringLiteral("green-screen"), QStringLiteral("Green Screen"), {}},
          {QStringLiteral("long-wave"), QStringLiteral("Long Wave"),
           QStringLiteral("Motel Tapes")},
          {QStringLiteral("night-bus"), QStringLiteral("Night Bus"),
           QStringLiteral("Moth & Marrow")},
          {QStringLiteral("parking-garage"), QStringLiteral("Parking Garage"),
           QStringLiteral("Aurora Kiosk")},
          {QStringLiteral("slow-dial"), QStringLiteral("Slow Dial"),
           QStringLiteral("The Brass Cassini")},
      };
      skins.activeSkinId = QStringLiteral("dusk-arcade");
      for (auto& entry : skins.skins) {
        entry.canRemove =
            entry.id != skins.activeSkinId && entry.id != QLatin1String("builtin");
      }
      skins.skinsScroll = 24;
      skins.skinsError =
          QStringLiteral("nightbus-choir.zip: no skin.json at the archive root, so nothing "
                         "was installed.");
      if (!shoot(spec, skins, dumpName(spec.id))) return 1;
    }
  }
  return 0;
}

int benchChrome() {
// GCC and Clang predefine __OPTIMIZE__ from -O1 up. MSVC predefines nothing
// equivalent, and without a stand-in every Windows build failed this gate while
// painting within a few ms of the Linux one. NDEBUG is that stand-in: every
// Windows build here comes from CMake, which pairs it with /O2 in Release and
// RelWithDebInfo and with /O1 in MinSizeRel, and gives Debug /Od and _DEBUG
// instead. The budgets below do not cover for this: an -O0 build measures ~38 ms
// of full paint against a 120 ms budget and passes, so the macro is the guard.
#if defined(__OPTIMIZE__) || (defined(_MSC_VER) && defined(NDEBUG))
  constexpr bool optimized = true;
#else
  constexpr bool optimized = false;
#endif
  aoide::loadAoideFonts();
  QImage logo = aoide::loadAoideLogo();
  aoide::SessionView view = aoide::goldenDemoView();
  const aoide::WindowSpec spec = aoide::windowSpecs().front();
  const auto title = aoide::TitleChromeLayout::forWindow(spec.id, spec.logicalSize);

  auto paintPass = [&](aoide::BodyPaint pass) {
    QImage img(spec.logicalSize, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    aoide::paintMockupWindow(p, spec.logicalSize, spec.id, title, &logo, view, pass);
    p.end();
  };

  paintPass(aoide::BodyPaint::full);

  QElapsedTimer timer;
  constexpr int kFull = 8;
  timer.start();
  for (int i = 0; i < kFull; ++i) paintPass(aoide::BodyPaint::full);
  const qint64 fullNs = timer.nsecsElapsed();

  timer.restart();
  paintPass(aoide::BodyPaint::chassis);
  const qint64 chassisNs = timer.nsecsElapsed();

  constexpr int kLive = 30;
  timer.restart();
  for (int i = 0; i < kLive; ++i) paintPass(aoide::BodyPaint::live);
  const qint64 liveNs = timer.nsecsElapsed();

  const double fullMs = (fullNs / 1e6) / kFull;
  const double chassisMs = chassisNs / 1e6;
  const double liveMs = (liveNs / 1e6) / kLive;
  std::fprintf(stdout,
               "chrome bench: full %.2f ms/frame, chassis %.2f ms, live %.2f ms/frame\n",
               fullMs, chassisMs, liveMs);

  auto paintSpec = [&](const aoide::WindowSpec& s) {
    QImage img(s.logicalSize, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const auto t = aoide::TitleChromeLayout::forWindow(s.id, s.logicalSize);
    aoide::paintMockupWindow(p, s.logicalSize, s.id, t, &logo, view);
    p.end();
  };

  const auto specs = aoide::windowSpecs();
  paintSpec(specs[1]);
  constexpr int kEq = 8;
  timer.restart();
  for (int i = 0; i < kEq; ++i) paintSpec(specs[1]);
  const double eqMs = (timer.nsecsElapsed() / 1e6) / kEq;

  for (const auto& s : specs) paintSpec(s);
  constexpr int kAll = 4;
  timer.restart();
  for (int i = 0; i < kAll; ++i) {
    for (const auto& s : specs) paintSpec(s);
  }
  const double allMs = (timer.nsecsElapsed() / 1e6) / kAll;

  const aoide::WindowSpec eqSpec = specs[1];
  const auto eqTitle = aoide::TitleChromeLayout::forWindow(eqSpec.id, eqSpec.logicalSize);
  auto paintEqPass = [&](aoide::BodyPaint pass) {
    QImage img(eqSpec.logicalSize, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    aoide::paintMockupWindow(p, eqSpec.logicalSize, eqSpec.id, eqTitle, &logo, view, pass);
    p.end();
  };
  paintEqPass(aoide::BodyPaint::live);
  timer.restart();
  for (int i = 0; i < kLive; ++i) paintEqPass(aoide::BodyPaint::live);
  const double eqLiveMs = (timer.nsecsElapsed() / 1e6) / kLive;
  std::fprintf(stdout,
               "chrome bench: eq %.2f ms/frame, eq-live %.2f ms/frame, all-six %.2f ms/frame\n",
               eqMs, eqLiveMs, allMs);

  // The chrome is CPU-rasterised every frame, so an unoptimised build does not
  // merely benchmark badly — it drags at a few frames per second. Catch that
  // here rather than in a listener's hands.
  if (!optimized) {
    std::fprintf(stderr,
                 "FAIL built without optimisation; chrome paint is ~25x slower. "
                 "Build with -O2 (build.sh) or a CMake Release/RelWithDebInfo type.\n");
    return 1;
  }
  constexpr double kFullBudgetMs = 120.0;
  if (fullMs > kFullBudgetMs) {
    std::fprintf(stderr, "FAIL full paint %.2f ms/frame exceeds %.0f ms budget\n", fullMs,
                 kFullBudgetMs);
    return 1;
  }
  if (liveMs > 8.0) {
    std::fprintf(stderr, "FAIL live paint %.2f ms/frame exceeds 8 ms budget\n", liveMs);
    return 1;
  }
  if (fullMs > 4.0 && liveMs * 4.0 > fullMs) {
    std::fprintf(stderr, "FAIL live is not 4x cheaper than full (%.2f vs %.2f)\n", liveMs,
                 fullMs);
    return 1;
  }
  if (eqLiveMs > 8.0) {
    std::fprintf(stderr, "FAIL eq live paint %.2f ms/frame exceeds 8 ms budget\n", eqLiveMs);
    return 1;
  }
  return 0;
}

const char* kValueFlags[] = {"--dump-chrome", "--bench-drag", "--bench-moves", "--bench-visible",
                             "--bench-tracks"};

/// What `chromeChanged` costs before a single pixel is drawn: one snapshot of
/// the whole session, rebuilt from scratch and handed to all six panels. The
/// counterpart to `HostWindow::PaintStats::chassisBuilds`, which counts what
/// the panels then throw away.
struct SnapshotMeter {
  int builds = 0;
  qint64 nanos = 0;

  void reset() { *this = {}; }
  double totalMs() const { return nanos / 1e6; }
  double eachMs() const { return builds ? totalMs() / builds : 0.0; }
};

QStringList launchFiles(const QStringList& args) {
  QStringList files;
  bool skipNext = false;
  for (int i = 1; i < args.size(); ++i) {
    if (skipNext) {
      skipNext = false;
      continue;
    }
    const QString& a = args.at(i);
    bool takesValue = false;
    for (const char* flag : kValueFlags) {
      if (a == QLatin1String(flag)) takesValue = true;
    }
    if (takesValue) {
      skipNext = true;
      continue;
    }
    if (a.startsWith(QLatin1Char('-'))) continue;
    files << a;
  }
  return files;
}

// ---------------------------------------------------------------------------
// --bench-drag: synthetic title-bar drag through the real event path.
//
// Posts press / N moves / release at the dragged panel's title bar and flushes
// the event loop after each move, so every repaint the drag causes is paid
// inside the measured interval. Reports wall time per move plus which panels
// repainted. Runs offscreen (client cost only) or on a live compositor
// (client cost plus surface commit back-pressure).
// ---------------------------------------------------------------------------

struct DragBenchOptions {
  bool on = false;
  bool resize = false;
  aoide::WindowId panel = aoide::WindowId::main;
  int moves = 60;
  bool setVisible = false;
  QSet<aoide::WindowId> visible;
};

bool panelFromName(const QString& name, aoide::WindowId* out) {
  const auto id = aoide::panelForName(name);
  if (!id) return false;
  *out = *id;
  return true;
}

QString panelName(aoide::WindowId id) { return aoide::panelSpec(id).commandNames.first(); }

DragBenchOptions parseDragBench(const QStringList& args) {
  DragBenchOptions opts;
  if (args.contains(QStringLiteral("--bench-resize"))) {
    opts.on = true;
    opts.resize = true;
    opts.panel = aoide::WindowId::playlist;
  }
  const int at = args.indexOf(QStringLiteral("--bench-drag"));
  if (at < 0 && !opts.on) return opts;
  opts.on = true;
  if (at >= 0 && at + 1 < args.size()) panelFromName(args.at(at + 1), &opts.panel);
  const int movesAt = args.indexOf(QStringLiteral("--bench-moves"));
  if (movesAt >= 0 && movesAt + 1 < args.size()) {
    const int n = args.at(movesAt + 1).toInt();
    if (n > 0) opts.moves = n;
  }
  const int visAt = args.indexOf(QStringLiteral("--bench-visible"));
  if (visAt >= 0 && visAt + 1 < args.size()) {
    opts.setVisible = true;
    for (const QString& part : args.at(visAt + 1).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
      aoide::WindowId id = aoide::WindowId::main;
      if (panelFromName(part.trimmed(), &id)) opts.visible.insert(id);
    }
  }
  return opts;
}

void pumpFor(int ms) {
  QElapsedTimer clock;
  clock.start();
  do {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
  } while (clock.elapsed() < ms);
}

int runDragBench(const DragBenchOptions& opts, aoide::AoideSession& session, HostShell& shell,
                 const std::vector<HostWindow*>& windows, SnapshotMeter& snapshots) {
  pumpFor(700);  // let the host map and the first full paints settle

  if (opts.setVisible) {
    for (HostWindow* w : windows) {
      if (w->id() == aoide::WindowId::main) continue;
      session.setWindowVisible(w->id(), opts.visible.contains(w->id()));
    }
    pumpFor(400);
  }

  HostWindow* target = nullptr;
  for (HostWindow* w : windows) {
    if (w->id() == opts.panel) target = w;
  }
  if (!target || !target->isVisible()) {
    std::fprintf(stderr, "bench-drag: panel %s is not visible\n", qPrintable(panelName(opts.panel)));
    return 1;
  }

  QStringList shown;
  for (HostWindow* w : windows) {
    if (w->isVisible()) shown << panelName(w->id());
  }
  const char* tag = opts.resize ? "resize" : "drag";
  std::fprintf(stdout,
               "%s bench: platform=%s panel=%s visible=%s moves=%d zoom=%s%% host=%dx%d dpr=%.2f\n",
               tag, qPrintable(QGuiApplication::platformName()),
               qPrintable(panelName(opts.panel)), qPrintable(shown.join(QLatin1Char('+'))),
               opts.moves, qPrintable(aoide::zoomLabel(session.zoomPercent())), shell.width(),
               shell.height(), shell.devicePixelRatioF());

  // Title-bar drag zone is left of the button cluster, inside kTitleBar; the
  // playlist resize grip is the bottom-right 18 logical px.
  const QPointF grab = opts.resize
                           ? QPointF(target->width() - 5, target->height() - 5)
                           : QPointF(target->width() * 0.35, target->height() * 0.02 + 4);
  auto sendMouse = [&](QEvent::Type type, QPointF local, Qt::MouseButton button,
                       Qt::MouseButtons buttons) {
    QMouseEvent ev(type, local, target->mapToGlobal(local.toPoint()), button, buttons,
                   Qt::NoModifier);
    QCoreApplication::sendEvent(target, &ev);
  };

  sendMouse(QEvent::MouseButtonPress, grab, Qt::LeftButton, Qt::LeftButton);
  pumpFor(50);

  // Warm-up moves: first paints build the chassis, which must not recur below.
  for (int i = 0; i < 3; ++i) {
    sendMouse(QEvent::MouseMove, grab + QPointF(i + 1, 0), Qt::NoButton, Qt::LeftButton);
    QCoreApplication::processEvents(QEventLoop::AllEvents);
  }
  for (HostWindow* w : windows) w->resetPaintStats();
  snapshots.reset();

  QVector<qint64> perMove;
  perMove.reserve(opts.moves);
  QElapsedTimer total;
  total.start();
  for (int i = 0; i < opts.moves; ++i) {
    // Serpentine path so both axes move and the panel stays on the desktop.
    const int leg = i % 40;
    const qreal dx = 4 + (leg < 20 ? leg * 3 : (40 - leg) * 3);
    const qreal dy = (i % 20) - 10;
    QElapsedTimer move;
    move.start();
    sendMouse(QEvent::MouseMove, grab + QPointF(dx, dy), Qt::NoButton, Qt::LeftButton);
    QCoreApplication::processEvents(QEventLoop::AllEvents);
    perMove.push_back(move.nsecsElapsed());
  }
  const qint64 totalNs = total.nsecsElapsed();
  sendMouse(QEvent::MouseButtonRelease, grab, Qt::LeftButton, Qt::NoButton);

  QVector<qint64> sorted = perMove;
  std::sort(sorted.begin(), sorted.end());
  auto at = [&](double q) {
    if (sorted.isEmpty()) return qint64(0);
    const int idx = qBound(0, int(q * (sorted.size() - 1)), sorted.size() - 1);
    return sorted.at(idx);
  };
  const double meanMs = (totalNs / 1e6) / qMax(1, opts.moves);
  std::fprintf(stdout,
               "%s bench: per-move mean %.2f ms  median %.2f  p95 %.2f  max %.2f  → %.1f fps\n",
               tag, meanMs, at(0.5) / 1e6, at(0.95) / 1e6,
               sorted.isEmpty() ? 0.0 : sorted.last() / 1e6, meanMs > 0 ? 1000.0 / meanMs : 0.0);

  QStringList paints;
  QStringList costs;
  int chassisBuilds = 0;
  for (HostWindow* w : windows) {
    const auto stats = w->paintStats();
    if (stats.paints == 0) continue;
    chassisBuilds += stats.chassisBuilds;
    paints << QStringLiteral("%1=%2").arg(panelName(w->id())).arg(stats.paints);
    const double per = stats.paints;
    costs << QStringLiteral("%1=%2 [layers %3 in %4, blur %5, fonts %6 in %7]")
                 .arg(panelName(w->id()))
                 .arg(stats.nanos / 1e6 / per, 0, 'f', 2)
                 .arg(stats.layerNanos / 1e6 / per, 0, 'f', 2)
                 .arg(stats.layers / stats.paints)
                 .arg(stats.blurNanos / 1e6 / per, 0, 'f', 2)
                 .arg(stats.fontNanos / 1e6 / per, 0, 'f', 2)
                 .arg(stats.fonts / stats.paints);
  }
  std::fprintf(stdout, "%s bench: paints %s  chassis-rebuilds=%d  snapshots=%d\n", tag,
               qPrintable(paints.join(QLatin1Char(' '))), chassisBuilds, snapshots.builds);
  std::fprintf(stdout, "%s bench: paint ms %s\n", tag, qPrintable(costs.join(QLatin1Char(' '))));
  return 0;
}

// ---------------------------------------------------------------------------
// --bench-invalidate: what one interaction costs the five panels.
//
// A title-bar drag publishes no snapshot at all, so `--bench-drag` cannot see
// this. Here each interaction is driven through the session and the loop is
// turned after every step, so the snapshots it builds and the panel rasters
// those snapshots throw away are both paid inside the measured window. The
// number to read is how many panels rebuilt for a change they do not paint.
// ---------------------------------------------------------------------------

/// A playlist long enough for its rows to dominate the snapshot. Every row
/// carries an `#EXTINF` duration and title so nothing needs probing: the bench
/// is measuring interaction, not ingest.
QString writeBenchPlaylist(const QDir& dir, int tracks) {
  QStringList lines{QStringLiteral("#EXTM3U")};
  for (int i = 0; i < tracks; ++i) {
    const QString audio =
        dir.filePath(QStringLiteral("bench-%1.mp3").arg(i, 5, 10, QLatin1Char('0')));
    QFile file(audio);
    if (!file.open(QIODevice::WriteOnly)) return {};
    file.close();
    lines << QStringLiteral("#EXTINF:%1,Bench Artist %2 - Bench Title %2")
                 .arg(120 + i % 240)
                 .arg(i);
    lines << audio;
  }
  const QString list = dir.filePath(QStringLiteral("bench.m3u"));
  QFile out(list);
  if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) return {};
  out.write(lines.join(QLatin1Char('\n')).toUtf8() + '\n');
  out.close();
  return list;
}

int runInvalidateBench(int trackCount, int reps, aoide::AoideSession& session,
                       const std::vector<HostWindow*>& windows, SnapshotMeter& snapshots) {
  QTemporaryDir tmp;
  if (!tmp.isValid()) {
    std::fprintf(stderr, "bench-invalidate: no temporary directory\n");
    return 1;
  }
  const QString list = writeBenchPlaylist(QDir(tmp.path()), trackCount);
  if (list.isEmpty()) {
    std::fprintf(stderr, "bench-invalidate: could not write the bench playlist\n");
    return 1;
  }

  pumpFor(700);  // let the host map and the first full paints settle
  for (HostWindow* w : windows) {
    if (w->id() != aoide::WindowId::main) session.setWindowVisible(w->id(), true);
  }
  pumpFor(400);
  session.applyDroppedPaths({list}, true);
  // Empty files will not play, but the open tries to; stop it so the spectrum
  // timer is not ticking through the measurement.
  session.handleHit(aoide::WindowId::main, {aoide::ChromeHit::Kind::stop, -1, {}}, Qt::NoModifier,
                    {});
  pumpFor(900);

  QStringList shown;
  for (HostWindow* w : windows) {
    if (w->isVisible()) shown << panelName(w->id());
  }
  std::fprintf(stdout,
               "invalidate bench: platform=%s visible=%s tracks=%d reps=%d zoom=%s%%\n",
               qPrintable(QGuiApplication::platformName()),
               qPrintable(shown.join(QLatin1Char('+'))), trackCount, reps,
               qPrintable(aoide::zoomLabel(session.zoomPercent())));

  auto measure = [&](const char* name, const std::function<void(int)>& step) {
    pumpFor(300);  // an interaction must not be charged for the one before it
    snapshots.reset();
    for (HostWindow* w : windows) w->resetPaintStats();
    for (int i = 0; i < reps; ++i) {
      step(i);
      QCoreApplication::processEvents(QEventLoop::AllEvents);
    }
    QStringList rasters;
    int total = 0;
    int paints = 0;
    qint64 paintNanos = 0;
    for (HostWindow* w : windows) {
      const auto stats = w->paintStats();
      total += stats.chassisBuilds;
      paints += stats.paints;
      paintNanos += stats.nanos;
      rasters << QStringLiteral("%1=%2").arg(panelName(w->id())).arg(stats.chassisBuilds);
    }
    std::fprintf(stdout,
                 "invalidate bench: %-8s snapshots=%-4d %6.2f ms (%.3f each)  rasters=%-4d %s  "
                 "paints=%-4d %.1f ms\n",
                 name, snapshots.builds, snapshots.totalMs(), snapshots.eachMs(), total,
                 qPrintable(rasters.join(QLatin1Char(' '))), paints, paintNanos / 1e6);
  };

  // The floor: whatever the timers cost with nobody touching anything. Every
  // row below is only worth reading against this one.
  measure("idle", [](int) { pumpFor(8); });
  QPoint trackWheelPosition;
  const auto scrollView = session.view();
  for (HostWindow* w : windows) {
    if (w->id() != aoide::WindowId::playlist) continue;
    const qreal zoom = session.zoomPercent() / 100.0;
    const QRectF body = aoide::panelBody(QSize(qRound(w->width() / zoom), qRound(w->height() / zoom)));
    trackWheelPosition = aoide::playlistListRowRect(aoide::playlistTrackInner(
        aoide::playlistTracksPane(body, scrollView.collectionCollapsed ? 0 : scrollView.collectionWidth)))
        .center().toPoint();
  }
  measure("scroll", [&](int) {
    session.handleWheel(aoide::WindowId::playlist, -120, trackWheelPosition);
  });
  measure("select", [&](int i) {
    aoide::ChromeHit hit;
    hit.kind = aoide::ChromeHit::Kind::plTrackRow;
    hit.index = i % qMax(1, trackCount);
    session.handleHit(aoide::WindowId::playlist, hit, Qt::NoModifier, QPoint(200, 100));
  });
  measure("mono", [&](int) {
    session.handleHit(aoide::WindowId::main, {aoide::ChromeHit::Kind::mono, -1, {}},
                      Qt::NoModifier, {});
  });
  measure("divider", [&](int i) {
    aoide::ChromeHit hit;
    hit.kind = aoide::ChromeHit::Kind::plDivider;
    session.handleDrag(aoide::WindowId::playlist, hit, QPoint(180 + (i % 40) * 6, 200));
  });
  session.handleRelease();
  return 0;
}

// A launch-level check through the real session and signal wiring. Its caller
// supplies an isolated support directory, so it never resumes or edits a
// listener's music. Run on a desktop to check actual surface exposure too.
int smokeWindows(aoide::AoideSession& session, HostShell& shell,
                 const aoide::PanelWindows& panels) {
  auto require = [](bool okay, const char* message) {
    if (!okay) std::fprintf(stderr, "window smoke: %s\n", message);
    return okay;
  };
  auto settle = []() { pumpFor(200); };
  auto exposed = [&](QWidget* widget) {
    for (int i = 0; i < 25; ++i) {
      if (widget->windowHandle() && widget->windowHandle()->isExposed()) return true;
      pumpFor(100);
    }
    return false;
  };
  HostWindow* main = panels[aoide::WindowId::main];
  HostWindow* eq = panels[aoide::WindowId::equalizer];
  HostWindow* pl = panels[aoide::WindowId::playlist];
  session.setZoomPercent(50);
  for (const aoide::PanelSpec& spec : aoide::panelSpecs()) {
    session.setWindowVisible(spec.id, spec.id == aoide::WindowId::main ||
                            spec.id == aoide::WindowId::equalizer ||
                            spec.id == aoide::WindowId::playlist);
  }
  settle();
  if (!require(exposed(&shell), "primary window never became exposed")) return 1;
  if (!require(shell.rect().contains(main->geometry()), "main is outside its window")) return 1;
  if (!require(!shell.isFullScreen() && shell.mask().isEmpty(), "primary is fullscreen or masked")) return 1;
  if (shell.embedsPanels()) {
    if (!require(!eq->isWindow() && !pl->isWindow(), "Wayland panels must stay embedded")) return 1;
    if (!require(shell.layoutBounds() == shell.rect(), "embedded bounds are not local")) return 1;
  } else {
    if (!require(shell.size() == main->size(), "primary window exceeds the player")) return 1;
    if (!require(eq->isWindow() && pl->isWindow(), "secondary panels are not native windows")) return 1;
    if (!require(exposed(eq) && exposed(pl), "secondary window never became exposed")) return 1;
  }

  const QPoint mainBeforeOpening = main->nativeTopLeft();
  for (int attempt = 0; attempt < 2; ++attempt) {
    for (aoide::WindowId id : {aoide::WindowId::settings, aoide::WindowId::about,
                               aoide::WindowId::skins, aoide::WindowId::trackInfo}) {
      HostWindow* panel = panels[id];
      if (panel->isVisible()) {
        panel->close();
        if (!require(!session.windowShouldShow(id), "closing an auxiliary panel kept it open")) return 1;
      }
      session.setWindowVisible(id, true);
      settle();
      if (!require(panel->isVisible(), "opened auxiliary panel is hidden")) return 1;
      if (!require(panel->isWindow() != shell.embedsPanels(),
                   "auxiliary panel uses the wrong window presentation")) return 1;
      if (!require(main->nativeTopLeft() == mainBeforeOpening, "opening an auxiliary panel moved main")) return 1;
      if (!shell.embedsPanels()) {
        if (!require(exposed(panel), "opened auxiliary window is not exposed")) return 1;
        const QPoint title = panel->mapToGlobal(QPoint(100, 8));
        // The offscreen backend does not implement raising windows.
        if (QGuiApplication::platformName() != QLatin1String("offscreen") &&
            QGuiApplication::topLevelAt(title) != panel->windowHandle()) {
          std::fprintf(stderr, "window smoke: %s title is obscured at %d,%d\n",
                       qPrintable(panel->windowTitle()), title.x(), title.y());
          return 1;
        }
      }
    }
  }

  // A sibling drag travels through HostWindow's real event handlers, the
  // session's connections and LayoutSync. Keep away from snapping targets.
  const QPoint mainBefore = main->nativeTopLeft();
  const QPoint eqBefore = eq->nativeTopLeft();
  const QPoint press(100, 8);
  const QPoint delta(12, 10);
  const QPoint pressGlobal = eq->mapToGlobal(press);
  QMouseEvent down(QEvent::MouseButtonPress, QPointF(press), QPointF(pressGlobal),
                   Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
  QCoreApplication::sendEvent(eq, &down);
  QMouseEvent move(QEvent::MouseMove, QPointF(press + delta), QPointF(pressGlobal + delta),
                   Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
  QCoreApplication::sendEvent(eq, &move);
  if (!require(eq->nativeTopLeft() == eqBefore + delta, "sibling drag used the wrong coordinates")) return 1;
  if (!require(main->nativeTopLeft() == mainBefore, "sibling drag moved main")) return 1;
  QMouseEvent up(QEvent::MouseButtonRelease, QPointF(press), QPointF(pressGlobal + delta),
                 Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
  QCoreApplication::sendEvent(eq, &up);

  session.setWindowVisible(aoide::WindowId::equalizer, false);
  shell.showMinimized();
  settle();
  if (shell.embedsPanels()) {
    if (!require(!pl->isHidden(), "container minimization changed panel visibility")) return 1;
    // xdg-shell has neither a minimized-state notification nor an unminimize
    // request. The Wayland CI driver checks set_minimized on the wire. Exercise
    // a remap here; actual taskbar restore belongs to the compositor.
    shell.hide();
    shell.showNormal();
  } else {
    if (!require(shell.isMinimized(), "placement undid minimization")) return 1;
    if (!require(!pl->isVisible(), "minimization left the playlist visible")) return 1;
    shell.showNormal();
  }
  settle();
  if (!require(exposed(&shell) && pl->isVisible(), "restore lost the visible playlist")) return 1;
  if (!require(!eq->isVisible(), "restore reopened a closed equalizer")) return 1;
  session.setWindowVisible(aoide::WindowId::equalizer, true);
  settle();
  if (!require(eq->isVisible(), "equalizer could not reopen")) return 1;
  int confirmations = 0;
  main->setQuitConfirmer([&]() { ++confirmations; return false; });
  QCoreApplication::quit();
  if (!require(confirmations == 1 && main->isVisible() && eq->isVisible() && pl->isVisible(),
               "cancelled quit changed the open panels")) return 1;
  main->setQuitConfirmer([&]() { ++confirmations; return true; });
  QCoreApplication::quit();
  if (!require(confirmations == 2 && main->isHidden(), "application quit did not close main once")) return 1;
  if (!require(session.windowShouldShow(aoide::WindowId::equalizer) &&
               session.windowShouldShow(aoide::WindowId::playlist),
               "application quit forgot which panels to reopen")) return 1;
  main->setQuitConfirmer({});
  std::fprintf(stderr, "window smoke: %s passed on %s\n",
               shell.embedsPanels() ? "embedded" : "native", qPrintable(QGuiApplication::platformName()));
  return 0;
}

/// macOS delivers Finder "Open With", Dock drops, and reopen-while-running as
/// QFileOpenEvent, which never appears in argv. Those used to be dropped.
class AoideApplication : public QApplication {
 public:
  using QApplication::QApplication;

  void startSession(aoide::AoideSession& session, const QStringList& args) {
    QStringList files = launchFiles(args);
    files.append(takeQueuedFileOpens());
    session.bootstrap(files);
    setFileOpenHandler([&session](const QStringList& paths) {
      session.openRequestedFiles(paths);
    });
  }

  const QStringList& queuedFileOpens() const { return queuedFileOpens_; }

  QStringList takeQueuedFileOpens() {
    QStringList out;
    queuedFileOpens_.swap(out);
    return out;
  }

  void setFileOpenHandler(std::function<void(const QStringList&)> handler) {
    fileOpenHandler_ = std::move(handler);
    if (fileOpenHandler_ && !queuedFileOpens_.isEmpty()) {
      fileOpenHandler_(takeQueuedFileOpens());
    }
  }

  void setQuitHandler(std::function<bool()> handler) {
    quitHandler_ = std::move(handler);
  }

 protected:
  bool event(QEvent* event) override {
    if (event->type() == QEvent::Quit && quitHandler_) {
      // Dock/OS quit uses the same confirmation and persistence as the main
      // close box, without closing secondary windows in an arbitrary order.
      event->setAccepted(quitHandler_());
      return true;
    }
    if (event->type() == QEvent::FileOpen) {
      const auto* openEvent = static_cast<const QFileOpenEvent*>(event);
      QString path = openEvent->file();
      if (path.isEmpty()) path = openEvent->url().toLocalFile();
      if (path.isEmpty()) return true;
      if (fileOpenHandler_) {
        fileOpenHandler_({path});
      } else {
        queuedFileOpens_ << path;
      }
      return true;
    }
    return QApplication::event(event);
  }

 private:
  std::function<bool()> quitHandler_;
  std::function<void(const QStringList&)> fileOpenHandler_;
  QStringList queuedFileOpens_;
};

QString writeSmokeWav(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly)) return QString();
  const QByteArray pcm(80000, '\0');
  QDataStream wav(&file);
  wav.setByteOrder(QDataStream::LittleEndian);
  wav.writeRawData("RIFF", 4);
  wav << quint32(36 + pcm.size());
  wav.writeRawData("WAVEfmt ", 8);
  wav << quint32(16) << quint16(1) << quint16(1) << quint32(8000)
      << quint32(16000) << quint16(2) << quint16(16);
  wav.writeRawData("data", 4);
  wav << quint32(pcm.size());
  wav.writeRawData(pcm.constData(), pcm.size());
  return wav.status() == QDataStream::Ok ? path : QString();
}

int smokePlaylistCreate() {
  QTemporaryDir temporary;
  if (!temporary.isValid()) return 1;
  QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
#ifdef Q_OS_LINUX
  qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent/aoide-test-bus");
  qputenv("PATH", "");
#endif
  const QString music = temporary.filePath(QStringLiteral("mounted NAS/Album é"));
  if (!QDir().mkpath(music)) return 1;
  for (const QString& name : {QStringLiteral("Track 1.mp3"), QStringLiteral("Track 2.MP3")}) {
    if (writeSmokeWav(QDir(music).filePath(name)).isEmpty()) return 1;
  }
  const QString previousDirectory = QDir::currentPath();
  if (!QDir::setCurrent(QDir::rootPath())) return 1;
  const QString expected = QDir(music).filePath(QStringLiteral("playlist.m3u"));

  // Drive Create -> From files -> pick MP3s -> accept the offered save path.
  // Only temporary files are ever written, even if the save path is wrong.
  HostWindow panel(aoide::windowSpecs()[aoide::panelIndex(aoide::WindowId::playlist)]);
  aoide::AoideSession session(temporary.filePath(QStringLiteral("support")));
  aoide::PanelWindows panels;
  panels.set(aoide::WindowId::playlist, &panel);
  session.setWindows(panels);
  panel.show();
  int stage = 0;
  QString offered;
  QTimer drive;
  QObject::connect(&drive, &QTimer::timeout, [&] {
    if (stage == 0) {
      if (QWidget* menu = QApplication::activePopupWidget()) {
        ++stage;
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(menu, &down);
        QCoreApplication::sendEvent(menu, &enter);
      }
      return;
    }
    for (QWidget* widget : QApplication::topLevelWidgets()) {
      auto* dialog = qobject_cast<QFileDialog*>(widget);
      if (!dialog || !dialog->isVisible()) continue;
      if (stage == 1 && dialog->acceptMode() == QFileDialog::AcceptOpen) {
        ++stage;
        dialog->setDirectory(music);
        auto* name = dialog->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"));
        if (name) name->setText(QStringLiteral("\"Track 1.mp3\" \"Track 2.MP3\""));
        QMetaObject::invokeMethod(dialog, "accept", Qt::QueuedConnection);
      } else if (stage == 2 && dialog->acceptMode() == QFileDialog::AcceptSave) {
        ++stage;
        offered = dialog->selectedFiles().value(0);
        QMetaObject::invokeMethod(dialog, offered == expected ? "accept" : "reject",
                                  Qt::QueuedConnection);
      }
    }
  });
  drive.start(10);
  aoide::ChromeHit create;
  create.kind = aoide::ChromeHit::Kind::plCreate;
  session.handleHit(aoide::WindowId::playlist, create, Qt::NoModifier, {});
  drive.stop();
  const auto view = session.view();
  QFile saved(expected);
  bool okay = stage == 3 && offered == expected && view.tracks.size() == 2 &&
              !view.playlistAltered && saved.open(QIODevice::ReadOnly) &&
              saved.readAll().contains(QDir(music).filePath(QStringLiteral("Track 1.mp3")).toUtf8());
  saved.close();
  const QByteArray externalEdit("# edited in another player\nextra.flac\n");
  if (!saved.open(QIODevice::Append) || saved.write(externalEdit) != externalEdit.size()) return 1;
  saved.close();
  QElapsedTimer deadline;
  deadline.start();
  while (session.view().playlistRefreshing && deadline.elapsed() < 5000) pumpFor(10);
  okay = okay && !session.view().playlistRefreshing && saved.open(QIODevice::ReadOnly) &&
         saved.readAll().endsWith(externalEdit);
  session.detachWindows();
  QDir::setCurrent(previousDirectory);
  std::fprintf(stderr, "playlist-create smoke: %s; offered=%s expected=%s\n",
               okay ? "passed" : "FAILED", qPrintable(offered), qPrintable(expected));
  return okay ? 0 : 1;
}

int smokePlaylistGroups() {
  // This fixture verifies real session writes, unlike the paint-only smoke paths.
  qputenv("AOIDE_AUTO_QUIT", "0");
  QTemporaryDir temporary;
  if (!temporary.isValid()) return 1;
  aoide::SupportStore store(temporary.filePath(QStringLiteral("support")));
  aoide::AoideSettings settings;
  settings.resumeLastSession = false;
  if (!store.writeSettings(settings)) return 1;
  const QString audio = temporary.filePath(QStringLiteral("song.mp3"));
  QFile trackFile(audio);
  if (!trackFile.open(QIODevice::WriteOnly)) return 1;
  trackFile.write("fixture");
  trackFile.close();
  aoide::Track track;
  track.path = audio;
  track.title = QStringLiteral("One shared track");
  aoide::PlaylistCollection collection;
  for (const auto& name : {QStringLiteral("Alpha"), QStringLiteral("Beta")}) {
    const QString path = temporary.filePath(name + QStringLiteral(".m3u"));
    if (!aoide::writeM3uFile(path, {track})) return 1;
    collection.addWritten(path, {track});
  }
  if (!collection.saveIndex(store) || !collection.saveTrackSets(store)) return 1;
  auto check = [](bool okay, const char* message) {
    if (!okay) std::fprintf(stderr, "playlist-groups smoke: FAILED %s\n", message);
    return okay;
  };
  const auto id = aoide::WindowId::playlist;
  auto loadRow = [](aoide::AoideSession& session, int row) {
    session.handleHit(id, {aoide::ChromeHit::Kind::plCollectionRow, row, {}}, Qt::NoModifier, {});
  };
  HostWindow mainPanel(aoide::windowSpecs()[aoide::panelIndex(aoide::WindowId::main)]);
  HostWindow playlistPanel(aoide::windowSpecs()[aoide::panelIndex(aoide::WindowId::playlist)]);
  aoide::PanelWindows panels;
  panels.set(aoide::WindowId::main, &mainPanel);
  panels.set(aoide::WindowId::playlist, &playlistPanel);
  {
    aoide::AoideSession session(store.dir());
    session.setWindows(panels);
    session.bootstrap({});
    playlistPanel.show();
    playlistPanel.raise();
    playlistPanel.activateWindow();
    pumpFor(100);
    QObject::connect(&session, &aoide::AoideSession::chromeChanged, &playlistPanel, [&] {
      playlistPanel.setSessionView(session.view());
    });
    if (!check(session.view().collection.size() == 3 && session.view().collection[0].favorites,
               "Favorites starts above saved playlists")) return 1;
    session.assignPlaylistGroups(2, {0, 4});
    session.setPlaylistGroupFilter(4);
    if (!check(session.view().collection.size() == 2 &&
               session.view().collection[1].name == QStringLiteral("Beta"),
               "filter keeps Favorites and matching saved playlist")) return 1;
    QTimer manageGroups;
    QObject::connect(&manageGroups, &QTimer::timeout, [&] {
      if (QWidget* popup = QApplication::activePopupWidget()) {
        const auto metrics = aoide::chromeMenuMetrics(session.zoomPercent() / 100);
        const QPoint point(popup->width() / 2, popup->height() - metrics.padY - metrics.rowHeight / 2);
        QMouseEvent down(QEvent::MouseButtonPress, QPointF(point), QPointF(popup->mapToGlobal(point)),
                         Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent up(QEvent::MouseButtonRelease, QPointF(point), QPointF(popup->mapToGlobal(point)),
                       Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(popup, &down);
        QCoreApplication::sendEvent(popup, &up);
      }
    });
    const auto openGroups = [&]() -> aoide::PlaylistGroupsWindow* {
      manageGroups.start(10);
      session.handleHit(id, {aoide::ChromeHit::Kind::plGroups, -1, {}}, Qt::NoModifier, {});
      manageGroups.stop();
      for (QWidget* widget : QApplication::topLevelWidgets()) {
        if (auto* editor = qobject_cast<aoide::PlaylistGroupsWindow*>(widget)) return editor;
      }
      return nullptr;
    };
    auto* editor = openGroups();
    if (!check(editor && editor->isVisible() && !QApplication::activeModalWidget() &&
               editor->windowModality() == Qt::NonModal && !editor->parentWidget(),
               "Manage groups opens an ordinary nonmodal Aoide window")) return 1;
    auto* groupName = editor->findChild<QLineEdit*>(QStringLiteral("groupName_4"));
    if (!check(groupName && !editor->findChild<QPushButton*>(QStringLiteral("saveGroups")) &&
               !editor->findChild<QPushButton*>(QStringLiteral("cancelGroups")),
               "group editor contains no Save or Cancel buttons")) return 1;
    for (const QString& name : {QStringLiteral("W"), QStringLiteral("Wri"), QStringLiteral("Writing")}) {
      groupName->setText(name);
      if (!check(session.view().playlistGroupFilterLabel == name &&
                 store.readPlaylistGroups()[4].name == name && editor->isVisible(),
                 "each edit updates the filter and disk before the editor closes")) return 1;
    }
    groupName->clear();
    if (!check(store.readPlaylistGroups()[4].name == QStringLiteral("Writing"),
               "empty intermediate edit retains last valid saved name")) return 1;
    editor->close();
    if (!check(openGroups() == editor && groupName->text() == QStringLiteral("Writing"),
               "reopening reuses the window and its saved names")) return 1;
    if (!check(openGroups() == editor, "repeated Manage groups never creates duplicate editors")) return 1;
    session.mainMinimized(true);
    if (!check(!editor->isVisible(), "minimizing main hides the group window with its siblings")) return 1;
    session.mainMinimized(false);
    if (!check(editor->isVisible(), "restoring main restores the open group window")) return 1;
    const QString namesPath = QDir(store.dir()).filePath(QStringLiteral("playlist_groups.json"));
    const QString backupPath = namesPath + QStringLiteral(".smoke-backup");
    if (!QFile::rename(namesPath, backupPath) || !QDir().mkpath(namesPath)) return 1;
    groupName->setText(QStringLiteral("Unable to write"));
    pumpFor(400);
    if (!check(session.view().persistWriteFailed,
               "an autosave failure remains visible after its retry also fails")) return 1;
    // A collection write can encounter the same name-file failure while the
    // editor remains open. Recovery must clear only genuinely repaired state.
    session.assignPlaylistGroups(1, {0, 4, 6});
    session.assignPlaylistGroups(1, {0, 4});
    if (!QDir().rmdir(namesPath) || !QFile::rename(backupPath, namesPath)) return 1;
    groupName->setText(QStringLiteral("Writing"));
    if (!check(!session.view().persistWriteFailed &&
               store.readPlaylistGroups()[4].name == QStringLiteral("Writing"),
               "the next successful edit clears the autosave failure")) return 1;
    editor->close();
    loadRow(session, 1);
    if (!check(session.view().playlistName == QStringLiteral("Beta.m3u"),
               "filtered row loads the matching file, not its old index")) return 1;
    // Exercise a real context event and the popup's keyboard activation.
    playlistPanel.setSessionView(session.view());
    const qreal zoom = session.zoomPercent() / 100;
    const QSize logical(qRound(playlistPanel.width() / zoom), qRound(playlistPanel.height() / zoom));
    const QRectF trackRect = aoide::playlistListRowRect(aoide::playlistTrackInner(
        aoide::playlistTracksPane(aoide::panelBody(logical), session.view().collectionWidth)));
    const QPoint local = playlistPanel.widgetRectFromLogical(
        QRect(qRound(trackRect.left() + 30), qRound(trackRect.top() + 10), 1, 1)).topLeft();
    bool contextActivated = false;
    QTimer chooseFavorite;
    QObject::connect(&chooseFavorite, &QTimer::timeout, [&] {
      if (QWidget* popup = QApplication::activePopupWidget()) {
        chooseFavorite.stop();
        contextActivated = true;
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(popup, &down);
        QCoreApplication::sendEvent(popup, &enter);
      }
    });
    chooseFavorite.start(10);
    QContextMenuEvent context(QContextMenuEvent::Mouse, local, playlistPanel.mapToGlobal(local));
    QCoreApplication::sendEvent(&playlistPanel, &context);
    chooseFavorite.stop();
    if (!check(contextActivated, "native context menu opens and activates Favorites")) return 1;
    if (!check(session.view().tracks[0].favorite && session.view().collection[0].count == 1,
               "favoriting updates current row and automatic count")) return 1;
    session.setPlaylistGroupFilter(5);
    if (!check(session.view().collection.size() == 1 && session.view().collection[0].favorites,
               "Favorites survives an empty group filter")) return 1;
    loadRow(session, 0);
    if (!check(session.view().playlistIsFavorites && session.view().tracks.size() == 1 &&
               !session.view().playlistAltered, "automatic playlist loads")) return 1;
    session.toggleFavoriteTrack(0);
    if (!check(session.view().tracks.isEmpty() && session.view().collection[0].count == 0 &&
               !session.view().playlistAltered, "unfavoriting updates automatic playlist")) return 1;
    session.setPlaylistGroupFilter(4);
    loadRow(session, 1);
    session.toggleFavoriteTrack(0);
    loadRow(session, 0);
    session.persistNow();
  }
  {
    aoide::AoideSession resumed(store.dir());
    resumed.setWindows(panels);
    resumed.bootstrap({});
    const auto view = resumed.view();
    if (!check(view.playlistIsFavorites && view.tracks.size() == 1 && view.tracks[0].favorite &&
               view.collection.size() == 2 && view.collection[1].groupIds == QSet<int>({0, 4}) &&
               view.playlistGroupFilterLabel == QStringLiteral("Writing"),
               "restart restores Favorites, groups, active filter and current playlist")) return 1;
    // Choosing a saved target while Favorites plays enables its row actions.
    resumed.handleHit(id, {aoide::ChromeHit::Kind::plCollectionRow, 1, {}}, Qt::ControlModifier, {});
    if (!check(resumed.view().collectionCanEdit, "saved target can be edited while Favorites is loaded")) return 1;
    resumed.setPlaylistGroupFilter(5);
    if (!check(!resumed.view().collectionCanEdit, "hidden target cannot be renamed or removed")) return 1;
    resumed.handleHit(id, {aoide::ChromeHit::Kind::plRemoveCollection, -1, {}}, Qt::NoModifier, {});
    resumed.setPlaylistGroupFilter(-1);
    if (!check(resumed.view().collection.size() == 3, "filter cannot remove an invisible target")) return 1;

    // An ambiguous name after a long ASCII prefix must remain inspectable.
    const QString legacyPath = temporary.filePath(QStringLiteral("Hebrew.m3u"));
    QByteArray legacy = "#EXTM3U\n";
    legacy += QByteArray(13000, '#') + "\n#EXTINF:1,";
    legacy += QByteArray::fromHex("f2e1f8e920ece9e3f8") + " - title\nsong.mp3\n";
    QFile legacyFile(legacyPath);
    if (!legacyFile.open(QIODevice::WriteOnly) || legacyFile.write(legacy) != legacy.size()) return 1;
    legacyFile.close();
    bool sawHebrew = false;
    bool acceptText = false;
    QTimer reviewText;
    QObject::connect(&reviewText, &QTimer::timeout, [&] {
      auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
      if (!dialog || dialog->windowTitle() != QStringLiteral("Check playlist text")) return;
      auto* combo = dialog->findChild<QComboBox*>();
      auto* preview = dialog->findChild<QPlainTextEdit*>();
      if (!combo || !preview) { dialog->reject(); return; }
      combo->setCurrentText(QStringLiteral("Windows-1255"));
      sawHebrew = preview->toPlainText().contains(QStringLiteral("עברי לידר"));
      if (acceptText) dialog->accept(); else dialog->reject();
    });
    reviewText.start(10);
    resumed.applyDroppedPaths({legacyPath}, false);
    if (!check(sawHebrew && resumed.view().playlistIsFavorites &&
               resumed.view().collection.size() == 3, "cancelled text review preserves current list and collection")) return 1;
    acceptText = true;
    resumed.applyDroppedPaths({legacyPath}, false);
    reviewText.stop();
    if (!check(resumed.view().tracks.size() == 1 &&
               resumed.view().tracks[0].artist == QStringLiteral("עברי לידר"),
               "chosen encoding reaches the loaded track")) return 1;
    QFile original(legacyPath);
    if (!check(original.open(QIODevice::ReadOnly) && original.readAll() == legacy,
               "text recovery leaves the source bytes unchanged")) return 1;
  }
  std::fprintf(stderr, "playlist-groups smoke: passed\n");
  return 0;
}

int smokePlaylistScroll() {
  QTemporaryDir temporary;
  if (!temporary.isValid()) return 1;
  aoide::SupportStore store(temporary.filePath(QStringLiteral("support")));
  aoide::AoideSettings settings;
  settings.resumeLastSession = false;
  settings.zoomPercent = 50;
  settings.equalizer.visible = false;
  settings.playlist.top = 400;
  settings.playlist.width = 1073;
  settings.playlist.height = 400;
  QVector<aoide::SavedPlaylist> entries;
  for (int i = 0; i < 60; ++i) {
    aoide::SavedPlaylist entry;
    entry.name = QStringLiteral("Playlist %1").arg(i, 2, 10, QLatin1Char('0'));
    entry.path = temporary.filePath(entry.name + QStringLiteral(".m3u"));
    QFile file(entry.path);
    if (!file.open(QIODevice::WriteOnly) || file.write("#EXTM3U\n") != 8) return 1;
    entries.push_back(entry);
  }
  aoide::PlaylistSnapshot kept;
  for (int i = 0; i < 80; ++i) {
    aoide::Track track;
    track.path = temporary.filePath(QStringLiteral("track-%1.wav").arg(i));
    track.title = QStringLiteral("Track %1").arg(i);
    kept.tracks.push_back(track);
  }
  if (!store.writeSettings(settings) || !store.writeCollectionIndex(entries) ||
      !store.writePlaylistSnapshot(kept)) return 1;

  HostWindow panel(aoide::windowSpecs()[aoide::panelIndex(aoide::WindowId::playlist)]);
  aoide::AoideSession session(store.dir());
  aoide::PanelWindows panels;
  panels.set(aoide::WindowId::playlist, &panel);
  session.setWindows(panels);
  session.bootstrap({});
  const auto id = aoide::WindowId::playlist;
  using Kind = aoide::ChromeHit::Kind;
  auto logicalSize = [&] {
    const qreal zoom = session.zoomPercent() / 100;
    return QSize(qRound(panel.width() / zoom), qRound(panel.height() / zoom));
  };
  auto collectionWell = [&] {
    return aoide::playlistCollectionWell(aoide::panelBody(logicalSize()),
                                          session.view().collectionWidth);
  };
  auto tracksWell = [&] {
    const auto view = session.view();
    return aoide::playlistListRowRect(aoide::playlistTrackInner(aoide::playlistTracksPane(
        aoide::panelBody(logicalSize()), view.collectionCollapsed ? 0 : view.collectionWidth)));
  };
  auto check = [&](bool condition, const char* detail) {
    if (!condition) {
      const auto view = session.view();
      std::fprintf(stderr, "playlist-scroll smoke: FAILED %s; collection=%d tracks=%d\n",
                   detail, view.collectionScroll, view.trackScroll);
    }
    return condition;
  };
  auto wheel = [&](int delta, const QPoint& point, int count = 1) {
    for (int i = 0; i < count; ++i) session.handleWheel(id, delta, point);
  };
  auto lastRowHit = [&] {
    const QRectF well = collectionWell();
    const int visible = aoide::playlistCollectionVisibleRows(well.height());
    const QPoint point(qRound(well.left() + 20),
                       qRound(well.top() + aoide::kPlaylistCollectionRowPadTop +
                              (visible - 0.5) * aoide::kPlaylistCollectionRowStride));
    return aoide::hitTest(id, logicalSize(), point, session.view());
  };
  if (!check(session.view().collection.size() == 61 && session.view().tracks.size() == 80 &&
             !session.view().playing, "temporary fixture")) return 1;
  wheel(-120, collectionWell().center().toPoint());
  if (!check(session.view().collectionScroll == 1 && session.view().trackScroll == 0,
             "collection wheel routes only to saved playlists")) return 1;
  wheel(-120, tracksWell().center().toPoint());
  if (!check(session.view().collectionScroll == 1 && session.view().trackScroll == 1,
             "track wheel routes only to tracks")) return 1;

  const QPoint footer(qRound(collectionWell().left() + 15),
                      qRound(collectionWell().bottom() + aoide::kPlaylistCollectionBtnGap + 12));
  wheel(-120, footer);
  wheel(0, collectionWell().center().toPoint());
  if (!check(session.view().collectionScroll == 1 && session.view().trackScroll == 1 &&
             aoide::hitTest(id, logicalSize(), footer, session.view()).kind == Kind::plAddCollection,
             "footer remains accessible and does not scroll")) return 1;
  wheel(120, collectionWell().center().toPoint(), 100);
  if (!check(session.view().collectionScroll == 0, "collection stops at top")) return 1;
  wheel(-120, collectionWell().center().toPoint(), 100);
  const int bottom = session.view().collectionScroll;
  wheel(-120, collectionWell().center().toPoint());
  if (!check(bottom > 0 && session.view().collectionScroll == bottom &&
             lastRowHit().kind == Kind::plCollectionRow && lastRowHit().index == 60,
             "collection stops with last playlist visible")) return 1;

  wheel(120, collectionWell().center().toPoint(), 100);
  const QRectF scrollTrack = aoide::playlistCollectionScrollTrack(collectionWell());
  const QPoint rail = scrollTrack.center().toPoint();
  const auto railHit = aoide::hitTest(id, logicalSize(), rail, session.view());
  session.handleHit(id, railHit, Qt::NoModifier, rail);
  session.handleRelease();
  if (!check(railHit.kind == Kind::plCollectionScroll && session.view().collectionScroll > 0 &&
             session.view().collectionScroll < bottom && session.view().trackScroll == 1,
             "clicking scrollbar rail scrolls saved playlists")) return 1;
  wheel(120, collectionWell().center().toPoint(), 100);
  const QRectF thumb = aoide::playlistCollectionThumb(scrollTrack, 61, 0, collectionWell().height());
  const QPoint grab = thumb.center().toPoint();
  const auto scrollHit = aoide::hitTest(id, logicalSize(), grab, session.view());
  if (!check(scrollHit.kind == Kind::plCollectionScroll, "scrollbar can be grabbed")) return 1;
  session.handleHit(id, scrollHit, Qt::NoModifier, grab);
  if (!check(session.view().collectionScroll == 0, "grabbing thumb keeps its position")) return 1;
  session.handleDrag(id, scrollHit, QPoint(grab.x(), qRound(scrollTrack.bottom())));
  session.handleRelease();
  if (!check(session.view().collectionScroll == bottom && session.view().trackScroll == 1 &&
             lastRowHit().index == 60, "scrollbar drag reaches last playlist")) return 1;

  aoide::ChromeHit collapse;
  collapse.kind = Kind::plCollapse;
  session.handleHit(id, collapse, Qt::NoModifier, {});
  wheel(-120, tracksWell().center().toPoint());
  if (!check(session.view().collectionCollapsed && session.view().collectionScroll == bottom &&
             session.view().trackScroll == 2, "collapsed playlist wheel reaches tracks")) return 1;
  session.handleHit(id, collapse, Qt::NoModifier, {});

  const auto last = lastRowHit();
  session.handleHit(id, last, Qt::ControlModifier, last.rect.center());
  const QPoint removePoint = aoide::layoutPlaylistCollectionButtons(
      aoide::playlistCollectionInner(aoide::playlistCollectionColumn(
          aoide::panelBody(logicalSize()), session.view().collectionWidth))).remove.center().toPoint();
  const auto remove = aoide::hitTest(id, logicalSize(), removePoint, session.view());
  if (!check(remove.kind == Kind::plRemoveCollection, "remove button remains accessible")) return 1;
  session.handleHit(id, remove, Qt::NoModifier, removePoint);
  if (!check(session.view().collection.size() == 60 &&
             session.view().collectionScroll == bottom - 1 && lastRowHit().index == 59,
             "removing bottom playlist clamps scrolling")) return 1;

  const int oldHeight = logicalSize().height();
  const qreal zoom = session.zoomPercent() / 100;
  session.playlistResized(QRect(panel.nativeTopLeft(),
                               QSize(panel.width(), qRound((oldHeight + 104) * zoom))));
  if (!check(logicalSize().height() > oldHeight &&
             session.view().collectionScroll < bottom - 1 && lastRowHit().index == 59,
             "larger viewport clamps scrolling and keeps last playlist reachable")) return 1;
  const int resizedBottom = session.view().collectionScroll;
  wheel(120, collectionWell().center().toPoint());
  if (!check(session.view().collectionScroll == resizedBottom - 1,
             "wheel responds immediately after viewport clamp")) return 1;
  session.detachWindows();
  std::fprintf(stderr, "playlist-scroll smoke: passed\n");
  return 0;
}

int smokeFileOpen(AoideApplication& app) {
  QTemporaryDir temporary;
  if (!temporary.isValid()) return 1;
  const QString oldPath = writeSmokeWav(temporary.filePath(QStringLiteral("previous.wav")));
  const QString requestedPath = writeSmokeWav(temporary.filePath(QStringLiteral("requested track é.wav")));
  if (oldPath.isEmpty() || requestedPath.isEmpty()) return 1;
  enum class Delivery { argv, queuedEvent, liveEvent, none, inAppAdd, invalid };
  struct Case {
    const char* name;
    Delivery delivery;
    bool keptPlaylist = true;
    bool resumePlayback = true;
    bool wasPlaying = false;
  };
  const Case cases[] = {
      {"fresh command line", Delivery::argv, false},
      {"command line over paused resume", Delivery::argv},
      {"command line over playing resume", Delivery::argv, true, true, true},
      {"command line with resume disabled", Delivery::argv, true, false},
      {"queued Finder file", Delivery::queuedEvent},
      {"queued Finder file over playing resume", Delivery::queuedEvent, true, true, true},
      {"queued Finder file with resume disabled", Delivery::queuedEvent, true, false},
      {"running Finder file over pause", Delivery::liveEvent},
      {"running Finder file over playback", Delivery::liveEvent, true, true, true},
      {"running Finder file with resume disabled", Delivery::liveEvent, true, false},
      {"ordinary paused resume", Delivery::none},
      {"ordinary playing resume", Delivery::none, true, true, true},
      {"ordinary resume disabled", Delivery::none, true, false},
      {"in-app add during playback", Delivery::inAppAdd, true, true, true},
      {"in-app add during pause", Delivery::inAppAdd},
      {"unrecognized path keeps resume", Delivery::invalid},
  };
  for (const Case& test : cases) {
    app.setFileOpenHandler({});
    aoide::SupportStore store(temporary.filePath(QString::fromLatin1(test.name)));
    aoide::AoideSettings settings;
    settings.resumeLastSession = test.resumePlayback;
    if (!store.writeSettings(settings)) return 1;
    if (test.keptPlaylist) {
      aoide::Track old;
      old.path = oldPath;
      aoide::SessionResume resume;
      resume.playingIndex = 0;
      resume.playingPath = oldPath;
      resume.wasPlaying = test.wasPlaying;
      if (!store.writePlaylistSnapshot({{old}, {}}) || !store.writeResume(resume)) return 1;
    }
    aoide::AoideSession session(store.dir());
    QStringList args{QStringLiteral("aoide")};
    if (test.delivery == Delivery::argv) args.append(requestedPath);
    if (test.delivery == Delivery::invalid) args.append(temporary.filePath(QStringLiteral("missing.wav")));
    if (test.delivery == Delivery::queuedEvent) {
      QFileOpenEvent event(requestedPath);
      QCoreApplication::sendEvent(&app, &event);
    }
    app.startSession(session, args);
    if (test.delivery == Delivery::liveEvent) {
      QFileOpenEvent event(QUrl::fromLocalFile(requestedPath));
      QCoreApplication::sendEvent(&app, &event);
    } else if (test.delivery == Delivery::inAppAdd) {
      session.applyDroppedPaths({requestedPath}, false);
    }
    app.setFileOpenHandler({});
    const bool requested = test.delivery == Delivery::argv ||
                           test.delivery == Delivery::queuedEvent ||
                           test.delivery == Delivery::liveEvent;
    const bool hasCurrent = requested || (test.keptPlaylist && test.resumePlayback);
    const bool playing = requested || (hasCurrent && test.wasPlaying);
    const int index = requested ? (test.keptPlaylist ? 1 : 0) : (hasCurrent ? 0 : -1);
    const auto view = session.view();
    const QString expectedName = QFileInfo(requested ? requestedPath : oldPath).fileName();
    if (view.noAudioEngine || view.playing != playing || view.hasCurrentTrack != hasCurrent ||
        view.playingIndex.value_or(-1) != index ||
        (hasCurrent && view.tracks.value(index).title != expectedName)) {
      std::fprintf(stderr, "file-open smoke: %s failed; title=%s playing=%d paused=%d row=%d\n",
                   test.name, qPrintable(view.title), view.playing, view.paused,
                   view.playingIndex.value_or(-1));
      return 1;
    }
  }
  // OS-opened audio can be an unedited current playlist without a backing M3U.
  qputenv("AOIDE_AUTO_QUIT", "0");
  aoide::SupportStore store(temporary.filePath(QStringLiteral("loose audio resume")));
  aoide::AoideSettings settings;
  settings.resumeLastSession = false;
  if (!store.writeSettings(settings)) return 1;
  {
    HostWindow main(aoide::windowSpecs()[aoide::panelIndex(aoide::WindowId::main)]);
    aoide::PanelWindows panels;
    panels.set(aoide::WindowId::main, &main);
    aoide::AoideSession session(store.dir());
    session.setWindows(panels);
    session.bootstrap({oldPath, requestedPath});
    session.detachWindows();
  }
  aoide::AoideSession restored(store.dir());
  restored.bootstrap({});
  const auto reopened = restored.view();
  if (reopened.tracks.size() != 2 || reopened.playlistAltered || reopened.hasCurrentTrack ||
      reopened.tracks[0].title != QFileInfo(oldPath).fileName() ||
      reopened.tracks[1].title != QFileInfo(requestedPath).fileName()) {
    std::fprintf(stderr, "file-open smoke: loose audio failed to resume in order\n");
    return 1;
  }
  // Favorites can change on disk between sessions. Wait for playback's
  // missing-row check and give a newer Stop command precedence over resume.
  for (bool stopBeforeCheck : {false, true}) {
    aoide::SupportStore favorites(temporary.filePath(stopBeforeCheck ? "stopped-favorites" : "favorites"));
    aoide::Track missing, available;
    missing.path = temporary.filePath("deleted.wav");
    available.path = oldPath;
    aoide::AoideSettings audioSettings;
    audioSettings.audioDevice = QStringLiteral("null");
    if (!favorites.writeSettings(audioSettings) || !favorites.writeFavorites({missing, available}) ||
        !favorites.writeLastPlaylistPath(aoide::favoritesPlaylistPath()) ||
        !favorites.writeResume({0, missing.path, 400, false})) return 1;
    aoide::AoideSession session(favorites.dir());
    session.bootstrap({});
    if (stopBeforeCheck) {
      aoide::ChromeHit stop;
      stop.kind = aoide::ChromeHit::Kind::stop;
      session.handleHit(aoide::WindowId::main, stop, {}, {});
    }
    QElapsedTimer deadline;
    deadline.start();
    while (!session.view().tracks.value(0).disabled && deadline.elapsed() < 3000) pumpFor(5);
    const auto verified = session.view();
    if (!verified.tracks.value(0).disabled || (stopBeforeCheck ? verified.hasCurrentTrack :
        (verified.playingIndex != 1 || !verified.paused || verified.positionMs != 0))) {
      std::fprintf(stderr, "file-open smoke: missing favorite during resume (stop=%d)\n", stopBeforeCheck);
      return 1;
    }
  }
  std::fprintf(stderr, "file-open smoke: passed\n");
  return 0;
}

// Launch the actual binary from another working directory. The peer inherits
// the temporary profile only in this smoke mode.
int smokeSingleInstance(aoide::AoideSession& session, HostShell& shell, const QString& profile) {
  QTemporaryDir music;
  if (!music.isValid()) return 1;
  const QString name = QStringLiteral("peer track é.wav");
  if (writeSmokeWav(music.filePath(name)).isEmpty()) return 1;
  auto launch = [&](QStringList files) {
    QProcess peer;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("AOIDE_INSTANCE_SMOKE_PROFILE"), profile);
    peer.setProcessEnvironment(env);
    peer.setWorkingDirectory(music.path());
    QEventLoop events;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&peer, &QProcess::finished, &events, &QEventLoop::quit);
    QObject::connect(&peer, &QProcess::errorOccurred, &events, &QEventLoop::quit);
    QObject::connect(&timeout, &QTimer::timeout, &events, &QEventLoop::quit);
    files.prepend(QStringLiteral("--smoke-single-instance"));
    timeout.start(10000);
    peer.start(QCoreApplication::applicationFilePath(), files);
    events.exec();
    return peer.state() == QProcess::NotRunning && peer.exitStatus() == QProcess::NormalExit &&
           peer.error() == QProcess::UnknownError && peer.exitCode() == 0;
  };
  shell.showMinimized();
  if (!launch({name, name})) return 1;
  // The sender may exit as soon as its request has been accepted.
  QElapsedTimer deadline;
  deadline.start();
  while ((session.view().tracks.size() != 2 || shell.isMinimized()) && deadline.elapsed() < 3000)
    pumpFor(10);
  auto view = session.view();
  if (shell.isMinimized() || view.tracks.size() != 2 || view.tracks[0].title != name ||
      view.tracks[1].title != name) return 1;
  shell.showMinimized();
  if (!launch({})) return 1;
  deadline.restart();
  while (shell.isMinimized() && deadline.elapsed() < 3000) pumpFor(10);
  return !shell.isMinimized() && session.view().tracks.size() == 2 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  aoide::sanitizeInheritedQtPluginPath();
  AoideApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");
  app.setApplicationName(QStringLiteral("Aoide"));
  app.setApplicationVersion(QLatin1String(AOIDE_VERSION));
  app.setOrganizationName(QStringLiteral("Proxima Magnifica"));
  app.setDesktopFileName(QString::fromLatin1(aoide::kApplicationId));
  app.setWindowIcon(aoide::appIcon());
  app.setQuitOnLastWindowClosed(false);

  const QStringList args = app.arguments();
  const int dumpAt = args.indexOf(QStringLiteral("--dump-chrome"));
  if (dumpAt >= 0) {
    const QString dir =
        dumpAt + 1 < args.size() ? args.at(dumpAt + 1) : QStringLiteral(".");
    return dumpChrome(dir);
  }
  if (args.contains(QStringLiteral("--bench-chrome"))) {
    return benchChrome();
  }
  const bool smokeEmbedded = args.contains(QStringLiteral("--smoke-embedded-windows"));
  const bool smoke = smokeEmbedded || args.contains(QStringLiteral("--smoke-windows"));
  const DragBenchOptions dragBench = parseDragBench(args);
  const bool invalidateBench = args.contains(QStringLiteral("--bench-invalidate"));
  int benchTracks = 400;
  const int tracksAt = args.indexOf(QStringLiteral("--bench-tracks"));
  if (tracksAt >= 0 && tracksAt + 1 < args.size()) {
    const int n = args.at(tracksAt + 1).toInt();
    if (n > 0) benchTracks = n;
  }
  // A bench run must never write the listener's settings.
  if (dragBench.on || invalidateBench || smoke) qputenv("AOIDE_AUTO_QUIT", "1");

  aoide::loadAoideFonts();
  if (args.contains(QStringLiteral("--smoke-playlist-create"))) {
    qputenv("AOIDE_AUTO_QUIT", "1");
    return smokePlaylistCreate();
  }
  if (args.contains(QStringLiteral("--smoke-playlist-scroll"))) {
    qputenv("AOIDE_AUTO_QUIT", "1");
    return smokePlaylistScroll();
  }
  if (args.contains(QStringLiteral("--smoke-playlist-groups"))) {
    qputenv("AOIDE_AUTO_QUIT", "1");
    return smokePlaylistGroups();
  }
  if (args.contains(QStringLiteral("--smoke-file-open"))) {
    qputenv("AOIDE_AUTO_QUIT", "1");
    return smokeFileOpen(app);
  }
  const bool instanceSmoke = args.contains(QStringLiteral("--smoke-single-instance"));
  const bool diagnostic = smoke || dragBench.on || invalidateBench ||
                          qEnvironmentVariable("AOIDE_AUTO_QUIT") == QLatin1String("1");
  std::unique_ptr<QTemporaryDir> smokeSupport;
  QString profile;
  if (instanceSmoke) profile = qEnvironmentVariable("AOIDE_INSTANCE_SMOKE_PROFILE");
  const bool smokePeer = instanceSmoke && !profile.isEmpty();
  if (profile.isEmpty() && (smoke || instanceSmoke)) {
    smokeSupport = std::make_unique<QTemporaryDir>();
    if (!smokeSupport->isValid()) return 1;
    profile = smokeSupport->path();
  }
  if (profile.isEmpty()) profile = aoide::aoideSupportDirectory();

  aoide::SingleInstance instance;
  if (!diagnostic || instanceSmoke) {
    const auto result = instance.start(profile, launchFiles(args) + app.queuedFileOpens());
    if (result == aoide::SingleInstance::Result::forwarded) return 0;
    if (result == aoide::SingleInstance::Result::error || smokePeer) {
      const QString message = instance.errorString();
      std::fprintf(stderr, "Aoide could not open the player: %s\n", qPrintable(message));
      if (!instanceSmoke) QMessageBox::critical(nullptr, QStringLiteral("Could not open Aoide"), message);
      return 1;
    }
  }
  aoide::AoideSession session(profile);

  HostShell hostShell(smokeEmbedded ? aoide::PanelPresentation::embedded :
                      aoide::panelPresentationFor(QGuiApplication::platformName()));
  session.setShell(&hostShell);

  std::vector<HostWindow*> windows;
  std::vector<std::unique_ptr<HostWindow>> ownedWindows;
  windows.reserve(aoide::kPanelCount);
  aoide::PanelWindows panels;
  for (const aoide::WindowSpec& spec : aoide::windowSpecs()) {
    ownedWindows.push_back(std::make_unique<HostWindow>(spec, &hostShell));
    auto* window = ownedWindows.back().get();
    hostShell.preparePanel(window, spec.id == aoide::WindowId::main);
    windows.push_back(window);
    panels.set(spec.id, window);
  }
  HostWindow* mainWindow = panels[aoide::WindowId::main];
  session.setWindows(panels);
  hostShell.setPrimaryPanel(mainWindow);
  mainWindow->setQuitConfirmer([&]() {
    if (qEnvironmentVariable("AOIDE_AUTO_QUIT") == QLatin1String("1")) return true;
    if (!session.confirmQuit()) return true;
    const auto answer = QMessageBox::question(&hostShell, QStringLiteral("Quit Aoide"),
                                              QStringLiteral("Quit Aoide?"));
    return answer == QMessageBox::Yes;
  });

  // Sizes the panels from the step the session took, which is not always the
  // step it was handed: the layout refuses one the display's work area cannot
  // hold. Pushing the requested step here instead would scale every panel's
  // chrome while the layout stayed at the size it kept, which reads as the
  // panels having drifted out of their own frames.
  auto applyZoom = [&](qreal requested) {
    session.setZoomPercent(requested);
    const qreal taken = session.zoomPercent();
    for (HostWindow* window : windows) window->setZoomPercent(taken);
  };

  SnapshotMeter snapshots;
  auto refresh = [&]() {
    QElapsedTimer clock;
    clock.start();
    const aoide::SessionView view = session.view();
    snapshots.nanos += clock.nsecsElapsed();
    snapshots.builds += 1;
    for (HostWindow* window : windows) window->setSessionView(view);
  };

  QObject::connect(&session, &aoide::AoideSession::chromeChanged, mainWindow, refresh);
  QObject::connect(&session, &aoide::AoideSession::mainChromeChanged, mainWindow, [&]() {
    mainWindow->applyLiveReadouts(session.mainLive());
  });
  QObject::connect(&session, &aoide::AoideSession::zoomChanged, mainWindow, [&](qreal z) {
    for (HostWindow* window : windows) window->setZoomPercent(z);
  });
  QObject::connect(&session, &aoide::AoideSession::requestShow, mainWindow, [&](aoide::WindowId id) {
    if (HostWindow* w = panels[id]) {
      w->show();
      w->raise();
    }
    refresh();
  });
  QObject::connect(&session, &aoide::AoideSession::requestHide, mainWindow, [&](aoide::WindowId id) {
    // Main is the host's reason to exist and cannot be hidden; the layout says
    // so too, so a request naming it is one nothing should have sent.
    if (id != aoide::WindowId::main) {
      if (HostWindow* w = panels[id]) w->hide();
    }
    refresh();
  });
  QObject::connect(&session, &aoide::AoideSession::requestRaise, mainWindow, [&](aoide::WindowId id) {
    if (HostWindow* w = panels[id]) w->raise();
  });

  for (HostWindow* window : windows) {
    // The session is asked for the step rather than told the next rung of the
    // ladder: at either end, and at a step the work area cannot hold, there is
    // no step to take and the press does nothing at all. Handing over a rung
    // that will be refused would work too, but it makes the button's dead
    // presses look like a bug in the setter rather than the absence of a step.
    QObject::connect(window, &HostWindow::zoomOutRequested, mainWindow, [&]() {
      if (const std::optional<qreal> step = session.zoomStepDown()) applyZoom(*step);
    });
    QObject::connect(window, &HostWindow::zoomInRequested, mainWindow, [&]() {
      if (const std::optional<qreal> step = session.zoomStepUp()) applyZoom(*step);
    });
    QObject::connect(window, &HostWindow::chromePressed, mainWindow,
                     [&, window](aoide::ChromeHit hit, Qt::KeyboardModifiers mods, QPoint logical) {
                       session.handleHit(window->id(), hit, mods, logical);
                     });
    QObject::connect(window, &HostWindow::chromeDragged, mainWindow,
                     [&, window](aoide::ChromeHit hit, QPoint logical) {
                       session.handleDrag(window->id(), hit, logical);
                     });
    QObject::connect(window, &HostWindow::chromeReleased, &session, &aoide::AoideSession::handleRelease);
    QObject::connect(window, &HostWindow::wheelScrolled, mainWindow,
                     [&, window](int d, QPoint logical) {
                       session.handleWheel(window->id(), d, logical);
                     });
    QObject::connect(window, &HostWindow::nativeMoved, mainWindow,
                     [&, window](QPoint pos) { session.windowMoved(window->id(), pos); });
    QObject::connect(window, &HostWindow::titleDragStarted, mainWindow,
                     [&, window](QPoint press) { session.titleDragBegan(window->id(), press); });
    QObject::connect(window, &HostWindow::titleDragged, mainWindow,
                     [&, window](QPoint pos) { session.titleDragged(window->id(), pos); });
    QObject::connect(window, &HostWindow::titleDragFinished, mainWindow,
                     [&, window](QPoint pos, Qt::KeyboardModifiers mods) {
                       session.titleDragEnded(window->id(), pos, mods);
                     });
    QObject::connect(window, &HostWindow::titleDragInterrupted, mainWindow,
                     [&, window]() { session.titleDragInterrupted(window->id()); });
    QObject::connect(window, &HostWindow::nativeResized, mainWindow,
                     [&, window](QRect nativeRect) {
                       if (window->id() == aoide::WindowId::playlist) {
                         session.playlistResized(nativeRect);
                       }
                     });
    QObject::connect(window, &HostWindow::filesDropped, mainWindow, [&](const QStringList& paths) {
      session.applyDroppedPaths(paths, false);
    });
    QObject::connect(window, &HostWindow::extraHidden, mainWindow, [&, window]() {
      session.extraClosed(window->id());
      refresh();
    });
    QObject::connect(window, &HostWindow::extraMapped, mainWindow, [&, window]() {
      session.extraWasMapped(window->id());
    });
    QObject::connect(window, &HostWindow::shadedChanged, mainWindow,
                     [&, window](bool shaded) { session.setShaded(window->id(), shaded); });
    QObject::connect(window, &HostWindow::trackActivated, mainWindow,
                     [&](int index) { session.playTrackAt(index); });
    QObject::connect(window, &HostWindow::collectionRowActivated, mainWindow,
                     [&](int index) { session.renameCollectionRow(index); });
  }

  QObject::connect(mainWindow, &HostWindow::aboutToQuit, mainWindow, [&]() { session.persistNow(); });
  app.setQuitHandler([&]() { return mainWindow->close(); });
  QObject::connect(&hostShell, &HostShell::minimizedChanged, mainWindow,
                   [&](bool minimized) { session.mainMinimized(minimized); });
  QObject::connect(&hostShell, &HostShell::activated, mainWindow, [&]() { session.mainActivated(); });
  QObject::connect(&hostShell, &HostShell::primaryMoved, mainWindow, [&](QPoint position) {
    session.windowMoved(aoide::WindowId::main, position);
  });

  auto addAppShortcut = [&](const QKeySequence& seq, auto fn) {
    auto* sc = new QShortcut(seq, &hostShell);
    sc->setContext(Qt::ApplicationShortcut);
    QObject::connect(sc, &QShortcut::activated, &hostShell, fn);
  };
  // Space and the play media key toggle. The chrome has separate Play and Pause
  // faces, so routing these at Kind::play only ever started playback.
  addAppShortcut(QKeySequence(Qt::Key_Space), [&]() { session.togglePlayPause(); });
  addAppShortcut(QKeySequence::SelectAll, [&]() { session.selectAllTracks(); });
  addAppShortcut(QKeySequence::Delete, [&]() { session.removeSelectedTracks(); });
  addAppShortcut(QKeySequence(Qt::Key_Backspace), [&]() { session.removeSelectedTracks(); });
  addAppShortcut(QKeySequence(Qt::Key_MediaPlay), [&]() { session.togglePlayPause(); });
  addAppShortcut(QKeySequence(Qt::Key_MediaTogglePlayPause),
                 [&]() { session.togglePlayPause(); });
  addAppShortcut(QKeySequence(Qt::Key_MediaPause), [&]() { session.togglePlayPause(); });
  addAppShortcut(QKeySequence(Qt::Key_MediaStop), [&]() {
    session.handleHit(aoide::WindowId::main, {aoide::ChromeHit::Kind::stop, -1, {}},
                      Qt::NoModifier, {});
  });
  addAppShortcut(QKeySequence(Qt::Key_MediaNext), [&]() {
    session.handleHit(aoide::WindowId::main, {aoide::ChromeHit::Kind::next, -1, {}},
                      Qt::NoModifier, {});
  });
  addAppShortcut(QKeySequence(Qt::Key_MediaPrevious), [&]() {
    session.handleHit(aoide::WindowId::main, {aoide::ChromeHit::Kind::prev, -1, {}},
                      Qt::NoModifier, {});
  });

#ifdef Q_OS_MACOS
  auto* menuBar = new QMenuBar;
  menuBar->setNativeMenuBar(true);
  auto* appMenu = menuBar->addMenu(QStringLiteral("Aoide"));
  auto* aboutAction = appMenu->addAction(QStringLiteral("About Aoide"));
  aboutAction->setMenuRole(QAction::AboutRole);
  QObject::connect(aboutAction, &QAction::triggered, &hostShell, [&]() {
    session.setWindowVisible(aoide::WindowId::about, true);
  });
  auto* settingsAction = appMenu->addAction(QStringLiteral("Settings…"));
  settingsAction->setMenuRole(QAction::PreferencesRole);
  QObject::connect(settingsAction, &QAction::triggered, &hostShell, [&]() {
    session.setWindowVisible(aoide::WindowId::settings, true);
  });
  auto* quitAction = appMenu->addAction(QStringLiteral("Quit Aoide"));
  quitAction->setMenuRole(QAction::QuitRole);
  // Cmd+Q must take the same confirmer as the chrome close box; the role
  // action would otherwise quit without asking.
  QObject::connect(quitAction, &QAction::triggered, &hostShell, [&]() { mainWindow->close(); });
#endif

  app.startSession(session, args);
  applyZoom(session.zoomPercent());
  refresh();

  hostShell.show();
  session.reapplyWindowFrames();

  instance.setHandler([&](const QStringList& paths) {
    if (hostShell.isMinimized()) hostShell.setWindowState(hostShell.windowState() & ~Qt::WindowMinimized);
    hostShell.bringPanelsForward();
    hostShell.activateWindow();
    if (!paths.isEmpty()) session.openRequestedFiles(paths);
  });
  if (smoke || instanceSmoke) {
    QTimer::singleShot(0, &app, [&]() {
      const int result = instanceSmoke ? smokeSingleInstance(session, hostShell, profile)
                                       : smokeWindows(session, hostShell, panels);
      QCoreApplication::exit(result);
    });
    const int result = app.exec();
    session.detachWindows();
    return result;
  }
  if (dragBench.on) {
    return runDragBench(dragBench, session, hostShell, windows, snapshots);
  }
  if (invalidateBench) {
    return runInvalidateBench(benchTracks, 20, session, windows, snapshots);
  }

  if (qEnvironmentVariable("AOIDE_AUTO_QUIT") == QLatin1String("1")) {
    session.persistNow();
    QTimer::singleShot(0, &app, &QCoreApplication::quit);
  }

  const int rc = app.exec();
  session.detachWindows();
  return rc;
}
