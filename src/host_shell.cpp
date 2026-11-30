#include "host_shell.h"

#include <algorithm>
#include <limits>

namespace aoide {

PanelPresentation panelPresentationFor(QStringView platform) {
  return platform == QLatin1String("wayland") || platform.startsWith(QLatin1String("wayland-"))
             ? PanelPresentation::embedded : PanelPresentation::nativeWindows;
}

QRect clampRectToHost(QRect panel, QRect host) {
  if (host.isEmpty()) return panel;
  const int w = std::min(panel.width(), host.width());
  const int h = std::min(panel.height(), host.height());
  const int x = std::clamp(panel.x(), host.x(), host.x() + host.width() - w);
  const int y = std::clamp(panel.y(), host.y(), host.y() + host.height() - h);
  return QRect(x, y, w, h);
}

std::optional<QPoint> clusterDeltaToFit(const QVector<QRect>& panels, QRect host) {
  if (host.isEmpty() || panels.isEmpty()) return QPoint(0, 0);
  QRect u;
  for (const QRect& panel : panels) u = u.united(panel);
  if (u.width() > host.width() || u.height() > host.height()) return std::nullopt;
  const int x = std::clamp(u.x(), host.x(), host.x() + host.width() - u.width());
  const int y = std::clamp(u.y(), host.y(), host.y() + host.height() - u.height());
  return QPoint(x - u.x(), y - u.y());
}

QRect clampPlaylistGripToWorkArea(QRect panel, QRect work) {
  if (work.isEmpty()) return panel;
  const int w = qMin(panel.width(), work.width());
  const int h = qMin(panel.height(), work.height());
  int x = panel.x();
  int y = panel.y();
  const int right = work.x() + work.width();
  const int bottom = work.y() + work.height();
  if (x + w > right) x = right - w;
  if (y + h > bottom) y = bottom - h;
  return QRect(x, y, w, h);
}

int reservedTopLift(QRect panel, QRect workArea) {
  if (workArea.isEmpty()) return 0;
  return std::max(0, workArea.top() - panel.top());
}

QRegion reachableTitleTranslations(QRect drag, const QVector<QRect>& workAreas) {
  QRegion choices;
  if (drag.isEmpty()) return choices;
  const int grip = qMax(1, qMin(drag.width(), drag.height()) / 2);
  for (const QRect& work : workAreas) {
    if (work.width() < grip || work.height() < grip) continue;
    choices += QRect(QPoint(work.left() - drag.right() + grip - 1,
                            work.top() - drag.bottom() + grip - 1),
                     QPoint(work.right() - drag.left() - grip + 1,
                            work.bottom() - drag.top() - grip + 1));
  }
  return choices;
}

QPoint closestTranslation(const QRegion& choices) {
  QPoint best;
  qint64 bestDistance = std::numeric_limits<qint64>::max();
  for (const QRect& choice : choices) {
    const QPoint delta(qBound(choice.left(), 0, choice.right()),
                       qBound(choice.top(), 0, choice.bottom()));
    const qint64 distance = qint64(delta.x()) * delta.x() + qint64(delta.y()) * delta.y();
    if (distance < bestDistance) {
      best = delta;
      bestDistance = distance;
    }
  }
  return best;
}

QSize panelNativeSize(QSize logicalZoomed, QSize widgetSize) {
  if (logicalZoomed.width() > 0 && logicalZoomed.height() > 0) return logicalZoomed;
  return widgetSize;
}

}  // namespace aoide
