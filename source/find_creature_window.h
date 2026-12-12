//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Remere's Map Editor is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <http://www.gnu.org/licenses/>.
//////////////////////////////////////////////////////////////////////

#ifndef RME_FIND_CREATURE_WINDOW_H_
#define RME_FIND_CREATURE_WINDOW_H_

#include "map.h"

#include <wx/dialog.h>

#include <string>
#include <vector>

class wxListBox;
class wxRadioBox;
class wxTextCtrl;

// Search > Find Creature...: asks for a monster/NPC name (with the names loaded in the
// creature database, filtered while typing), the match mode and the creature kind.
class FindCreatureDialog : public wxDialog {
public:
	FindCreatureDialog(wxWindow* parent, const wxString& title);

	// UTF-8 name typed or picked from the list (trimmed).
	std::string getQuery() const;
	bool isExact() const;
	CreatureSearchKind getKind() const;

private:
	struct Entry {
		wxString name;
		wxString lowered;
		bool npc = false;
	};

	void RebuildList();
	void PickFromList(int selection);

	void OnText(wxCommandEvent& event);
	void OnTextEnter(wxCommandEvent& event);
	void OnOptionChange(wxCommandEvent& event);
	void OnListSelect(wxCommandEvent& event);
	void OnListDoubleClick(wxCommandEvent& event);
	void OnClickOK(wxCommandEvent& event);

	std::vector<Entry> entries;
	std::vector<size_t> visible;
	wxTextCtrl* name_text = nullptr;
	wxListBox* name_list = nullptr;
	wxRadioBox* match_box = nullptr;
	wxRadioBox* kind_box = nullptr;
};

#endif
