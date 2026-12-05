/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOGUIPANELSCALE_H
#define GOGUIPANELSCALE_H

/**
 * The pure arithmetic of fitting an organ panel into a window: the zoom
 * factor that shows the whole panel with its aspect ratio kept. It needs no
 * window and no display, so it can be unit-tested.
 */
class GOGUIPanelScale {
public:
  /**
   * The smallest zoom. Below it the panel gets scrollbars instead, because
   * drawing at a tiny scale crashed.
   */
  static constexpr double MIN_SCALE = 0.25;

  /**
   * The largest zoom. A panel drawn for a small screen may fill a large or a
   * HiDPI screen up to this factor; the window and the screen bound the zoom
   * long before it in practice.
   */
  static constexpr double MAX_SCALE = 4.0;

  /**
   * Computes the zoom that fits the panel into the available area.
   * @param panelWidth the width of the panel at zoom 1, in pixels
   * @param panelHeight the height of the panel at zoom 1, in pixels
   * @param availWidth the width of the area to fill, in pixels
   * @param availHeight the height of the area to fill, in pixels
   * @return the smaller of the horizontal and the vertical fit factors,
   *   clamped to [MIN_SCALE, MAX_SCALE]; 1 for an empty panel
   */
  static double computeFitScale(
    unsigned panelWidth, unsigned panelHeight, int availWidth, int availHeight);
};

#endif /* GOGUIPANELSCALE_H */
