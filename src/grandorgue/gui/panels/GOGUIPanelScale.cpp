/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOGUIPanelScale.h"

#include <algorithm>

double GOGUIPanelScale::computeFitScale(
  unsigned panelWidth, unsigned panelHeight, int availWidth, int availHeight) {
  double scale = 1.0;

  if (panelWidth && panelHeight) {
    // To fit all, we need to use the SMALLEST of the two
    const double scaleX = availWidth / (double)panelWidth;
    const double scaleY = availHeight / (double)panelHeight;

    scale = std::clamp(std::min(scaleX, scaleY), MIN_SCALE, MAX_SCALE);
  }
  return scale;
}
