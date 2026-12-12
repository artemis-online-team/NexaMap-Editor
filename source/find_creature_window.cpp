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

#include "main.h"

#include "find_creature_window.h"
#include "creatures.h"

#include <wx/button.h>
#include <wx/listbox.h>
#include <wx/msgdlg.h>
#include <wx/radiobox.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include <algorithm>

namespace {
	// Remembered while the editor is open, so a second search starts from the last one.
	wxString findCreatureLastQuery;
	int findCreatureLastMatch = 0; // 0 = exact name, 1 = contains
	int findCreatureLastKind = 0; // 0 = monsters and NPCs, 1 = monsters, 2 = NPCs
}

FindCreatureDialog::FindCreatureDialog(wxWindow* parent, const wxString& title) :
	wxDialog(parent, wxID_ANY, title, wxDefaultPosition, wxSize(440, 540), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER) {
	for (auto it = g_creatures.begin(); it != g_creatures.end(); ++it) {
		const CreatureType* type = it->second;
		if (!type || type->name.empty()) {
			continue;
		}
		Entry entry;
		entry.name = wxString::FromUTF8(type->name);
		entry.lowered = entry.name.Lower();
		entry.npc = type->isNpc;
		entries.push_back(std::move(entry));
	}
	std::sort(entries.begin(), entries.end(), [](const Entry& left, const Entry& right) {
		const int byName = left.lowered.compare(right.lowered);
		if (byName != 0) {
			return byName < 0;
		}
		return !left.npc && right.npc;
	});

	auto* root = newd wxBoxSizer(wxVERTICAL);

	root->Add(newd wxStaticText(this, wxID_ANY, wxString::FromUTF8("Nome do monstro ou NPC:")), 0, wxLEFT | wxRIGHT | wxTOP, 8);
	name_text = newd wxTextCtrl(this, wxID_ANY, findCreatureLastQuery, wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER);
	name_text->SetToolTip(wxString::FromUTF8("Digite o nome (sem diferenciar maiúsculas). A lista abaixo filtra enquanto você digita; clique para escolher."));
	root->Add(name_text, 0, wxEXPAND | wxALL, 8);

	name_list = newd wxListBox(this, wxID_ANY, wxDefaultPosition, wxSize(-1, 260), 0, nullptr, wxLB_SINGLE | wxLB_ALWAYS_SB);
	root->Add(name_list, 1, wxEXPAND | wxLEFT | wxRIGHT, 8);

	const wxString matchChoices[] = { wxString::FromUTF8("Nome exato"), wxString::FromUTF8("Contém o texto") };
	match_box = newd wxRadioBox(this, wxID_ANY, wxString::FromUTF8("Comparação"), wxDefaultPosition, wxDefaultSize, 2, matchChoices, 2, wxRA_SPECIFY_COLS);
	match_box->SetSelection(findCreatureLastMatch);
	root->Add(match_box, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

	const wxString kindChoices[] = { wxString::FromUTF8("Monstros e NPCs"), wxString::FromUTF8("Só monstros"), wxString::FromUTF8("Só NPCs") };
	kind_box = newd wxRadioBox(this, wxID_ANY, wxString::FromUTF8("Tipo"), wxDefaultPosition, wxDefaultSize, 3, kindChoices, 3, wxRA_SPECIFY_COLS);
	kind_box->SetSelection(findCreatureLastKind);
	root->Add(kind_box, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

	auto* buttons = newd wxStdDialogButtonSizer();
	buttons->AddButton(newd wxButton(this, wxID_OK, "OK"));
	buttons->AddButton(newd wxButton(this, wxID_CANCEL, "Cancel"));
	buttons->Realize();
	root->Add(buttons, 0, wxALIGN_RIGHT | wxALL, 8);

	SetSizer(root);
	SetMinSize(wxSize(420, 440));
	Layout();
	CentreOnParent();

	name_text->Bind(wxEVT_TEXT, &FindCreatureDialog::OnText, this);
	name_text->Bind(wxEVT_TEXT_ENTER, &FindCreatureDialog::OnTextEnter, this);
	match_box->Bind(wxEVT_RADIOBOX, &FindCreatureDialog::OnOptionChange, this);
	kind_box->Bind(wxEVT_RADIOBOX, &FindCreatureDialog::OnOptionChange, this);
	name_list->Bind(wxEVT_LISTBOX, &FindCreatureDialog::OnListSelect, this);
	name_list->Bind(wxEVT_LISTBOX_DCLICK, &FindCreatureDialog::OnListDoubleClick, this);
	Bind(wxEVT_BUTTON, &FindCreatureDialog::OnClickOK, this, wxID_OK);

	RebuildList();
	name_text->SetFocus();
	name_text->SelectAll();
}

std::string FindCreatureDialog::getQuery() const {
	wxString value = name_text->GetValue();
	value.Trim(true).Trim(false);
	return std::string(value.ToUTF8());
}

bool FindCreatureDialog::isExact() const {
	return match_box->GetSelection() == 0;
}

CreatureSearchKind FindCreatureDialog::getKind() const {
	switch (kind_box->GetSelection()) {
		case 1:
			return CreatureSearchKind::Monsters;
		case 2:
			return CreatureSearchKind::Npcs;
		default:
			return CreatureSearchKind::Any;
	}
}

void FindCreatureDialog::RebuildList() {
	wxString filter = name_text->GetValue();
	filter.Trim(true).Trim(false);
	filter.MakeLower();
	const CreatureSearchKind kind = getKind();

	visible.clear();
	wxArrayString labels;
	for (size_t index = 0; index < entries.size(); ++index) {
		const Entry& entry = entries[index];
		if ((kind == CreatureSearchKind::Monsters && entry.npc) || (kind == CreatureSearchKind::Npcs && !entry.npc)) {
			continue;
		}
		if (!filter.empty() && entry.lowered.Find(filter) == wxNOT_FOUND) {
			continue;
		}
		visible.push_back(index);
		labels.Add(entry.npc ? entry.name + " (NPC)" : entry.name);
	}

	name_list->Freeze();
	name_list->Clear();
	if (!labels.empty()) {
		name_list->Append(labels);
	}
	// Highlight the exact name when it is in the list (does not change the text).
	for (size_t row = 0; row < visible.size(); ++row) {
		if (entries[visible[row]].lowered == filter) {
			name_list->SetSelection(static_cast<int>(row));
			name_list->EnsureVisible(static_cast<int>(row));
			break;
		}
	}
	name_list->Thaw();
}

void FindCreatureDialog::PickFromList(int selection) {
	if (selection == wxNOT_FOUND || selection < 0 || static_cast<size_t>(selection) >= visible.size()) {
		return;
	}
	// ChangeValue does not send wxEVT_TEXT, so the list keeps its rows.
	name_text->ChangeValue(entries[visible[static_cast<size_t>(selection)]].name);
}

void FindCreatureDialog::OnText(wxCommandEvent& WXUNUSED(event)) {
	RebuildList();
}

void FindCreatureDialog::OnTextEnter(wxCommandEvent& event) {
	OnClickOK(event);
}

void FindCreatureDialog::OnOptionChange(wxCommandEvent& WXUNUSED(event)) {
	RebuildList();
}

void FindCreatureDialog::OnListSelect(wxCommandEvent& event) {
	PickFromList(event.GetSelection());
}

void FindCreatureDialog::OnListDoubleClick(wxCommandEvent& event) {
	PickFromList(event.GetSelection());
	OnClickOK(event);
}

void FindCreatureDialog::OnClickOK(wxCommandEvent& WXUNUSED(event)) {
	if (getQuery().empty()) {
		TRMessageBox(wxString::FromUTF8("Digite o nome de um monstro ou NPC (ou escolha na lista)."), GetTitle(), wxOK | wxICON_INFORMATION, this);
		name_text->SetFocus();
		return;
	}
	findCreatureLastQuery = name_text->GetValue();
	findCreatureLastMatch = match_box->GetSelection();
	findCreatureLastKind = kind_box->GetSelection();
	EndModal(wxID_OK);
}
