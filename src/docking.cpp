#include "docking.h"

#include "panel_registry.h"

#include <cmath>
#include <utility>

namespace aoide {
namespace {

bool flush(double a, double b, double slack) { return std::abs(a - b) <= slack; }

/// Whether two panels share a border: flush along one axis and overlapping
/// along the other. Coincident coordinates alone are not a contact — two panels
/// can share a left edge with a screen between them — and neither is a corner
/// touch, which is why the overlap has to be wider than the slack.
bool touching(const QRectF& a, const QRectF& b, double slack) {
  const bool spansX = a.left() < b.right() - slack && a.right() > b.left() + slack;
  const bool spansY = a.top() < b.bottom() - slack && a.bottom() > b.top() + slack;
  const bool metX = flush(a.right(), b.left(), slack) || flush(a.left(), b.right(), slack);
  const bool metY = flush(a.bottom(), b.top(), slack) || flush(a.top(), b.bottom(), slack);
  return (metY && spansX) || (metX && spansY);
}

}  // namespace

WindowFrame& DockLayout::frameOf(WindowId id) { return this->*panelSpec(id).layoutFrame; }

const WindowFrame& DockLayout::frameOf(WindowId id) const {
  return const_cast<DockLayout*>(this)->frameOf(id);
}

DockingCoordinator::DockingCoordinator(DockLayout layout) : layout_(std::move(layout)) {}

QSizeF DockingCoordinator::canvasSize(WindowId id) const {
  const PanelSpec& panel = panelSpec(id);
  // A panel the listener cannot resize takes its canvas from the registry
  // whatever its frame says, so a width left in a settings file by an older
  // build, or by hand, cannot stretch a fixed panel.
  if (!panel.resizable) return QSizeF(panel.logicalSize);
  const WindowFrame& frame = layout_.frameOf(id);
  return QSizeF(frame.width.value_or(panel.logicalSize.width()),
                frame.height.value_or(panel.logicalSize.height()));
}

QSizeF DockingCoordinator::logicalSize(WindowId id) const {
  QSizeF base = canvasSize(id);
  if (layout_.frameOf(id).shaded) {
    base.setHeight(kTitleBar);
  }
  return base;
}

QRectF DockingCoordinator::rectFor(WindowId id) const {
  const WindowFrame& frame = layout_.frameOf(id);
  const QSizeF size = logicalSize(id);
  return QRectF(frame.left, frame.top, size.width(), size.height());
}

bool DockingCoordinator::hasEdge(WindowId id) const {
  for (const DockEdge& e : layout_.dockEdges) {
    if (e.a == id || e.b == id) return true;
  }
  return false;
}

DockSide DockingCoordinator::opposite(DockSide side) const {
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

bool DockingCoordinator::overlapsOrNear1D(double a0, double a1, double b0, double b1) const {
  return std::abs(a0 - b0) <= snapThreshold_ || std::abs(a1 - b1) <= snapThreshold_ ||
         std::abs(a0 - b1) <= snapThreshold_ || std::abs(a1 - b0) <= snapThreshold_ ||
         (a0 < b1 && a1 > b0);
}

QVector<WindowId> visibleClusterMembers(const DockLayout& layout) {
  QVector<WindowId> members;
  for (const PanelSpec& panel : panelSpecs()) {
    if (panel.id == WindowId::main || layout.frameOf(panel.id).visible) members.push_back(panel.id);
  }
  return members;
}

void DockingCoordinator::setShaded(WindowId id, bool shaded) {
  layout_.frameOf(id).shaded = shaded;
}

void DockingCoordinator::setVisible(WindowId id, bool visible) {
  if (id == WindowId::main && !visible) return;
  layout_.frameOf(id).visible = visible;
  if (!visible) {
    QVector<DockEdge> kept;
    for (const DockEdge& e : layout_.dockEdges) {
      if (e.a != id && e.b != id) kept.push_back(e);
    }
    layout_.dockEdges = kept;
  }
}

void DockingCoordinator::ensureMainVisible() {
  const bool hostWasEmpty = !layout_.main.visible;
  layout_.main.visible = true;
  if (hostWasEmpty) {
    layout_.equalizer.visible = true;
    layout_.playlist.visible = true;
  }
}

void DockingCoordinator::resizePlaylist(QSizeF logical) {
  layout_.playlist.width = logical.width();
  layout_.playlist.height = logical.height();
}

void DockingCoordinator::resizePlaylist(QPointF topLeft, QSizeF logical) {
  userMoved_ = WindowId::playlist;
  layout_.playlist.left = topLeft.x();
  layout_.playlist.top = topLeft.y();
  resizePlaylist(logical);
}

void DockingCoordinator::nudgeOffMainIfStacked(WindowId id) {
  const PanelSpec& panel = panelSpec(id);
  if (id == WindowId::main || !panel.docks) return;
  const QRectF mainR = rectFor(WindowId::main);
  const QRectF r = rectFor(id);
  const QRectF inter = mainR.intersected(r);
  const double cover = inter.width() * inter.height();
  const double otherArea = std::max(1.0, r.width() * r.height());
  const bool sameOrigin = std::abs(r.left() - mainR.left()) <= 8 && std::abs(r.top() - mainR.top()) <= 8;
  if (!sameOrigin && cover < 0.6 * otherArea) return;
  WindowFrame& frame = layout_.frameOf(id);
  switch (panel.parkSide) {
    case DockSide::bottom:
      frame.left = mainR.left();
      frame.top = mainR.bottom();
      break;
    case DockSide::top:
      frame.left = mainR.left();
      frame.top = mainR.top() - r.height();
      break;
    case DockSide::left:
      frame.left = mainR.left() - r.width();
      frame.top = mainR.top();
      break;
    case DockSide::right:
      frame.left = mainR.right();
      frame.top = mainR.top();
      break;
  }
}

bool DockingCoordinator::validateEdges(QSizeF actualPlaylistSize) {
  const auto frame = [&](WindowId id) {
    QRectF rect = rectFor(id);
    if (id == WindowId::playlist && !actualPlaylistSize.isEmpty()) rect.setSize(actualPlaylistSize);
    return rect;
  };
  QVector<DockEdge> kept;
  kept.reserve(layout_.dockEdges.size());
  for (const DockEdge& e : layout_.dockEdges) {
    // Older settings can contain a contact between EQ and PL.
    const WindowId sibling = e.a == WindowId::main ? e.b : e.a;
    if ((e.a != WindowId::main && e.b != WindowId::main) ||
        (sibling != WindowId::equalizer && sibling != WindowId::playlist) ||
        !layout_.frameOf(sibling).visible || !layout_.main.visible) continue;
    // A two-axis snap leaves one contact edge and one alignment edge for the
    // same pair, so the question is asked of the pair rather than of the side:
    // the alignment only ever meant anything while the contact held.
    if (!touching(frame(e.a), frame(e.b), kEdgeSlack)) continue;
    kept.push_back(e);
  }
  if (kept.size() == layout_.dockEdges.size()) return false;
  layout_.dockEdges = kept;
  return true;
}

std::optional<WindowId> DockingCoordinator::takeUserMoved() {
  return std::exchange(userMoved_, std::nullopt);
}

void DockingCoordinator::move(WindowId id, QPointF topLeft, bool shiftUndock, bool snap,
                             QSizeF movingSize) {
  userMoved_ = id;
  if (id == WindowId::main || !panelSpec(id).docks) {
    layout_.frameOf(id).left = topLeft.x();
    layout_.frameOf(id).top = topLeft.y();
    return;
  }
  const QPointF current(layout_.frameOf(id).left, layout_.frameOf(id).top);
  const QPointF delta = topLeft - current;
  bool shouldUndock = shiftUndock;
  const double dist2 = QPointF::dotProduct(delta, delta);
  if (!shouldUndock && dist2 > kPeelDelta * kPeelDelta && hasEdge(id)) {
    shouldUndock = true;
  }
  if (shouldUndock) {
    QVector<DockEdge> kept;
    for (const DockEdge& e : layout_.dockEdges) {
      if (e.a != id && e.b != id) kept.push_back(e);
    }
    layout_.dockEdges = kept;
  }
  layout_.frameOf(id).left = topLeft.x();
  layout_.frameOf(id).top = topLeft.y();
  if (snap && !shiftUndock) {
    trySnap(id, movingSize);
  }
}

void DockingCoordinator::trySnap(WindowId id, QSizeF movingSize) {
  if (snapThreshold_ <= 0 || !layout_.main.visible) return;
  QRectF moving = rectFor(id);
  if (!movingSize.isEmpty()) moving.setSize(movingSize);
  const QRectF main = rectFor(WindowId::main);

  struct Snap {
    DockSide side;
    double delta;
  };
  const auto nearest = [&](Snap first, Snap second) -> std::optional<Snap> {
    const Snap best = std::abs(first.delta) <= std::abs(second.delta) ? first : second;
    if (std::abs(best.delta) > snapThreshold_) return std::nullopt;
    return best;
  };
  std::optional<Snap> x;
  std::optional<Snap> y;
  if (overlapsOrNear1D(moving.left(), moving.right(), main.left(), main.right())) {
    y = nearest({DockSide::bottom, main.top() - moving.bottom()},
                {DockSide::top, main.bottom() - moving.top()});
  }
  if (overlapsOrNear1D(moving.top(), moving.bottom(), main.top(), main.bottom())) {
    x = nearest({DockSide::right, main.left() - moving.right()},
                {DockSide::left, main.right() - moving.left()});
  }
  // Once edges meet, align near corners on the other axis too.
  if (y && !x) {
    x = nearest({DockSide::left, main.left() - moving.left()},
                {DockSide::right, main.right() - moving.right()});
  } else if (x && !y) {
    y = nearest({DockSide::top, main.top() - moving.top()},
                {DockSide::bottom, main.bottom() - moving.bottom()});
  }

  const auto addEdge = [&](DockSide side) {
    for (const DockEdge& e : layout_.dockEdges) {
      const bool pair = (e.a == id && e.b == WindowId::main) ||
                        (e.b == id && e.a == WindowId::main);
      if (pair && (e.side == side || e.side == opposite(side))) return;
    }
    layout_.dockEdges.push_back({id, WindowId::main, side});
  };
  WindowFrame& frame = layout_.frameOf(id);
  if (x) {
    frame.left += x->delta;
    addEdge(x->side);
  }
  if (y) {
    frame.top += y->delta;
    addEdge(y->side);
  }
}

}  // namespace aoide
