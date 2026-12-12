//////////////////////////////////////////////////////////////////////
// NexaMap Editor - interface language (English / Portugues do Brasil)
//////////////////////////////////////////////////////////////////////
// English is the source language: every literal in the code stays in
// English and is translated at the UI boundary by TR() / the automatic
// window translator. With English selected nothing is touched: TR()
// returns its argument unchanged and no event filter is installed.
//
// The Portuguese table is data/lang/pt-BR.txt (one "english<TAB>portugues"
// pair per line, escapes \n \t \\). The same file is embedded in the
// executable as a resource, so the exe alone is enough; an external
// data/lang/pt-BR.txt (if present) takes precedence over the embedded one.
//
// Never translated: MCP tool names/parameters/results, log output,
// configuration keys, file names and names that come from game data
// (items, creatures, brushes, tilesets).
//////////////////////////////////////////////////////////////////////

#ifndef RME_I18N_H_
#define RME_I18N_H_

#include <string>
#include <wx/defs.h>
#include <wx/string.h>

class wxWindow;
class wxMenu;
class wxMenuBar;

namespace i18n {

	enum class Language {
		English = 0,
		Portuguese = 1,
	};

	// Reads Config::LANGUAGE, loads the translation table when needed and
	// installs the automatic window translator. Call once, after the data
	// directory is known and before any window is created.
	void Initialize();
	// Removes the event filter (call from wxApp::OnExit).
	void Shutdown();

	// Language preferred in the settings (what the Language menu shows).
	Language GetPreferredLanguage();
	// True when Portuguese is active in this session and the table is loaded.
	bool IsActive();

	// Saves the preference and applies it to the menus and open windows
	// right away (as far as possible). Shows a short notice in the new language.
	void SwitchLanguage(Language language, wxWindow* parent);

	// Translation of a UI string (exact entry, normalised entry, printf
	// pattern or known fragments). Returns the input when there is nothing
	// to translate or when English is active.
	wxString Translate(const wxString& text);

	// Translates the labels, titles, tooltips, tabs, columns and tool help of
	// a window and all of its children (not other top-level windows).
	void TranslateWindow(wxWindow* window);
	void TranslateMenu(wxMenu* menu);
	void TranslateMenuBar(wxMenuBar* menubar);

	// Number of loaded entries (for diagnostics).
	size_t EntryCount();

} // namespace i18n

// Short helpers used across the code base.
wxString TR(const char* text);
wxString TR(const wchar_t* text);
wxString TR(const wxString& text);
wxString TR(const std::string& text);

// Drop-in replacement for wxMessageBox() that translates message and caption.
// With English active it calls wxMessageBox() with exactly the same arguments.
// An empty caption means wxMessageBoxCaptionStr, as in wxMessageBox().
int TRMessageBox(const wxString& message, const wxString& caption = wxString(), long style = wxOK | wxCENTRE, wxWindow* parent = nullptr, int x = wxDefaultCoord, int y = wxDefaultCoord);

#endif
