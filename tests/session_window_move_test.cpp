#include "aoide_fonts.h"
#include "host_shell_window.h"
#include "host_window.h"
#include "panel_registry.h"
#include "persist.h"
#include "playlist_groups_window.h"
#include "session.h"

#include <QApplication>
#include <QCoreApplication>
#include <QEventLoop>
#include <QMouseEvent>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <memory>
#include <vector>

namespace {

// Fake only monitor discovery. The session still moves the real native panel
// widgets through HostShell, including their synchronous and queued events.
class MonitorSession : public aoide::AoideSession {
 public:
  MonitorSession(QString supportDirectory, int rightHeight)
      : AoideSession(std::move(supportDirectory)), rightHeight_(rightHeight) {}
  void disconnectRightMonitor() { rightHeight_ = 0; }

 private:
  QRect monitorAt(QPoint grab) const override {
    if (leftScreen().contains(grab)) return leftScreen();
    if (rightScreen().contains(grab)) return rightScreen();
    return {};
  }

  QRect hostRect() const override { return leftScreen().united(rightScreen()); }

  QRect workAreaFor(QRect panel) const override {
    return rightScreen().contains(panel.center()) ? rightWork() : leftWork();
  }

  QRect spanningWorkAreaFor(QRect cluster) const override {
    QRect work;
    if (leftScreen().intersects(cluster)) work = leftWork();
    if (rightScreen().intersects(cluster)) work = work.united(rightWork());
    return work;
  }

  QVector<QRect> workAreas() const override {
    return rightHeight_ ? QVector<QRect>{leftWork(), rightWork()} : QVector<QRect>{leftWork()};
  }

  static QRect leftScreen() { return QRect(0, 0, 1920, 1200); }
  QRect rightScreen() const { return rightHeight_ ? QRect(1920, 0, 2560, rightHeight_) : QRect(); }
  static QRect leftWork() { return QRect(0, 25, 1920, 1175); }
  QRect rightWork() const { return QRect(1920, 25, 2560, rightHeight_ - 25); }
  int rightHeight_;
};

struct NativePanels {
  NativePanels(const QString& support, qreal zoom, int rightHeight)
      : session(support, rightHeight) {
    for (const auto& spec : aoide::windowSpecs()) {
      windows.push_back(std::make_unique<HostWindow>(spec, &shell));
      HostWindow* window = windows.back().get();
      shell.preparePanel(window, spec.id == aoide::WindowId::main);
      window->setZoomPercent(zoom);
      panels.set(spec.id, window);
    }
    session.setShell(&shell);
    session.setWindows(panels);
    for (const auto& owned : windows) {
      HostWindow* window = owned.get();
      const auto id = window->id();
      QObject::connect(window, &HostWindow::nativeMoved, &session,
                       [this, id](QPoint p) { session.windowMoved(id, p); });
      QObject::connect(window, &HostWindow::titleDragStarted, &session,
                       [this, id](QPoint grab) { session.titleDragBegan(id, grab); });
      QObject::connect(window, &HostWindow::titleDragged, &session,
                       [this, id](QPoint p) { session.titleDragged(id, p); });
      QObject::connect(window, &HostWindow::titleDragFinished, &session,
                       [this, id](QPoint p, Qt::KeyboardModifiers mods) {
                         session.titleDragEnded(id, p, mods);
                       });
      QObject::connect(window, &HostWindow::titleDragInterrupted, &session,
                       [this, id]() { session.titleDragInterrupted(id); });
      if (id == aoide::WindowId::playlist) {
        QObject::connect(window, &HostWindow::nativeResized, &session,
                         &aoide::AoideSession::playlistResized);
      }
      QObject::connect(window, &HostWindow::extraMapped, &session,
                       [this, id]() { session.extraWasMapped(id); });
      window->setSessionView(session.view());
    }
    QObject::connect(&shell, &HostShell::primaryMoved, &session, [this](QPoint p) {
      session.windowMoved(aoide::WindowId::main, p);
    });
    session.reapplyWindowFrames();
    QCoreApplication::processEvents();
  }

  HostShell shell{aoide::PanelPresentation::nativeWindows};
  std::vector<std::unique_ptr<HostWindow>> windows;
  aoide::PanelWindows panels;
  // The session must release its references before its widgets go away.
  MonitorSession session;
};

class TitleDrag {
 public:
  explicit TitleDrag(HostWindow* panel, QPoint local = {100, 10})
      : panel_(panel), grab_(panel->mapToGlobal(local)) {
    send(QEvent::MouseButtonPress, {}, Qt::LeftButton, Qt::LeftButton);
  }
  void move(QPoint delta) {
    delta_ = delta;
    send(QEvent::MouseMove, delta, Qt::NoButton, Qt::LeftButton);
  }
  void release() { releaseAt(delta_); }
  void releaseRightWhileHoldingLeft() {
    send(QEvent::MouseButtonRelease, delta_, Qt::RightButton, Qt::LeftButton);
  }
  void releaseAt(QPoint delta, Qt::KeyboardModifiers mods = {}) {
    send(QEvent::MouseButtonRelease, delta, Qt::LeftButton, Qt::NoButton, mods);
  }

 private:
  void send(QEvent::Type type, QPoint delta, Qt::MouseButton button, Qt::MouseButtons buttons,
            Qt::KeyboardModifiers mods = {}) {
    const QPoint global = grab_ + delta;
    QMouseEvent event(type, QPointF(panel_->mapFromGlobal(global)), QPointF(global),
                      button, buttons, mods);
    QCoreApplication::sendEvent(panel_, &event);
  }
  HostWindow* panel_;
  QPoint grab_;
  QPoint delta_;
};

void dragTo(HostWindow* panel, QPoint position) {
  const QPoint delta = position - panel->nativeTopLeft();
  TitleDrag drag(panel);
  drag.move(delta);
  drag.release();
}

}  // namespace

class SessionWindowMoveTest : public QObject {
  Q_OBJECT

 private slots:
  void zoomButtonReflectsTheDestinationDisplay();
  void aMainTitleDragCarriesSnappedNativeWindowsAcrossMonitors_data();
  void aMainTitleDragCarriesSnappedNativeWindowsAcrossMonitors();
  void dragMembershipIsFixedUntilRelease();
  void losingTheActiveDragRecoversTheRemainingDesktop_data();
  void losingTheActiveDragRecoversTheRemainingDesktop();
  void playlistGroupsEditorTravelsOnlyFromTheStartingMonitor();
  void aClosedPanelCanReopenAfterItsMonitorIsDisconnected();
  void aStrandedPanelReopensOnTheDisplayHoldingThePlayerTitle();
  void aStraddlingPlayerUsesTheGrabPoint_data();
  void aStraddlingPlayerUsesTheGrabPoint();
  void onlyAnUnreachableTitleIsRecoveredAfterTheDrop();
  void playlistSnapsOnlyOnAnUnmodifiedDropNearThePlayer();
};

void SessionWindowMoveTest::zoomButtonReflectsTheDestinationDisplay() {
  aoide::loadAoideFonts();
  using aoide::WindowId;
  QTemporaryDir support;
  aoide::AoideSettings settings;
  settings.equalizer.visible = false;
  settings.playlist.visible = false;
  settings.zoomPercent = 75;
  QVERIFY(aoide::SupportStore(support.path()).writeSettings(settings));
  const auto spec = aoide::windowSpecs()[aoide::panelIndex(WindowId::main)];
  HostWindow main(spec);
  MonitorSession session(support.path(), 300);
  aoide::PanelWindows panels;
  panels.set(WindowId::main, &main);
  session.setWindows(panels);
  main.setZoomPercent(settings.zoomPercent);
  session.reapplyWindowFrames();
  main.setSessionView(session.view());
  QVERIFY(session.zoomStepUp().has_value());
  const QRect button = main.widgetRectFromLogical(
      aoide::TitleChromeLayout::forWindow(WindowId::main, spec.logicalSize).zoomIn);
  const QImage enabled = main.grab(button).toImage();
  main.move(2100, 25);
  session.windowMoved(WindowId::main, main.nativeTopLeft());
  QVERIFY(!session.zoomStepUp().has_value());
  const QImage afterCrossing = main.grab(button).toImage();
  main.setSessionView(session.view());
  const QImage disabled = main.grab(button).toImage();
  QVERIFY(enabled != disabled);
  QCOMPARE(afterCrossing, disabled);
  session.detachWindows();
}

void SessionWindowMoveTest::aMainTitleDragCarriesSnappedNativeWindowsAcrossMonitors_data() {
  QTest::addColumn<int>("rightHeight");
  QTest::addColumn<int>("startY");
  QTest::newRow("taller-destination") << 1440 << 100;
  QTest::newRow("shorter-destination") << 900 << 300;
}

void SessionWindowMoveTest::aMainTitleDragCarriesSnappedNativeWindowsAcrossMonitors() {
  using aoide::WindowId;
  QFETCH(int, rightHeight);
  QFETCH(int, startY);
  QTemporaryDir support;
  QVERIFY(support.isValid());
  aoide::SupportStore store(support.path());
  aoide::AoideSettings settings;
  settings.zoomPercent = 100;
  settings.main = {true, false, 0, double(startY), {}, {}};
  settings.equalizer = {true, false, 0, double(startY + 348), {}, {}};
  settings.playlist = {true, false, 825, double(startY), 1073.0, 696.0};
  settings.dockEdges = {
      {WindowId::equalizer, WindowId::main, aoide::DockSide::top},
      {WindowId::equalizer, WindowId::main, aoide::DockSide::left},
      {WindowId::playlist, WindowId::main, aoide::DockSide::top},
      {WindowId::playlist, WindowId::main, aoide::DockSide::left},
  };
  QVERIFY(store.writeSettings(settings));
  aoide::loadAoideFonts();

  NativePanels desktop(support.path(), settings.zoomPercent, rightHeight);
  auto& panels = desktop.panels;
  auto& session = desktop.session;

  HostWindow* main = panels[WindowId::main];
  HostWindow* eq = panels[WindowId::equalizer];
  HostWindow* playlist = panels[WindowId::playlist];
  QVERIFY(QTest::qWaitForWindowExposed(&desktop.shell));
  QVERIFY(QTest::qWaitForWindowExposed(eq));
  QVERIFY(QTest::qWaitForWindowExposed(playlist));
  QVERIFY(eq->isWindow());
  QVERIFY(playlist->isWindow());
  session.persistNow();
  const aoide::AoideSettings snapped = store.readSettings();
  QCOMPARE(snapped.dockEdges.size(), settings.dockEdges.size());
  for (qsizetype i = 0; i < settings.dockEdges.size(); ++i) {
    QCOMPARE(snapped.dockEdges[i].a, settings.dockEdges[i].a);
    QCOMPARE(snapped.dockEdges[i].b, settings.dockEdges[i].b);
    QCOMPARE(snapped.dockEdges[i].side, settings.dockEdges[i].side);
  }
  QCOMPARE(main->nativeTopLeft(), QPoint(0, startY));
  QCOMPARE(eq->nativeTopLeft() - main->nativeTopLeft(), QPoint(0, 348));
  QCOMPARE(playlist->nativeTopLeft() - main->nativeTopLeft(), QPoint(825, 0));
  QCOMPARE(main->size(), QSize(825, 348));
  QCOMPARE(eq->size(), QSize(825, 348));
  QCOMPARE(playlist->size(), QSize(1073, 696));

  QSignalSpy started(main, &HostWindow::titleDragStarted);
  QSignalSpy finished(main, &HostWindow::titleDragFinished);
  TitleDrag drag(main);
  QCOMPARE(started.count(), 1);

  // The first move already straddles the boundary: the playlist's centre is
  // still on the left display while its right edge is on the right display.
  // Continue until the whole arrangement crosses, then take the same path back.
  for (int x : {100, 400, 900, 1400, 1900, 2200, 1900, 1400, 900, 400, 0}) {
    drag.move(QPoint(x, 0));
    for (int phase = 0; phase < 3; ++phase) {
      if (phase != 0) QTest::qWait(1);
      if (phase == 2) {
        // Native movement can acknowledge a placement after its synchronous
        // guard has ended. A position already applied by the cluster drag must
        // not become a new, individually clamped playlist drag.
        emit playlist->nativeMoved(playlist->nativeTopLeft());
        QCoreApplication::processEvents(QEventLoop::AllEvents);
      }
      QCOMPARE(main->nativeTopLeft(), QPoint(x, startY));
      QCOMPARE(eq->nativeTopLeft() - main->nativeTopLeft(), QPoint(0, 348));
      QCOMPARE(playlist->nativeTopLeft() - main->nativeTopLeft(), QPoint(825, 0));
      QCOMPARE(main->size(), QSize(825, 348));
      QCOMPARE(eq->size(), QSize(825, 348));
      QCOMPARE(playlist->size(), QSize(1073, 696));
    }
  }

  drag.release();
  QCoreApplication::processEvents(QEventLoop::AllEvents);
  QCOMPARE(finished.count(), 1);
  QCOMPARE(main->nativeTopLeft(), QPoint(0, startY));
  QCOMPARE(eq->nativeTopLeft(), QPoint(0, startY + 348));
  QCOMPARE(playlist->nativeTopLeft(), QPoint(825, startY));
  QCOMPARE(playlist->size(), QSize(1073, 696));

  session.persistNow();
  const aoide::AoideSettings saved = store.readSettings();
  QCOMPARE(saved.dockEdges.size(), settings.dockEdges.size());
  for (qsizetype i = 0; i < settings.dockEdges.size(); ++i) {
    QCOMPARE(saved.dockEdges[i].a, settings.dockEdges[i].a);
    QCOMPARE(saved.dockEdges[i].b, settings.dockEdges[i].b);
    QCOMPARE(saved.dockEdges[i].side, settings.dockEdges[i].side);
  }
  QVERIFY(saved.playlist.width.has_value());
  QVERIFY(saved.playlist.height.has_value());
  QCOMPARE(*saved.playlist.width, *settings.playlist.width);
  QCOMPARE(*saved.playlist.height, *settings.playlist.height);

  connect(&session, &aoide::AoideSession::zoomChanged, &session, [&](qreal zoom) {
    for (const auto& window : desktop.windows) window->setZoomPercent(zoom);
  });
  const QPoint anchor(2200, 100);
  TitleDrag secondDrag(main);
  secondDrag.move(anchor - main->nativeTopLeft());
  secondDrag.release();
  for (qreal zoom : {75.0, 62.5, 75.0, 100.0}) {
    session.setZoomPercent(zoom);
    QCoreApplication::processEvents(QEventLoop::AllEvents);
    QCOMPARE(main->nativeTopLeft(), anchor);
    QCOMPARE(eq->nativeTopLeft(), anchor + QPoint(0, qRound(348 * zoom / 100)));
    QCOMPARE(playlist->nativeTopLeft(), anchor + QPoint(qRound(825 * zoom / 100), 0));
    QCOMPARE(playlist->size(), aoide::zoomed(QSize(1073, 696), zoom));
  }
  session.persistNow();
  const auto zoomed = store.readSettings();
  QCOMPARE(zoomed.dockEdges.size(), saved.dockEdges.size());
  QCOMPARE(zoomed.playlist.width, saved.playlist.width);
  QCOMPARE(zoomed.playlist.height, saved.playlist.height);
  session.detachWindows();
}

void SessionWindowMoveTest::dragMembershipIsFixedUntilRelease() {
  using aoide::WindowId;
  QTemporaryDir support;
  aoide::AoideSettings settings;
  settings.zoomPercent = 100;
  settings.dockSnapStrength = aoide::DockSnapStrength::off;
  settings.trackInfo.visible = true;
  settings.about = {false, false, 500, 680, {}, {}};
  QVERIFY(aoide::SupportStore(support.path()).writeSettings(settings));
  NativePanels desktop(support.path(), 100, 1200);
  auto* main = desktop.panels[WindowId::main];
  auto* eq = desktop.panels[WindowId::equalizer];
  auto* pl = desktop.panels[WindowId::playlist];
  auto* info = desktop.panels[WindowId::trackInfo];
  const QPoint player(300, 110), parked(2400, 110), straddling(1096, 640), companion(100, 570);
  dragTo(main, player);
  dragTo(eq, straddling);
  dragTo(pl, parked);
  dragTo(info, companion);
  QCOMPARE(QRect(eq->nativeTopLeft(), eq->size()).right(), 1920);  // One pixel on B.

  TitleDrag first(main);
  first.move({35, 0});
  first.releaseRightWhileHoldingLeft();
  for (int dx : {2100, 0, 2100}) {
    first.move({dx, 0});
    QCOMPARE(main->nativeTopLeft(), player + QPoint(dx, 0));
    QCOMPARE(info->nativeTopLeft(), companion + QPoint(dx, 0));
    QCOMPARE(eq->nativeTopLeft(), straddling);
    QCOMPARE(pl->nativeTopLeft(), parked);
  }
  first.release();
  desktop.session.reapplyWindowFrames();
  QCOMPARE(main->nativeTopLeft(), parked);
  QCOMPARE(pl->nativeTopLeft(), parked);  // The player can land directly on the parked PL.

  TitleDrag second(main);
  second.move({60, 40});
  second.release();
  QCOMPARE(main->nativeTopLeft(), QPoint(2460, 150));
  QCOMPARE(pl->nativeTopLeft(), QPoint(2460, 150));
  QCOMPARE(info->nativeTopLeft(), QPoint(2260, 610));
  QCOMPARE(eq->nativeTopLeft(), straddling);
  desktop.session.setWindowVisible(WindowId::about, true);
  QCOMPARE(desktop.panels[WindowId::about]->nativeTopLeft(), QPoint(500, 680));
}

void SessionWindowMoveTest::losingTheActiveDragRecoversTheRemainingDesktop_data() {
  QTest::addColumn<bool>("closeSource");
  QTest::newRow("mouse grab lost") << false;
  QTest::newRow("dragged panel closed") << true;
}

void SessionWindowMoveTest::losingTheActiveDragRecoversTheRemainingDesktop() {
  using aoide::WindowId;
  QFETCH(bool, closeSource);
  QTemporaryDir support;
  aoide::AoideSettings settings;
  settings.zoomPercent = 100;
  settings.playlist.visible = false;
  QVERIFY(aoide::SupportStore(support.path()).writeSettings(settings));
  NativePanels desktop(support.path(), 100, 1200);
  auto* main = desktop.panels[WindowId::main];
  auto* eq = desktop.panels[WindowId::equalizer];
  dragTo(main, {2100, 100});
  dragTo(eq, {2200, 540});
  TitleDrag drag(eq);
  drag.move({100, 0});
  QCOMPARE(eq->nativeTopLeft(), QPoint(2300, 540));
  desktop.session.disconnectRightMonitor();
  emit desktop.shell.desktopGeometryChanged();
  QCOMPARE(main->nativeTopLeft(), QPoint(2100, 100));  // Recovery waits for the gesture.
  if (closeSource) {
    desktop.session.setWindowVisible(WindowId::equalizer, false);
    QVERIFY(eq->isHidden());
  } else {
    QEvent ungrab(QEvent::UngrabMouse);
    QCoreApplication::sendEvent(eq, &ungrab);
  }
  QTRY_VERIFY(main->nativeTopLeft().x() < 1920);
  desktop.shell.move(80, 100);
  desktop.session.reapplyWindowFrames();
  QCOMPARE(main->nativeTopLeft(), QPoint(80, 100));
}

void SessionWindowMoveTest::playlistGroupsEditorTravelsOnlyFromTheStartingMonitor() {
  using aoide::WindowId;
  QTemporaryDir support;
  aoide::AoideSettings settings;
  settings.zoomPercent = 100;
  QVERIFY(aoide::SupportStore(support.path()).writeSettings(settings));
  NativePanels desktop(support.path(), 100, 1200);
  auto* main = desktop.panels[WindowId::main];
  dragTo(main, {200, 100});
  QTimer::singleShot(0, &desktop.shell, [] {
    if (QWidget* menu = QApplication::activePopupWidget()) {
      // Manage groups is the last row in the playlist's Groups menu.
      QTest::mouseClick(menu, Qt::LeftButton, {}, QPoint(35, menu->height() - 15));
    }
  });
  aoide::ChromeHit groupsHit;
  groupsHit.kind = aoide::ChromeHit::Kind::plGroups;
  desktop.session.handleHit(WindowId::playlist, groupsHit, {}, {});
  aoide::PlaylistGroupsWindow* groups = nullptr;
  for (QWidget* window : QApplication::topLevelWidgets()) {
    if ((groups = qobject_cast<aoide::PlaylistGroupsWindow*>(window))) break;
  }
  QVERIFY(groups && groups->isVisible());
  groups->move(400, 500);
  dragTo(main, {2300, 100});
  QCOMPARE(groups->mapToGlobal(QPoint()), QPoint(2500, 500));
  groups->move(400, 500);
  dragTo(main, {2350, 130});
  QCOMPARE(groups->mapToGlobal(QPoint()), QPoint(400, 500));
}

void SessionWindowMoveTest::aClosedPanelCanReopenAfterItsMonitorIsDisconnected() {
  using aoide::WindowId;
  QTemporaryDir support;
  aoide::AoideSettings settings;
  settings.zoomPercent = 100;
  settings.about = {false, false, 2600, 400, {}, {}};
  QVERIFY(aoide::SupportStore(support.path()).writeSettings(settings));
  NativePanels desktop(support.path(), 100, 1200);
  desktop.session.setWindowVisible(WindowId::about, true);
  HostWindow* about = desktop.panels[WindowId::about];
  QCOMPARE(about->nativeTopLeft(), QPoint(2600, 400));
  desktop.session.setWindowVisible(WindowId::about, false);
  desktop.session.disconnectRightMonitor();
  emit desktop.shell.desktopGeometryChanged();
  desktop.session.setWindowVisible(WindowId::about, true);
  QVERIFY(about->isVisible());
  const auto title = aoide::TitleChromeLayout::forWindow(WindowId::about, about->size());
  const QRect handle(about->nativeTopLeft(), QSize(title.dragRight, title.titleBar.height()));
  const QRect reachable = handle.intersected(QRect(0, 25, 1920, 1175));
  QVERIFY(reachable.width() >= 10 && reachable.height() >= 10);
}

void SessionWindowMoveTest::aStraddlingPlayerUsesTheGrabPoint_data() {
  QTest::addColumn<QPoint>("grab");
  QTest::addColumn<bool>("onLeft");
  QTest::newRow("left portion of player title") << QPoint(40, 10) << true;
  QTest::newRow("right portion of same title") << QPoint(300, 10) << false;
}

void SessionWindowMoveTest::aStraddlingPlayerUsesTheGrabPoint() {
  using aoide::WindowId;
  QFETCH(QPoint, grab);
  QFETCH(bool, onLeft);
  QTemporaryDir support;
  aoide::AoideSettings settings;
  settings.zoomPercent = 100;
  settings.dockSnapStrength = aoide::DockSnapStrength::off;
  QVERIFY(aoide::SupportStore(support.path()).writeSettings(settings));
  NativePanels desktop(support.path(), 100, 1200);
  auto* main = desktop.panels[WindowId::main];
  auto* eq = desktop.panels[WindowId::equalizer];
  auto* pl = desktop.panels[WindowId::playlist];
  dragTo(main, {1750, 110});
  dragTo(eq, {500, 570});
  dragTo(pl, {2300, 410});
  TitleDrag drag(main, grab);
  drag.move({-30, 50});
  drag.release();
  QCOMPARE(main->nativeTopLeft(), QPoint(1720, 160));
  QCOMPARE(eq->nativeTopLeft(), onLeft ? QPoint(470, 620) : QPoint(500, 570));
  QCOMPARE(pl->nativeTopLeft(), onLeft ? QPoint(2300, 410) : QPoint(2270, 460));
}

void SessionWindowMoveTest::onlyAnUnreachableTitleIsRecoveredAfterTheDrop() {
  using aoide::WindowId;
  QTemporaryDir support;
  aoide::AoideSettings settings;
  settings.zoomPercent = 100;
  settings.dockSnapStrength = aoide::DockSnapStrength::off;
  QVERIFY(aoide::SupportStore(support.path()).writeSettings(settings));
  NativePanels desktop(support.path(), 100, 600);
  auto* main = desktop.panels[WindowId::main];
  auto* eq = desktop.panels[WindowId::equalizer];
  auto* pl = desktop.panels[WindowId::playlist];
  dragTo(main, {0, 100});
  dragTo(eq, {100, 800});
  dragTo(pl, {825, 120});
  const QSize playlistSize = pl->size();

  TitleDrag drag(main);
  drag.move({2200, 0});
  QCOMPARE(eq->nativeTopLeft(), QPoint(2300, 800));  // Still follows in the gap.
  QCOMPARE(pl->nativeTopLeft(), QPoint(3025, 120));
  drag.release();
  const QPoint recovered = eq->nativeTopLeft();
  QCOMPARE(recovered.x(), 2300);
  QVERIFY(recovered.y() < 600);
  QVERIFY(recovered.y() > 550);  // Only the title needs to come back onto the display.
  desktop.session.reapplyWindowFrames();
  QCoreApplication::processEvents();
  QCOMPARE(main->nativeTopLeft(), QPoint(2200, 100));
  QCOMPARE(eq->nativeTopLeft(), recovered);
  QCOMPARE(pl->nativeTopLeft(), QPoint(3025, 120));
  QCOMPARE(pl->size(), playlistSize);
}

void SessionWindowMoveTest::playlistSnapsOnlyOnAnUnmodifiedDropNearThePlayer() {
  using aoide::WindowId;
  QTemporaryDir support;
  aoide::AoideSettings settings;
  settings.zoomPercent = 100;
  QVERIFY(aoide::SupportStore(support.path()).writeSettings(settings));
  NativePanels desktop(support.path(), 100, 1200);
  auto* main = desktop.panels[WindowId::main];
  auto* eq = desktop.panels[WindowId::equalizer];
  auto* pl = desktop.panels[WindowId::playlist];
  dragTo(main, {100, 100});
  dragTo(eq, {100, 448});
  dragTo(pl, {104, 800});  // Four pixels below EQ, away from the player.
  QCOMPARE(pl->nativeTopLeft(), QPoint(104, 800));
  const QPoint nearMain(104, 452);
  TitleDrag shiftDrop(pl);
  shiftDrop.move(nearMain - QPoint(104, 800));
  shiftDrop.releaseAt(nearMain - QPoint(104, 800), Qt::ShiftModifier);
  QCOMPARE(pl->nativeTopLeft(), nearMain);
  TitleDrag snap(pl);
  snap.move({40, 0});
  // The release event can carry the last few pixels of the drag.
  snap.releaseAt({0, 2});
  QCOMPARE(pl->nativeTopLeft(), QPoint(100, 448));
  QCOMPARE(eq->nativeTopLeft(), QPoint(100, 448));
  QCOMPARE(main->nativeTopLeft(), QPoint(100, 100));
}

void SessionWindowMoveTest::aStrandedPanelReopensOnTheDisplayHoldingThePlayerTitle() {
  using aoide::WindowId;
  QTemporaryDir support;
  aoide::AoideSettings settings;
  settings.zoomPercent = 100;
  settings.about = {false, false, 5200, 300, {}, {}};  // A former third display.
  QVERIFY(aoide::SupportStore(support.path()).writeSettings(settings));
  NativePanels desktop(support.path(), 100, 1200);
  auto* main = desktop.panels[WindowId::main];
  dragTo(main, {4400, 100});  // Final 80px of the secondary display hold the player title.
  QCOMPARE(main->nativeTopLeft(), QPoint(4400, 100));
  desktop.session.setWindowVisible(WindowId::about, true);
  auto* about = desktop.panels[WindowId::about];
  QVERIFY(about->isVisible());
  QVERIFY(QRect(1920, 25, 2560, 1175).contains(about->nativeTopLeft()));
}

QTEST_MAIN(SessionWindowMoveTest)
#include "session_window_move_test.moc"
