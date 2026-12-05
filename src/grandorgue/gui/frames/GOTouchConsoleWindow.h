/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOTOUCHCONSOLEWINDOW_H
#define GOTOUCHCONSOLEWINDOW_H

#include <unordered_map>

#include <wx/frame.h>

#include "control/GOControlChangedHandler.h"
#include "gui/document-base/GODocumentView.h"

class wxStaticText;
class wxToggleButton;

class GOButtonControl;
class GOCombinationElement;
class GOOrganController;
class GOSizeKeeper;

/**
 * A console for a touch screen: every stop, coupler, tremulant and switch of
 * the organ as a large toggle tile, grouped by manual, and a bar with the
 * combination sequencer (previous, next, set, general cancel) and the first
 * general pistons. It works with any organ, independent of its panels.
 *
 * The tiles follow the state of the organ, so changes made from MIDI, the
 * panels or the combinations are shown at once. F11 toggles full screen.
 */
class GOTouchConsoleWindow : public wxFrame,
                             public GODocumentView,
                             private GOControlChangedHandler {
private:
  GOSizeKeeper &r_SizeKeeper;
  GOOrganController &r_OrganController;

  /** The tile of each switchable element */
  std::unordered_map<GOCombinationElement *, wxToggleButton *>
    mp_ElementButtons;
  /** The button of each setter control on the sequencer bar */
  std::unordered_map<GOButtonControl *, wxToggleButton *> mp_SetterButtons;
  /** Shows the current position of the combination sequencer */
  wxStaticText *p_PositionLabel;

  /** Creates the sequencer bar and returns its sizer */
  wxSizer *CreateSequencerBar(wxWindow *pParent);
  /**
   * Adds a button for a setter control to the sequencer bar, if the organ
   * has the control
   * @param pParent the window of the bar
   * @param name the name of the setter control, for example "Next"
   * @param label the text of the button
   * @param ioSizer the sizer of the bar
   */
  void AddSetterButton(
    wxWindow *pParent,
    const wxString &name,
    const wxString &label,
    wxSizer &ioSizer);
  /** Shows the state of an element on its tile */
  static void showState(wxToggleButton &button, bool isOn);
  void UpdatePosition();

  void OnShow(wxShowEvent &event);
  void OnElementToggled(wxCommandEvent &event);
  void OnSetterButton(wxCommandEvent &event);
  void OnFullScreen(wxCommandEvent &event);
  void ControlChanged(GOControl *pControl) override;
  void SyncState() override;

public:
  GOTouchConsoleWindow(
    GODocumentBase *doc,
    wxWindow *parent,
    GOSizeKeeper &sizeKeeper,
    GOOrganController &organController);

  /** The number of general pistons on the sequencer bar */
  static constexpr unsigned N_GENERALS = 10;
};

#endif /* GOTOUCHCONSOLEWINDOW_H */
