/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOTestGUIPanelScale.h"

#include <cmath>

#include "gui/panels/GOGUIPanelScale.h"

#include "GOTestScope.h"

const std::string GOTestGUIPanelScale::TEST_NAME = "GOTestGUIPanelScale";

static bool is_near(double a, double b) { return std::fabs(a - b) < 1e-9; }

void GOTestGUIPanelScale::TestKeepsAspectRatio() {
  GOAssert(
    is_near(GOGUIPanelScale::computeFitScale(1000, 500, 1000, 500), 1.0),
    "A window of the panel size should give zoom 1");
  GOAssert(
    is_near(GOGUIPanelScale::computeFitScale(1000, 500, 1500, 2000), 1.5),
    "A tall window should be limited by its width");
  GOAssert(
    is_near(GOGUIPanelScale::computeFitScale(1000, 500, 3000, 1000), 2.0),
    "A wide window should be limited by its height");
  GOAssert(
    is_near(GOGUIPanelScale::computeFitScale(1920, 1080, 3840, 2160), 2.0),
    "A Full HD panel should fill a 4K screen at zoom 2");
  GOAssert(
    is_near(GOGUIPanelScale::computeFitScale(1024, 768, 3840, 2160), 2.8125),
    "A small panel should zoom beyond 2 on a 4K screen");
}

void GOTestGUIPanelScale::TestClamps() {
  GOAssert(
    is_near(
      GOGUIPanelScale::computeFitScale(800, 600, 7680, 4320),
      GOGUIPanelScale::MAX_SCALE),
    "The zoom should not exceed MAX_SCALE");
  GOAssert(
    is_near(
      GOGUIPanelScale::computeFitScale(2000, 1000, 100, 100),
      GOGUIPanelScale::MIN_SCALE),
    "The zoom should not fall below MIN_SCALE");
  GOAssert(
    is_near(
      GOGUIPanelScale::computeFitScale(2000, 1000, -20, 0),
      GOGUIPanelScale::MIN_SCALE),
    "A collapsed window should give MIN_SCALE");
}

void GOTestGUIPanelScale::TestEmptyPanel() {
  GOAssert(
    is_near(GOGUIPanelScale::computeFitScale(0, 0, 800, 600), 1.0),
    "An empty panel should give zoom 1");
  GOAssert(
    is_near(GOGUIPanelScale::computeFitScale(800, 0, 800, 600), 1.0),
    "A panel of zero height should give zoom 1");
}

void GOTestGUIPanelScale::run() {
  GO_RUN_TEST(TestKeepsAspectRatio())
  GO_RUN_TEST(TestClamps())
  GO_RUN_TEST(TestEmptyPanel())
}
