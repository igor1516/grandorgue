/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOTouchConsoleWindow.h"

#include <wx/accel.h>
#include <wx/intl.h>
#include <wx/panel.h>
#include <wx/scrolwin.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/statbox.h>
#include <wx/stattext.h>
#include <wx/tglbtn.h>
#include <wx/wrapsizer.h>

#include "combinations/GOSetter.h"
#include "combinations/model/GOCombinationElement.h"
#include "control/GOButtonControl.h"
#include "gui/size/GOSizeKeeper.h"
#include "gui/wxcontrols/go_gui_utils.h"

#include "GOConsoleElements.h"
#include "GOOrganController.h"

/** The command of the F11 accelerator */
static constexpr int ID_TOUCH_FULL_SCREEN = wxID_HIGHEST + 1;
/** The size of a stop tile at 100% DPI scaling */
static const wxSize TILE_SIZE(150, 64);
/** The size of a button of the sequencer bar at 100% DPI scaling */
static const wxSize BAR_BUTTON_SIZE(80, 64);
/** The default size of the window at 100% DPI scaling */
static const wxSize DEFAULT_SIZE(1024, 640);
/** The colour of a tile that is on: the light of a drawn stop */
static const wxColour ON_COLOUR(255, 196, 64);
/** How much larger the text of the tiles is than the normal text */
static constexpr float FONT_SCALE = 1.4f;

GOTouchConsoleWindow::GOTouchConsoleWindow(
  GODocumentBase *doc,
  wxWindow *parent,
  GOSizeKeeper &sizeKeeper,
  GOOrganController &organController)
  : wxFrame(parent, wxID_ANY, _("Touch console")),
    GODocumentView(doc, this),
    r_SizeKeeper(sizeKeeper),
    r_OrganController(organController),
    p_PositionLabel(nullptr) {
  SetIcon(get_go_icon());

  wxPanel *const pPanel = new wxPanel(this);
  wxBoxSizer *const pMainSizer = new wxBoxSizer(wxVERTICAL);
  // vertical scrolling only: the tiles wrap to the width of the window
  wxScrolledWindow *const pTilesWindow = new wxScrolledWindow(pPanel);
  wxBoxSizer *const pTilesSizer = new wxBoxSizer(wxVERTICAL);
  const wxFont tileFont = GetFont().Scaled(FONT_SCALE);

  for (const GOConsoleSection &section :
       GOConsoleElements::collect(organController)) {
    if (!section.m_elements.empty()) {
      wxStaticBoxSizer *const pSectionSizer
        = new wxStaticBoxSizer(wxVERTICAL, pTilesWindow, section.m_name);
      wxWrapSizer *const pWrapSizer = new wxWrapSizer(wxHORIZONTAL);

      pSectionSizer->GetStaticBox()->SetFont(tileFont);
      for (const GOConsoleElement &element : section.m_elements) {
        wxToggleButton *const pButton = new wxToggleButton(
          pSectionSizer->GetStaticBox(),
          wxID_ANY,
          element.m_name,
          wxDefaultPosition,
          FromDIP(TILE_SIZE));

        pButton->SetFont(tileFont);
        pButton->SetClientData(element.p_element);
        pButton->Bind(
          wxEVT_TOGGLEBUTTON, &GOTouchConsoleWindow::OnElementToggled, this);
        showState(*pButton, element.p_element->GetCombinationState());
        mp_ElementButtons[element.p_element] = pButton;
        pWrapSizer->Add(pButton, 0, wxALL, FromDIP(4));
      }
      pSectionSizer->Add(pWrapSizer, 1, wxEXPAND);
      pTilesSizer->Add(pSectionSizer, 0, wxEXPAND | wxALL, FromDIP(4));
    }
  }
  pTilesWindow->SetSizer(pTilesSizer);
  pTilesWindow->SetScrollRate(0, FromDIP(10));

  pMainSizer->Add(pTilesWindow, 1, wxEXPAND);
  pMainSizer->Add(CreateSequencerBar(pPanel), 0, wxEXPAND | wxALL, FromDIP(4));
  pPanel->SetSizer(pMainSizer);
  UpdatePosition();

  wxAcceleratorEntry fullScreenEntry(
    wxACCEL_NORMAL, WXK_F11, ID_TOUCH_FULL_SCREEN);

  SetAcceleratorTable(wxAcceleratorTable(1, &fullScreenEntry));
  Bind(
    wxEVT_MENU,
    &GOTouchConsoleWindow::OnFullScreen,
    this,
    ID_TOUCH_FULL_SCREEN);
  Bind(wxEVT_SHOW, &GOTouchConsoleWindow::OnShow, this);
  SetClientSize(FromDIP(DEFAULT_SIZE));
}

wxSizer *GOTouchConsoleWindow::CreateSequencerBar(wxWindow *pParent) {
  wxBoxSizer *const pBarSizer = new wxBoxSizer(wxHORIZONTAL);
  wxWrapSizer *const pGeneralsSizer = new wxWrapSizer(wxHORIZONTAL);

  AddSetterButton(pParent, wxT("Prev"), wxT("◀"), *pBarSizer);
  p_PositionLabel = new wxStaticText(
    pParent,
    wxID_ANY,
    wxEmptyString,
    wxDefaultPosition,
    FromDIP(wxSize(90, -1)),
    wxALIGN_CENTRE_HORIZONTAL | wxST_NO_AUTORESIZE);
  p_PositionLabel->SetFont(GetFont().Scaled(FONT_SCALE * 1.4f).Bold());
  pBarSizer->Add(p_PositionLabel, 0, wxALIGN_CENTER_VERTICAL | wxALL, 4);
  AddSetterButton(pParent, wxT("Next"), wxT("▶"), *pBarSizer);
  AddSetterButton(pParent, wxT("Set"), _("Set"), *pBarSizer);
  AddSetterButton(pParent, wxT("GC"), _("GC"), *pBarSizer);
  pBarSizer->AddSpacer(FromDIP(16));
  for (unsigned generalN = 1; generalN <= N_GENERALS; generalN++)
    AddSetterButton(
      pParent,
      wxString::Format(wxT("General%02u"), generalN),
      wxString::Format(wxT("%u"), generalN),
      *pGeneralsSizer);
  pBarSizer->Add(pGeneralsSizer, 1, wxEXPAND);
  return pBarSizer;
}

void GOTouchConsoleWindow::AddSetterButton(
  wxWindow *pParent,
  const wxString &name,
  const wxString &label,
  wxSizer &ioSizer) {
  GOButtonControl *const pControl = r_OrganController.GetButtonControl(name);

  if (pControl) {
    wxToggleButton *const pButton = new wxToggleButton(
      pParent, wxID_ANY, label, wxDefaultPosition, FromDIP(BAR_BUTTON_SIZE));

    pButton->SetFont(GetFont().Scaled(FONT_SCALE));
    pButton->SetClientData(pControl);
    pButton->Bind(
      wxEVT_TOGGLEBUTTON, &GOTouchConsoleWindow::OnSetterButton, this);
    showState(*pButton, pControl->IsEngaged());
    mp_SetterButtons[pControl] = pButton;
    ioSizer.Add(pButton, 0, wxALL, FromDIP(4));
  }
}

void GOTouchConsoleWindow::showState(wxToggleButton &button, bool isOn) {
  button.SetValue(isOn);
  button.SetBackgroundColour(
    isOn ? ON_COLOUR : wxSystemSettings::GetColour(wxSYS_COLOUR_BTNFACE));
  button.Refresh();
}

void GOTouchConsoleWindow::UpdatePosition() {
  GOSetter *const pSetter = r_OrganController.GetSetter();

  if (pSetter && p_PositionLabel)
    p_PositionLabel->SetLabel(
      wxString::Format(wxT("%03u"), pSetter->GetPosition()));
}

void GOTouchConsoleWindow::OnShow(wxShowEvent &event) {
  if (event.IsShown()) {
    if (!r_SizeKeeper.GetWindowRect().IsEmpty())
      r_SizeKeeper.ApplySizeInfo(*this);
    r_OrganController.RegisterControlChangedHandler(this);
    if (r_SizeKeeper.IsFullScreen() && !IsFullScreen())
      CallAfter([this]() { ShowFullScreen(true); });
  } else {
    r_OrganController.UnRegisterControlChangedHandler(this);
    r_SizeKeeper.CaptureSizeInfo(*this);
  }
  event.Skip();
}

void GOTouchConsoleWindow::OnElementToggled(wxCommandEvent &event) {
  wxToggleButton *const pButton
    = static_cast<wxToggleButton *>(event.GetEventObject());
  GOCombinationElement *const pElement
    = static_cast<GOCombinationElement *>(pButton->GetClientData());

  if (pElement) {
    pElement->SetCombinationState(event.IsChecked(), wxEmptyString);
    // the element may refuse the change, for example a read-only one
    showState(*pButton, pElement->GetCombinationState());
  }
}

void GOTouchConsoleWindow::OnSetterButton(wxCommandEvent &event) {
  wxToggleButton *const pButton
    = static_cast<wxToggleButton *>(event.GetEventObject());
  GOButtonControl *const pControl
    = static_cast<GOButtonControl *>(pButton->GetClientData());

  if (pControl) {
    pControl->Push();
    showState(*pButton, pControl->IsEngaged());
    UpdatePosition();
  }
}

void GOTouchConsoleWindow::OnFullScreen(wxCommandEvent &WXUNUSED(event)) {
  const bool isFullScreen = IsFullScreen();

  // remember where the window was, to return there from full screen
  if (!isFullScreen)
    r_SizeKeeper.CaptureWindowedSizeInfo(*this);
  ShowFullScreen(!isFullScreen);
}

void GOTouchConsoleWindow::ControlChanged(GOControl *pControl) {
  GOCombinationElement *const pElement
    = dynamic_cast<GOCombinationElement *>(pControl);
  GOButtonControl *const pButtonControl
    = dynamic_cast<GOButtonControl *>(pControl);

  if (pElement) {
    auto it = mp_ElementButtons.find(pElement);

    if (it != mp_ElementButtons.end())
      showState(*it->second, pElement->GetCombinationState());
  }
  if (pButtonControl) {
    auto it = mp_SetterButtons.find(pButtonControl);

    if (it != mp_SetterButtons.end())
      showState(*it->second, pButtonControl->IsEngaged());
  }
  UpdatePosition();
}

void GOTouchConsoleWindow::SyncState() { r_SizeKeeper.CaptureSizeInfo(*this); }
