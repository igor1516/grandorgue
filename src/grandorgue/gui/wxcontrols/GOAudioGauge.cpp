/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2023 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOAudioGauge.h"

#include <wx/dcclient.h>
#include <wx/image.h>

#include "Images.h"

/** The size of the gauge bitmap at 100% DPI scaling, in pixels */
static constexpr int GAUGE_WIDTH = 73;
static constexpr int GAUGE_HEIGHT = 11;

BEGIN_EVENT_TABLE(GOAudioGauge, wxControl)
EVT_PAINT(GOAudioGauge::OnPaint)
END_EVENT_TABLE()

GOAudioGauge::GOAudioGauge(wxWindow *parent, wxWindowID id, const wxPoint &pos)
  : wxControl(
    parent,
    id,
    pos,
    wxWindow::FromDIP(wxSize(GAUGE_WIDTH, GAUGE_HEIGHT), parent),
    wxNO_BORDER),
    m_Value(0),
    m_Clip(false),
    m_Update(false) {
  m_gauge = wxBitmap(GetImage_gauge());
  m_gaugedc.SelectObject(m_gauge);
}

GOAudioGauge::~GOAudioGauge(void) {}

void GOAudioGauge::OnPaint(wxPaintEvent &event) {
  wxPaintDC dc(this);
  const wxSize clientSize = GetClientSize();

  m_Update = false;
  // compose the gauge at its native size and stretch it to the control,
  // which is larger on a display with a DPI scaling above 100%
  dc.SetUserScale(
    clientSize.GetWidth() / (double)GAUGE_WIDTH,
    clientSize.GetHeight() / (double)GAUGE_HEIGHT);

  int split = (m_Value + 1) << 1;
  dc.Blit(0, 0, split, GAUGE_HEIGHT, &m_gaugedc, 0, GAUGE_HEIGHT);
  if (66 - split)
    dc.Blit(split, 0, 66 - split, GAUGE_HEIGHT, &m_gaugedc, split, 0);
  dc.Blit(66, 0, 7, GAUGE_HEIGHT, &m_gaugedc, 66, m_Clip ? GAUGE_HEIGHT : 0);
}

void GOAudioGauge::SetValue(int what) {
  if (what < 0)
    what = 0;
  if (what > 32) {
    what = 32;
    if (!m_Clip)
      m_Clip = true;
  }
  if (what != m_Value) {
    m_Value = what;
    Update();
  }
}

void GOAudioGauge::ResetClip() {
  if (m_Clip) {
    m_Clip = false;
    Update();
  }
}

void GOAudioGauge::Update() {
  if (m_Update)
    return;
  m_Update = true;
  Refresh(false);
}
