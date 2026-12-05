/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOTESTGUIPANELSCALE_H
#define GOTESTGUIPANELSCALE_H

#include "GOTest.h"

/**
 * Tests GOGUIPanelScale, the zoom that fits a panel into a window
 */
class GOTestGUIPanelScale : public GOTest {
private:
  static const std::string TEST_NAME;

  /** The smaller fit factor wins, so the whole panel stays visible */
  void TestKeepsAspectRatio();
  /** The zoom stays within [MIN_SCALE, MAX_SCALE] */
  void TestClamps();
  /** A panel of zero size does not divide by zero */
  void TestEmptyPanel();

public:
  std::string GetName() override { return TEST_NAME; }
  void run() override;
};

#endif /* GOTESTGUIPANELSCALE_H */
