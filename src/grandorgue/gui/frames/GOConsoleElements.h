/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOCONSOLEELEMENTS_H
#define GOCONSOLEELEMENTS_H

#include <vector>

#include <wx/string.h>

class GOCombinationElement;
class GOOrganModel;

/** A console element that the user can switch: a stop, a coupler etc. */
struct GOConsoleElement {
  GOCombinationElement *p_element;
  wxString m_name;
};

/** The elements of one manual, or the global ones */
struct GOConsoleSection {
  wxString m_name;
  std::vector<GOConsoleElement> m_elements;
};

/**
 * Collects the switchable elements of an organ, grouped by manual, for the
 * windows that show all of them without the organ panels (the Stops window
 * and the touch console).
 */
class GOConsoleElements {
public:
  /**
   * @param model the organ
   * @return one section per manual (the pedal first, if the organ has one)
   *   and a last section "Globals" with the tremulants, the global switches
   *   and the divisional couplers. Only the elements stored in the general
   *   combinations and controlled by the user are included.
   */
  static std::vector<GOConsoleSection> collect(GOOrganModel &model);
};

#endif /* GOCONSOLEELEMENTS_H */
