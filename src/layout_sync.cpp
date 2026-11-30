#include "layout_sync.h"

#include "chrome_layout.h"
#include "host_shell.h"
#include "panel_registry.h"
#include "title_chrome.h"

#include <QRegion>
#include <QVector>
#include <cmath>
#include <utility>

namespace aoide {
namespace {

QVector<WindowId> allPanelIds() {
  QVector<WindowId> ids;
  ids.reserve(kPanelCount);
  for (const PanelSpec& panel : panelSpecs()) ids.push_back(panel.id);
  return ids;
}

DockSide oppositeSide(DockSide side) {
  switch (side) {
    case DockSide::left:
      return DockSide::right;
    case DockSide::right:
      return DockSide::left;
    case DockSide::top:
      return DockSide::bottom;
    case DockSide::bottom:
      return DockSide::top;
  }
  return DockSide::bottom;
}

QRect placedOnSide(QRect sibling, QRect keep, DockSide side) {
  switch (side) {
    case DockSide::right:
      return QRect(keep.x() + keep.width(), sibling.y(), sibling.width(), sibling.height());
    case DockSide::left:
      return QRect(keep.x() - sibling.width(), sibling.y(), sibling.width(), sibling.height());
    case DockSide::bottom:
      return QRect(sibling.x(), keep.y() + keep.height(), sibling.width(), sibling.height());
    case DockSide::top:
      return QRect(sibling.x(), keep.y() - sibling.height(), sibling.width(), sibling.height());
  }
  return sibling;
}

bool fullyInside(QRect panel, QRect bounds) {
  return !bounds.isEmpty() && clampRectToHost(panel, bounds) == panel;
}

QRect tryBeside(QRect sibling, QRect keep, QRect bounds, DockSide side) {
  QRect at = clampRectToHost(placedOnSide(sibling, keep, side), bounds);
  if (!at.intersects(keep) && fullyInside(at, bounds)) return at;
  return {};
}

QRect tryBesideShrunk(QRect sibling, QRect keep, QRect bounds, DockSide side, QSize minSize) {
  int w = sibling.width();
  int h = sibling.height();
  QRect at;
  switch (side) {
    case DockSide::right: {
      const int room = bounds.x() + bounds.width() - (keep.x() + keep.width());
      if (room < minSize.width()) return {};
      w = qMin(w, room);
      at = QRect(keep.x() + keep.width(), sibling.y(), w, h);
      break;
    }
    case DockSide::left: {
      const int room = keep.x() - bounds.x();
      if (room < minSize.width()) return {};
      w = qMin(w, room);
      at = QRect(keep.x() - w, sibling.y(), w, h);
      break;
    }
    case DockSide::bottom: {
      const int room = bounds.y() + bounds.height() - (keep.y() + keep.height());
      if (room < minSize.height()) return {};
      h = qMin(h, room);
      at = QRect(sibling.x(), keep.y() + keep.height(), w, h);
      break;
    }
    case DockSide::top: {
      const int room = keep.y() - bounds.y();
      if (room < minSize.height()) return {};
      h = qMin(h, room);
      at = QRect(sibling.x(), keep.y() - h, w, h);
      break;
    }
  }
  at = clampRectToHost(at, bounds);
  if (!at.intersects(keep) && fullyInside(at, bounds)) return at;
  return {};
}

QRect clearKeep(QRect sibling, QRect keep, QRect bounds, QSize minSize, bool mayShrink,
                DockSide prefer) {
  if (bounds.isEmpty() || !sibling.intersects(keep)) return sibling;
  DockSide sides[4] = {prefer, oppositeSide(prefer), DockSide::bottom, DockSide::right};
  if (prefer == DockSide::bottom || prefer == DockSide::top) {
    sides[2] = DockSide::right;
    sides[3] = DockSide::left;
  } else {
    sides[2] = DockSide::bottom;
    sides[3] = DockSide::top;
  }
  for (DockSide side : sides) {
    const QRect at = tryBeside(sibling, keep, bounds, side);
    if (!at.isNull()) return at;
  }
  if (!mayShrink) return sibling;
  for (DockSide side : sides) {
    const QRect at = tryBesideShrunk(sibling, keep, bounds, side, minSize);
    if (!at.isNull()) return at;
  }
  return sibling;
}

QSizeF clusterLogicalSizeAtPlaylistFloor(const DockingCoordinator& docking, QSize minL) {
  QRectF united;
  for (WindowId id : visibleClusterMembers(docking.layout())) {
    QRectF r = docking.rectFor(id);
    if (id == WindowId::playlist) {
      const QSizeF chosen = docking.logicalSize(id);
      const qreal h = docking.layout().playlist.shaded
                          ? chosen.height()
                          : qMin(qreal(minL.height()), chosen.height());
      r.setSize(QSizeF(qMin(qreal(minL.width()), chosen.width()), h));
    }
    united = united.united(r);
  }
  return united.size();
}

void shrinkPlaylistToFitWork(QVector<PanelPlacement>& panels, QRect work, QSize minNative) {
  if (work.isEmpty()) return;
  int playlistIndex = -1;
  QRect others;
  for (int i = 0; i < panels.size(); ++i) {
    if (!panels[i].visible) continue;
    if (panels[i].id == WindowId::playlist) {
      playlistIndex = i;
      continue;
    }
    // Only panels on this work area count. A neighbour on another display is
    // not pressure this screen's playlist has to absorb.
    if (work.intersects(panels[i].screen)) others = others.united(panels[i].screen);
  }
  if (playlistIndex < 0) return;
  PanelPlacement& playlist = panels[playlistIndex];
  // When the playlist is already parked past a sibling, shrinking into the
  // remaining work is what absorbs a zoom step. Moving it first would climb
  // onto the equalizer; a grip that is merely past the taskbar is a move,
  // not a shrink, and is handled after this.
  if (!others.isEmpty() && playlist.screen.left() >= others.right() + 1) {
    const int room = work.x() + work.width() - others.x() - others.width();
    if (room >= minNative.width() && playlist.screen.width() > room) {
      playlist.screen.setWidth(room);
    }
  }
  if (!others.isEmpty() && playlist.screen.top() >= others.bottom() + 1) {
    const int room = work.y() + work.height() - others.y() - others.height();
    if (room >= minNative.height() && playlist.screen.height() > room) {
      playlist.screen.setHeight(room);
    }
  }
}

void clearDockedSiblingsOfMain(QVector<PanelPlacement>& panels, QRect host, QSize playlistMin,
                               QRect work) {
  QRect main;
  for (const PanelPlacement& panel : panels) {
    if (panel.id == WindowId::main && panel.visible) main = panel.screen;
  }
  if (main.isEmpty()) return;
  for (PanelPlacement& panel : panels) {
    if (!panel.visible) continue;
    if (panel.id != WindowId::equalizer && panel.id != WindowId::playlist) continue;
    QRect bounds = host;
    if (panel.id == WindowId::playlist && !work.isEmpty()) bounds = work;
    const bool mayShrink = panel.id == WindowId::playlist;
    panel.screen = clearKeep(panel.screen, main, bounds, playlistMin, mayShrink,
                             panelSpec(panel.id).parkSide);
  }
}

}  // namespace

QRect draggableTitle(WindowId id, QRect frame, qreal zoomPercent) {
  const qreal zoom = zoomPercent / 100;
  const QSize logical(qRound(frame.width() / zoom), qRound(frame.height() / zoom));
  const auto title = TitleChromeLayout::forWindow(id, logical);
  return QRect(frame.topLeft(), QSize(qRound(title.dragRight * zoom),
                                     qRound(title.titleBar.height() * zoom)));
}

LayoutSync::LayoutSync(DockLayout layout, qreal zoomPercent)
    : docking_(std::move(layout)), zoomPercent_(zoomPercent) {}

void LayoutSync::setPlaylistMinLogical(QSize min) {
  playlistMinLogical_ = min;
  if (placedPlaylistSize_.isValid()) {
    placedPlaylistSize_ = placedPlaylistSize_.expandedTo(zoomed(min, zoomPercent_));
  }
}

QPointF LayoutSync::nativeToLogical(QPoint native) const {
  const qreal z = zoomPercent_ / 100.0;
  return QPointF(native.x() / z, native.y() / z);
}

QPoint LayoutSync::logicalToNative(QPointF logical) const {
  const qreal z = zoomPercent_ / 100.0;
  return QPoint(int(std::lround(logical.x() * z)), int(std::lround(logical.y() * z)));
}

QRect LayoutSync::nativeFrameRect(WindowId id) const {
  const QSizeF logical = docking_.logicalSize(id);
  const QSize zoomedSize =
      zoomed(QSize(qRound(logical.width()), qRound(logical.height())), zoomPercent_);
  QSize nativeSize = panelNativeSize(zoomedSize, QSize());
  const WindowFrame& f = docking_.layout().frameOf(id);
  const QRect wanted(logicalToNative(QPointF(f.left, f.top)), nativeSize);
  if (id != WindowId::playlist) return wanted;
  if (placement_ != Placement::fitCluster && !fitOnNextPlace_) {
    if (placedPlaylistSize_.isValid()) {
      nativeSize = placedPlaylistSize_;
      if (f.shaded) nativeSize.setHeight(wanted.height());
    }
    return QRect(wanted.topLeft(), nativeSize);
  }
  // Position stays the frame's. Size is derived so a chosen canvas larger
  // than this desktop still reads as a rectangle that fits — a clamp is a
  // placement, not a resize.
  // Work-area fitting is not done here: asking the display on every frame
  // read would measure a hidden playlist against the wrong screen, and the
  // reserved-top lift has to see main's own rectangle as the last ask.
  const QRect host = hostRect();
  if (host.isEmpty()) return wanted;
  nativeSize.setWidth(qMin(nativeSize.width(), host.width()));
  nativeSize.setHeight(qMin(nativeSize.height(), host.height()));
  return QRect(wanted.topLeft(), nativeSize);
}

void LayoutSync::setNativeFrame(WindowId id, QRect native) {
  WindowFrame& f = docking_.layout().frameOf(id);
  const QPointF logical = nativeToLogical(native.topLeft());
  f.left = logical.x();
  f.top = logical.y();
}

void LayoutSync::rememberPlaylistSize(QSize native) {
  if (docking_.layout().playlist.shaded) {
    // The strip reports its displayed width but has no unshaded height.
    const QSize chosen = zoomed(docking_.canvasSize(WindowId::playlist).toSize(), zoomPercent_);
    native.setHeight(placedPlaylistSize_.isValid() ? placedPlaylistSize_.height() : chosen.height());
  }
  placedPlaylistSize_ = native;
}

void LayoutSync::moveSubwindow(WindowId id, QRect frame, bool shiftUndock, bool drop) {
  if (id == WindowId::playlist) rememberPlaylistSize(frame.size());
  docking_.move(id, nativeToLogical(frame.topLeft()), shiftUndock, drop,
                QSizeF(frame.size()) / (zoomPercent_ / 100));
}

void LayoutSync::moveEmbeddedDrag(WindowId id, QRect startFrame, QPoint delta,
                                  bool shiftUndock, bool drop) {
  // Main's drag belongs to the compositor and has no container-local offset.
  if (id == WindowId::main) return;
  placement_ = Placement::preserveEmbeddedFrames;
  fitOnNextPlace_ = false;
  moveSubwindow(id, clampRectToHost(startFrame.translated(delta), hostRect()), shiftUndock, drop);
  place();
}

void LayoutSync::moveNativeDrag(WindowId dragged, const QHash<WindowId, QRect>& startFrames,
                                QPoint delta, bool shiftUndock, bool drop) {
  placement_ = Placement::preserveNativeFrames;
  fitOnNextPlace_ = false;
  for (auto it = startFrames.cbegin(); it != startFrames.cend(); ++it) {
    const WindowId id = it.key();
    const QRect frame = it.value().translated(delta);
    if (id == dragged && id != WindowId::main) {
      moveSubwindow(id, frame, shiftUndock, drop);
    } else {
      if (id == WindowId::playlist) rememberPlaylistSize(frame.size());
      setNativeFrame(id, frame);
    }
  }
  if (drop) recoverNativeTitles(startFrames.keys());
  place();
}

void LayoutSync::recoverNativeTitles(const QVector<WindowId>& ids, QRect fallbackWorkArea) {
  placement_ = Placement::preserveNativeFrames;
  fitOnNextPlace_ = false;
  if (!surfaces_) return;
  const QVector<QRect> areas = surfaces_->workAreas();
  for (WindowId id : ids) {
    const QRect frame = nativeFrameRect(id);
    const QRect title = draggableTitle(id, frame, zoomPercent_);
    QPoint delta = titleReachabilityDelta(title, areas);
    if (delta.isNull()) continue;
    if (!fallbackWorkArea.isEmpty()) delta = titleReachabilityDelta(title, {fallbackWorkArea});
    setNativeFrame(id, frame.translated(delta));
  }
}

QRect LayoutSync::hostRect() const { return surfaces_ ? surfaces_->hostRect() : QRect(); }

QRect LayoutSync::spanningWorkAreaFor(QRect panelsNative) const {
  if (!surfaces_) return {};
  const QRect work = surfaces_->spanningWorkAreaFor(panelsNative);
  return work.isEmpty() ? surfaces_->workAreaFor(panelsNative) : work;
}

int LayoutSync::reservedTopLiftFor(QRect panelNative) const {
  // Measure the title bar's top edge. The body may already cross onto a lower
  // display while the drag handle is still reachable on the upper display.
  const QRect titleEdge(panelNative.topLeft(), QSize(panelNative.width(), 1));
  QRect work = surfaces_ ? surfaces_->spanningWorkAreaFor(titleEdge) : QRect();
  // Above a staggered display the handle can be in a gap while the body is
  // visible. Use that body's display rather than an unrelated primary screen.
  if (work.isEmpty() && surfaces_) work = surfaces_->workAreaFor(panelNative);
  return reservedTopLift(panelNative, work);
}

QRect LayoutSync::clusterNativeRect() const {
  QRect united;
  for (WindowId id : visibleClusterMembers(docking_.layout())) {
    united = united.united(nativeFrameRect(id));
  }
  return united;
}

QSizeF LayoutSync::clusterLogicalSize() const {
  QRectF united;
  for (WindowId id : visibleClusterMembers(docking_.layout())) {
    united = united.united(docking_.rectFor(id));
  }
  return united.size();
}

bool LayoutSync::zoomStepAvailable(qreal percent) const {
  if (!zoomPercentsEqual(percent, snapZoomPercent(percent))) return false;
  if (zoomPercentsEqual(percent, zoomPercent_) || percent < zoomPercent_) return true;
  const QRect work = surfaces_ ? surfaces_->workAreaFor(clusterNativeRect()) : QRect();
  return zoomStepFits(clusterLogicalSizeAtPlaylistFloor(docking_, playlistMinLogical_),
                      work.size(), percent);
}

std::optional<qreal> LayoutSync::zoomStepUp() const {
  const qreal up = nextZoomPercent(zoomPercent_);
  if (zoomPercentsEqual(up, zoomPercent_) || !zoomStepAvailable(up)) return std::nullopt;
  return up;
}

std::optional<qreal> LayoutSync::zoomStepDown() const {
  const qreal down = prevZoomPercent(zoomPercent_);
  if (zoomPercentsEqual(down, zoomPercent_)) return std::nullopt;
  return down;
}

bool LayoutSync::setZoomPercent(qreal percent) {
  if (!zoomStepAvailable(percent)) return false;
  if (zoomPercentsEqual(percent, zoomPercent_)) return true;
  const QPointF main = docking_.rectFor(WindowId::main).topLeft();
  const QPoint anchor = logicalToNative(main);
  zoomPercent_ = percent;
  placedPlaylistSize_ = {};
  // Absolute desktop coordinates include the monitor origin. Scale offsets
  // around the player so a change of canvas size keeps it on its display.
  const QPointF correction = nativeToLogical(anchor) - main;
  for (const PanelSpec& panel : panelSpecs()) {
    WindowFrame& frame = docking_.layout().frameOf(panel.id);
    frame.left += correction.x();
    frame.top += correction.y();
  }
  return true;
}

void LayoutSync::nudgeFreestandingClearOfMain(WindowId id) {
  if (id == WindowId::main) return;
  const PanelSpec& spec = panelSpec(id);
  if (spec.docks) return;
  const QRect main = nativeFrameRect(WindowId::main);
  const QRect screen = nativeFrameRect(id);
  QRect bounds = hostRect();
  if (surfaces_) {
    const QRect work = surfaces_->workAreaFor(screen);
    if (!work.isEmpty()) {
      bounds = bounds.isEmpty() ? work : bounds.intersected(work);
    }
  }
  const QRect cleared = clearKeep(screen, main, bounds, QSize(), false, spec.parkSide);
  if (cleared.topLeft() != screen.topLeft()) setNativeFrame(id, cleared);
}

void LayoutSync::clampToHost(WindowId id) {
  // An explicit resize supplies a fresh chosen canvas. Discard its old fit.
  if (id == WindowId::playlist) placedPlaylistSize_ = {};
  const QRect host = hostRect();
  if (host.isEmpty()) return;
  setNativeFrame(id, clampRectToHost(nativeFrameRect(id), host));
  if (id == WindowId::playlist) {
    const QRect hosted = nativeFrameRect(id);
    const QRect work = spanningWorkAreaFor(hosted);
    const QRect gripped = clampPlaylistGripToWorkArea(hosted, work);
    if (placement_ != Placement::fitCluster) rememberPlaylistSize(gripped.size());
    if (gripped.topLeft() != hosted.topLeft()) setNativeFrame(id, gripped);
  }
  // A sibling parked under the same strip is stranded the same way main is:
  // its title bar is the only handle, and the host clamp will not move it.
  const int lift = reservedTopLiftFor(nativeFrameRect(id));
  if (lift != 0) setNativeFrame(id, nativeFrameRect(id).translated(0, lift));
}

void LayoutSync::fitClusterToHost() {
  fitOnNextPlace_ = true;
  placedPlaylistSize_ = {};
  const QRect host = hostRect();
  if (host.isEmpty()) return;
  const QRect work = spanningWorkAreaFor(clusterNativeRect());
  const QRect bounds = work.isEmpty() ? host : host.intersected(work);
  const QVector<WindowId> ids = visibleClusterMembers(docking_.layout());
  QVector<QRect> rects;
  rects.reserve(ids.size());
  for (WindowId id : ids) rects.push_back(nativeFrameRect(id));
  auto delta = clusterDeltaToFit(rects, bounds);
  // When the chosen playlist is too large, reserve its minimum size before
  // placing the stack at the new zoom or container size.
  const auto playlist = ids.indexOf(WindowId::playlist);
  if (!delta && !work.isEmpty() && playlist >= 0) {
    QVector<QRect> atMinimum = rects;
    atMinimum[playlist].setSize(rects[playlist].size().boundedTo(
        zoomed(playlistMinLogical_, zoomPercent_)));
    delta = clusterDeltaToFit(atMinimum, bounds);
  }
  // A layout taller than the work area can still travel intact on the desktop;
  // place() fits the playlist without changing its chosen size.
  if (!delta) delta = clusterDeltaToFit(rects, host);
  if (delta) {
    if (!delta->isNull()) {
      // During an explicit layout fit, hidden frames share the correction
      // without contributing to the space the visible arrangement needs.
      for (WindowId id : allPanelIds()) {
        setNativeFrame(id, nativeFrameRect(id).translated(*delta));
      }
    }
  } else {
    // Host-only clamp: clampToHost also lifts, and doing that here would clear
    // main before the cluster lift below, so hidden panels would not ride along.
    // The playlist is left for place(): clamping it here walks it onto main
    // before the fitted shrink can absorb a zoom or a short work area.
    for (WindowId id : ids) {
      if (id == WindowId::playlist) continue;
      setNativeFrame(id, clampRectToHost(nativeFrameRect(id), host));
    }
  }
  // If the arrangement is too large for a single translation, still keep
  // main's title bar reachable and carry every sibling with that correction.
  const int lift = reservedTopLiftFor(nativeFrameRect(WindowId::main));
  if (lift != 0) {
    for (WindowId id : allPanelIds()) {
      setNativeFrame(id, nativeFrameRect(id).translated(0, lift));
    }
  }
}

void LayoutSync::setMainMinimized(bool minimized) {
  suppressed_.clear();
  if (!minimized) return;
  for (WindowId id : allPanelIds()) {
    if (id != WindowId::main && docking_.layout().frameOf(id).visible) suppressed_.insert(id);
  }
}

void LayoutSync::keepTitlesReachable(QVector<PanelPlacement>& panels, QRect host,
                                     std::optional<WindowId> moved) {
  const auto areas = surfaces_->workAreas();
  if (areas.size() < 2 || host.isEmpty()) return;
  QRect group;
  for (const PanelPlacement& panel : panels) {
    if (panel.visible) group = group.united(panel.screen);
  }
  for (const QRect& area : areas) {
    if (area.contains(group)) return;
  }
  const bool wholeGroup = !moved || moved == WindowId::main;
  QVector<QRegion> choices(panels.size());
  std::optional<QRegion> shared;
  for (qsizetype i = 0; i < panels.size(); ++i) {
    const auto& panel = panels[i];
    if (!panel.visible || (!wholeGroup && panel.id != *moved)) continue;
    // An explicit fit has already brought every frame into the host envelope.
    const QRect frame = panel.screen;
    choices[i] = reachableTitleTranslations(draggableTitle(panel.id, frame, zoomPercent_), areas)
                     .intersected(QRect(host.topLeft() - frame.topLeft(),
                                        host.bottomRight() - frame.bottomRight()));
    shared = shared ? shared->intersected(choices[i]) : choices[i];
  }
  if (!shared || shared->contains(QPoint())) return;
  const QPoint together = closestTranslation(*shared);
  for (qsizetype i = 0; i < panels.size(); ++i) {
    auto& panel = panels[i];
    if (panel.visible && !choices[i].isEmpty()) {
      // Layouts too spread out for any shared correction must recover each
      // missing handle individually. Reachable panels keep their position.
      panel.screen.translate(shared->isEmpty() ? closestTranslation(choices[i]) : together);
    } else if (!panel.visible && wholeGroup && !together.isNull()) {
      setNativeFrame(panel.id, nativeFrameRect(panel.id).translated(together));
    }
  }
}

void LayoutSync::place() {
  if (placing_) return;
  if (!surfaces_) {
    docking_.takeUserMoved();
    return;
  }
  placing_ = true;
  docking_.ensureMainVisible();
  const bool fit = placement_ == Placement::fitCluster || fitOnNextPlace_;
  // A title-bar drag always moves then places. Clearing main here would pull
  // the sibling off the rectangle the listener just chose.
  const auto moved = docking_.takeUserMoved();
  const bool clearMain = !moved;

  QVector<PanelPlacement> panels;
  const QVector<WindowId> ids = allPanelIds();
  panels.reserve(ids.size());
  for (WindowId id : ids) {
    PanelPlacement panel;
    panel.id = id;
    {
      const WindowFrame& frame = docking_.layout().frameOf(id);
      panel.shaded = frame.shaded;
      panel.visible = frame.visible && !suppressed_.contains(id);
    }
    if (panel.visible) panel.screen = nativeFrameRect(id);
    panels.push_back(panel);
  }
  if (fit) {
    const QRect host = surfaces_->hostRect();
    const QRect work = spanningWorkAreaFor(clusterNativeRect());
    if (clearMain || moved == WindowId::main) {
      const QSize playlistMin = zoomed(playlistMinLogical_, zoomPercent_);
      shrinkPlaylistToFitWork(panels, work, playlistMin);
    }
    for (PanelPlacement& panel : panels) {
      if (!panel.visible) continue;
      if (!host.isEmpty()) panel.screen = clampRectToHost(panel.screen, host);
      if (panel.id != WindowId::playlist) continue;
      panel.screen = clampPlaylistGripToWorkArea(panel.screen, work);
    }
    if (clearMain && !host.isEmpty()) {
      clearDockedSiblingsOfMain(panels, host, zoomed(playlistMinLogical_, zoomPercent_),
                               work);
    }
    keepTitlesReachable(panels, host, moved);
  } else if (placement_ == Placement::preserveEmbeddedFrames) {
    const QRect container = hostRect();
    for (auto& panel : panels) {
      if (panel.visible) panel.screen = clampRectToHost(panel.screen, container);
    }
  }
  QSizeF displayedPlaylist;
  for (PanelPlacement& panel : panels) {
    const QSizeF canvas = docking_.canvasSize(panel.id);
    if (panel.visible) {
      const QRect wanted = nativeFrameRect(panel.id);
      // Position is a fact about where the panel sits: leaving the frame at one
      // origin while the desktop parked it at another is what made a read-back
      // from the widgets necessary in the first place. Size is not. The
      // playlist's chosen size is what the listener dragged it to, and a clamp
      // that writes the fit back is why shrinking the desktop, or zooming in,
      // destroyed that size forever. Only write when the clamp moved the
      // origin, and never write a fitted size — resizePlaylist is the one
      // author of the chosen size. An ordinary placement still must not round
      // its way into a drift, which is why the write stays conditional.
      if (panel.screen.topLeft() != wanted.topLeft()) setNativeFrame(panel.id, panel.screen);
    }
    if (panel.id == WindowId::playlist && panel.visible) {
      rememberPlaylistSize(panel.screen.size());
      // The playlist paints at whatever logical size it is handed. The fitted
      // screen rectangle is what actually sits on the desktop, so the canvas
      // has to be that size too — otherwise the panel paints at the chosen
      // size and is placed at another.
      const qreal z = zoomPercent_ / 100.0;
      displayedPlaylist = QSizeF(panel.screen.size()) / z;
      const int fittedW = qRound(displayedPlaylist.width());
      const int fittedH =
          panel.shaded ? qRound(canvas.height()) : qRound(panel.screen.height() / z);
      panel.logicalSize = QSize(fittedW, fittedH);
    } else {
      panel.logicalSize = QSize(qRound(canvas.width()), qRound(canvas.height()));
    }
  }
  // Every geometry change funnels through here — a drag, a zoom step, a fit,
  // the desktop changing shape — so this is the one moment where a dock edge
  // can be checked against the frames it describes. The check comes after the
  // clamp above, because the desktop overruling a panel is one of the ways an
  // edge stops being true without anybody dragging anything.
  docking_.validateEdges(displayedPlaylist);
  fitOnNextPlace_ = false;
  surfaces_->placePanels(panels);
  placing_ = false;
}

}  // namespace aoide
