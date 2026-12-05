/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOGUIPANELVIEW_H
#define GOGUIPANELVIEW_H

#include <wx/scrolwin.h>

#include "gui/document-base/GODocumentView.h"

class wxTopLevelWindow;

class GOGUIControl;
class GOGUIPanel;
class GOGUIPanelWidget;

class GOGUIPanelView : public wxScrolledWindow, public GODocumentView {
private:
  GOGUIPanelWidget *m_panelwidget;
  GOGUIPanel *m_panel;
  wxTopLevelWindow *m_TopWindow;
  wxSize m_Scroll;

  void OnSize(wxSizeEvent &event);
  void OnCharHook(wxKeyEvent &e);
  /** Handles the F11 accelerator of the panel window */
  void OnFullScreen(wxCommandEvent &event);

public:
  GOGUIPanelView(
    GODocumentBase *doc, GOGUIPanel *panel, wxTopLevelWindow *parent);
  ~GOGUIPanelView();

  void AddEvent(GOGUIControl *control);

  // creates a PanelView and a wxFrame filled with this PanelView
  static GOGUIPanelView *createWithFrame(
    GODocumentBase *doc, GOGUIPanel *panel);
  void SyncState();

  /**
   * Switches the panel window between full screen (no decorations, the
   * panel zoomed to fill the display) and its previous size. The state is
   * stored in the combination file of the organ with the window size.
   */
  void ToggleFullScreen();

  void Raise();
  bool Destroy();
  void RemoveView();

  DECLARE_EVENT_TABLE()
};

#endif
