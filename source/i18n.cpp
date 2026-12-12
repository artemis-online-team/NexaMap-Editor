//////////////////////////////////////////////////////////////////////
// NexaMap Editor - interface language (English / Portugues do Brasil)
// See i18n.h for the overview.
//////////////////////////////////////////////////////////////////////

#include "main.h"

#include "i18n.h"
#include "settings.h"
#include "gui.h"

#include <wx/anybutton.h>
#include <wx/aui/framemanager.h>
#include <wx/aui/auibar.h>
#include <wx/aui/auibook.h>
#include <wx/bookctrl.h>
#include <wx/choicebk.h>
#include <wx/collpane.h>
#include <wx/dataview.h>
#include <wx/display.h>
#include <wx/eventfilter.h>
#include <wx/msgdlg.h>
#include <wx/grid.h>
#include <wx/hyperlink.h>
#include <wx/listctrl.h>
#include <wx/radiobox.h>
#include <wx/radiobut.h>
#include <wx/statbox.h>
#include <wx/textentry.h>
#include <wx/timer.h>
#include <wx/toolbar.h>
#include <wx/tooltip.h>
#include <wx/weakref.h>
#include <wx/wfstream.h>
#include <wx/txtstrm.h>

#include <cwctype>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef __WXMSW__
	#include <wx/msw/wrapwin.h> // windows.h without winsock.h (unity build safe)
#endif

namespace {

	using i18n::Language;

	struct Pattern {
		std::vector<std::wstring> lits; // literal text around the placeholders (size = placeholders + 1)
		std::vector<wchar_t> convs; // printf conversion of each placeholder
		std::vector<std::wstring> outLits; // same for the translation
	};

	struct Table {
		std::unordered_map<std::wstring, std::wstring> exact;
		std::unordered_map<std::wstring, std::wstring> reverse; // portugues -> english (exact entries only)
		std::unordered_set<std::wstring> values;
		std::vector<Pattern> patterns;
		std::unordered_map<std::wstring, std::vector<size_t>> patternIndex; // first 4 chars of the leading literal
		std::vector<size_t> patternOthers;
		// key prefix (3 chars) -> (key, value), longest first. Pieces that may appear inside a longer message.
		std::unordered_map<std::wstring, std::vector<std::pair<std::wstring, std::wstring>>> fragments;
		std::unordered_map<std::wstring, std::pair<bool, std::wstring>> cache;
	};

	std::unique_ptr<Table> g_table;
	Language g_preferred = Language::English;
	Language g_active = Language::English;
	bool g_tableTried = false;
	bool g_inWalk = false;

	constexpr size_t CACHE_LIMIT = 50000;

	// ------------------------------------------------------------------
	// Text helpers
	// ------------------------------------------------------------------

	std::wstring Unescape(const std::wstring& s) {
		std::wstring out;
		out.reserve(s.size());
		for (size_t i = 0; i < s.size(); ++i) {
			wchar_t c = s[i];
			if (c == L'\\' && i + 1 < s.size()) {
				wchar_t n = s[++i];
				switch (n) {
					case L'n':
						out += L'\n';
						break;
					case L't':
						out += L'\t';
						break;
					case L'r':
						out += L'\r';
						break;
					case L'\\':
						out += L'\\';
						break;
					default:
						out += L'\\';
						out += n;
						break;
				}
			} else {
				out += c;
			}
		}
		return out;
	}

	// Splits a printf format string. Returns false when there is no placeholder.
	bool SplitPrintf(const std::wstring& s, std::vector<std::wstring>& lits, std::vector<wchar_t>& convs) {
		lits.assign(1, std::wstring());
		convs.clear();
		for (size_t i = 0; i < s.size(); ++i) {
			wchar_t c = s[i];
			if (c != L'%') {
				lits.back() += c;
				continue;
			}
			if (i + 1 < s.size() && s[i + 1] == L'%') {
				lits.back() += L'%';
				++i;
				continue;
			}
			size_t j = i + 1;
			while (j < s.size() && wcschr(L"-+#0", s[j])) {
				++j;
			}
			while (j < s.size() && (iswdigit(s[j]) || s[j] == L'*')) {
				++j;
			}
			if (j < s.size() && s[j] == L'.') {
				++j;
				while (j < s.size() && (iswdigit(s[j]) || s[j] == L'*')) {
					++j;
				}
			}
			if (s.compare(j, 3, L"I64") == 0) {
				j += 3;
			} else {
				while (j < s.size() && wcschr(L"hlzjtL", s[j])) {
					++j;
				}
			}
			if (j < s.size() && wcschr(L"diouxXeEfFgGcsp", s[j])) {
				convs.push_back(s[j]);
				lits.emplace_back();
				i = j;
			} else {
				lits.back() += c; // a lone '%' that is not a conversion
			}
		}
		return !convs.empty();
	}

	bool LooksNumeric(const std::wstring& s, wchar_t conv) {
		if (s.empty() || s.size() > 32) {
			return false;
		}
		for (wchar_t c : s) {
			if (iswdigit(c) || c == L'-' || c == L'+' || c == L'.' || c == L',' || c == L' ') {
				continue;
			}
			if ((conv == L'x' || conv == L'X' || conv == L'p') && iswxdigit(c)) {
				continue;
			}
			if ((conv == L'e' || conv == L'E' || conv == L'g' || conv == L'G' || conv == L'f' || conv == L'F') && (c == L'e' || c == L'E' || c == L'n' || c == L'a' || c == L'i' || c == L'f')) {
				continue; // exponents, nan, inf
			}
			return false;
		}
		return true;
	}

	size_t LetterCount(const std::wstring& s) {
		size_t n = 0;
		for (wchar_t c : s) {
			if (iswalpha(c)) {
				++n;
			}
		}
		return n;
	}

	bool MatchPattern(const Pattern& p, const std::wstring& s, std::wstring& out) {
		const auto& L = p.lits;
		const size_t n = p.convs.size();
		if (s.size() < L[0].size() || s.compare(0, L[0].size(), L[0]) != 0) {
			return false;
		}
		size_t pos = L[0].size();
		std::vector<std::wstring> caps;
		caps.reserve(n);
		for (size_t i = 1; i <= n; ++i) {
			const std::wstring& lit = L[i];
			const wchar_t conv = p.convs[i - 1];
			const bool text = conv == L's' || conv == L'c';
			size_t found;
			if (i == n) {
				if (s.size() < pos + lit.size()) {
					return false;
				}
				found = s.size() - lit.size();
				if (!lit.empty() && s.compare(found, lit.size(), lit) != 0) {
					return false;
				}
			} else if (lit.empty()) {
				return false; // two placeholders side by side: ambiguous
			} else {
				found = s.find(lit, pos + (text ? 0 : 1));
				if (found == std::wstring::npos) {
					return false;
				}
			}
			std::wstring cap = s.substr(pos, found - pos);
			if (!text && !LooksNumeric(cap, conv)) {
				return false;
			}
			if (conv == L'c' && cap.size() != 1) {
				return false;
			}
			caps.push_back(std::move(cap));
			pos = found + lit.size();
		}
		out = p.outLits[0];
		for (size_t i = 0; i < n; ++i) {
			out += caps[i];
			out += p.outLits[i + 1];
		}
		return true;
	}

	std::wstring StripMnemonics(const std::wstring& s) {
		std::wstring out;
		out.reserve(s.size());
		for (size_t i = 0; i < s.size(); ++i) {
			if (s[i] == L'&') {
				if (i + 1 < s.size() && s[i + 1] == L'&') {
					out += L'&';
					++i;
				}
				continue;
			}
			out += s[i];
		}
		return out;
	}

	bool IsSpace(wchar_t c) {
		return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n';
	}

	// ------------------------------------------------------------------
	// Lookup
	// ------------------------------------------------------------------

	using Map = std::unordered_map<std::wstring, std::wstring>;

	// Exact entry plus the cheap normalisations (accelerator, mnemonic,
	// surrounding whitespace, trailing ":" / "..." and wrapped lines).
	bool LookupNormalized(const Map& map, const std::wstring& s, std::wstring& out, int depth) {
		if (s.empty() || depth > 4) {
			return false;
		}
		auto it = map.find(s);
		if (it != map.end()) {
			out = it->second;
			return true;
		}
		const size_t tab = s.find(L'\t');
		if (tab != std::wstring::npos) {
			std::wstring left;
			if (tab > 0 && LookupNormalized(map, s.substr(0, tab), left, depth + 1)) {
				out = left + s.substr(tab);
				return true;
			}
			return false;
		}
		if (s.find(L'&') != std::wstring::npos) {
			const std::wstring stripped = StripMnemonics(s);
			if (stripped != s && LookupNormalized(map, stripped, out, depth + 1)) {
				return true;
			}
		}
		size_t b = 0, e = s.size();
		while (b < e && IsSpace(s[b])) {
			++b;
		}
		while (e > b && IsSpace(s[e - 1])) {
			--e;
		}
		if (b == e) {
			return false;
		}
		if (b > 0 || e < s.size()) {
			std::wstring core;
			if (LookupNormalized(map, s.substr(b, e - b), core, depth + 1)) {
				out = s.substr(0, b) + core + s.substr(e);
				return true;
			}
			return false;
		}
		static const wchar_t* const suffixes[] = { L"...", L"…", L":", L"?", L"!", L"." };
		for (const wchar_t* suffix : suffixes) {
			const size_t len = wcslen(suffix);
			if (s.size() > len && s.compare(s.size() - len, len, suffix) == 0) {
				std::wstring base;
				if (LookupNormalized(map, s.substr(0, s.size() - len), base, depth + 1)) {
					out = base + suffix;
					return true;
				}
			}
		}
		// The key has ":" but the label does not (or the other way around).
		{
			auto it2 = map.find(s + L":");
			if (it2 != map.end() && !it2->second.empty() && it2->second.back() == L':') {
				out = it2->second.substr(0, it2->second.size() - 1);
				return true;
			}
		}
		// Static text wrapped by wxStaticText::Wrap() has extra line breaks.
		if (s.find(L'\n') != std::wstring::npos) {
			std::wstring flat;
			flat.reserve(s.size());
			for (wchar_t c : s) {
				if (c == L'\n') {
					if (!flat.empty() && flat.back() != L' ') {
						flat += L' ';
					}
				} else {
					flat += c;
				}
			}
			auto it3 = map.find(flat);
			if (it3 != map.end()) {
				out = it3->second;
				return true;
			}
		}
		return false;
	}

	bool LookupPatterns(const Table& t, const std::wstring& s, std::wstring& out) {
		if (s.size() >= 4) {
			auto it = t.patternIndex.find(s.substr(0, 4));
			if (it != t.patternIndex.end()) {
				for (size_t idx : it->second) {
					if (MatchPattern(t.patterns[idx], s, out)) {
						return true;
					}
				}
			}
		}
		for (size_t idx : t.patternOthers) {
			if (MatchPattern(t.patterns[idx], s, out)) {
				return true;
			}
		}
		return false;
	}

	// Replaces every known piece (sentence or fragment) found inside a longer
	// message composed at runtime, e.g. "Could not open file '" + name + "'.".
	bool LookupFragments(const Table& t, const std::wstring& s, std::wstring& out) {
		if (s.size() < 8 || t.fragments.empty()) {
			return false;
		}
		out.clear();
		out.reserve(s.size() + s.size() / 4);
		size_t i = 0;
		int hits = 0;
		while (i < s.size()) {
			const bool boundary = i == 0 || !iswalnum(s[i - 1]);
			bool matched = false;
			if (boundary && i + 3 <= s.size()) {
				auto it = t.fragments.find(s.substr(i, 3));
				if (it != t.fragments.end()) {
					for (const auto& [key, value] : it->second) {
						if (key.size() <= s.size() - i && s.compare(i, key.size(), key) == 0) {
							const size_t end = i + key.size();
							if (end == s.size() || !iswalnum(s[end]) || !iswalnum(key.back())) {
								out += value;
								i = end;
								++hits;
								matched = true;
								break;
							}
						}
					}
				}
			}
			if (!matched) {
				out += s[i];
				++i;
			}
		}
		return hits > 0;
	}

	bool LookupForward(const std::wstring& s, std::wstring& out) {
		Table& t = *g_table;
		auto cached = t.cache.find(s);
		if (cached != t.cache.end()) {
			if (cached->second.first) {
				out = cached->second.second;
			}
			return cached->second.first;
		}
		bool ok = false;
		if (t.values.count(s) == 0) { // never translate what is already a translation
			ok = LookupNormalized(t.exact, s, out, 0);
			if (!ok) {
				ok = LookupPatterns(t, s, out);
			}
			if (!ok) {
				// Patterns may still match once surrounding whitespace is removed.
				size_t b = 0, e = s.size();
				while (b < e && IsSpace(s[b])) {
					++b;
				}
				while (e > b && IsSpace(s[e - 1])) {
					--e;
				}
				if ((b > 0 || e < s.size()) && e > b) {
					std::wstring core;
					if (LookupPatterns(t, s.substr(b, e - b), core)) {
						out = s.substr(0, b) + core + s.substr(e);
						ok = true;
					}
				}
			}
			if (!ok) {
				ok = LookupFragments(t, s, out);
			}
			if (ok && out == s) {
				ok = false;
			}
		}
		if (t.cache.size() > CACHE_LIMIT) {
			t.cache.clear();
		}
		t.cache.emplace(s, std::make_pair(ok, ok ? out : std::wstring()));
		return ok;
	}

	// ------------------------------------------------------------------
	// Loading
	// ------------------------------------------------------------------

	bool ReadEmbeddedTable(std::string& data) {
#ifdef __WXMSW__
		HRSRC res = FindResourceW(nullptr, L"NEXAMAP_LANG_PTBR", MAKEINTRESOURCEW(10) /* RT_RCDATA */);
		if (!res) {
			return false;
		}
		HGLOBAL handle = LoadResource(nullptr, res);
		const DWORD size = SizeofResource(nullptr, res);
		const void* ptr = handle ? LockResource(handle) : nullptr;
		if (!ptr || size == 0) {
			return false;
		}
		data.assign(static_cast<const char*>(ptr), size);
		return true;
#else
		(void)data;
		return false;
#endif
	}

	bool ReadExternalTable(std::string& data, wxString& path) {
		wxFileName file(g_gui.GetDataDirectory(), "pt-BR.txt");
		file.AppendDir("lang");
		if (!file.FileExists()) {
			return false;
		}
		path = file.GetFullPath();
		wxFFile f(path, "rb");
		if (!f.IsOpened()) {
			return false;
		}
		const wxFileOffset len = f.Length();
		if (len <= 0) {
			return false;
		}
		data.resize(static_cast<size_t>(len));
		return f.Read(data.data(), data.size()) == data.size();
	}

	void AddFragment(Table& t, const std::wstring& key, const std::wstring& value) {
		if (key.size() < 3) {
			return;
		}
		t.fragments[key.substr(0, 3)].emplace_back(key, value);
	}

	std::unique_ptr<Table> ParseTable(const std::string& utf8) {
		auto table = std::make_unique<Table>();
		const wxString all = wxString::FromUTF8(utf8.data(), utf8.size());
		const std::wstring text = all.ToStdWstring();
		size_t pos = 0;
		size_t lineNo = 0;
		size_t skipped = 0;
		while (pos < text.size()) {
			size_t end = text.find(L'\n', pos);
			if (end == std::wstring::npos) {
				end = text.size();
			}
			std::wstring line = text.substr(pos, end - pos);
			pos = end + 1;
			++lineNo;
			if (!line.empty() && line.back() == L'\r') {
				line.pop_back();
			}
			if (lineNo == 1 && !line.empty() && line[0] == 0xFEFF) {
				line.erase(0, 1);
			}
			if (line.empty() || line[0] == L'#') {
				continue;
			}
			bool fragment = false;
			if (line[0] == L'~') {
				fragment = true;
				line.erase(0, 1);
			}
			const size_t sep = line.find(L'\t');
			if (sep == std::wstring::npos) {
				++skipped;
				continue;
			}
			const std::wstring key = Unescape(line.substr(0, sep));
			const std::wstring value = Unescape(line.substr(sep + 1));
			if (key.empty() || value.empty()) {
				continue;
			}
			if (key == value) {
				// Same text in both languages: only tells the way back to English
				// that this text is already English (e.g. "RAW" vs "Raw" -> "RAW").
				table->reverse[value] = key;
				continue;
			}
			table->exact[key] = value;
			table->reverse.emplace(value, key);
			table->values.insert(value);

			std::vector<std::wstring> lits, outLits;
			std::vector<wchar_t> convs, outConvs;
			if (SplitPrintf(key, lits, convs)) {
				if (SplitPrintf(value, outLits, outConvs) && outConvs.size() == convs.size()) {
					size_t literalLetters = 0;
					for (const auto& lit : lits) {
						literalLetters += LetterCount(lit);
					}
					if (literalLetters >= 3) {
						Pattern p { std::move(lits), std::move(convs), std::move(outLits) };
						const size_t idx = table->patterns.size();
						if (p.lits[0].size() >= 4) {
							table->patternIndex[p.lits[0].substr(0, 4)].push_back(idx);
						} else {
							table->patternOthers.push_back(idx);
						}
						table->patterns.push_back(std::move(p));
					}
				} else {
					++skipped;
				}
				continue; // format strings are never used as fragments
			}

			// Pieces that can be found inside longer messages: marked fragments
			// and whole sentences (at least three words ending with punctuation).
			size_t words = 0;
			bool inWord = false;
			for (wchar_t c : key) {
				if (iswalpha(c)) {
					if (!inWord) {
						++words;
					}
					inWord = true;
				} else {
					inWord = false;
				}
			}
			size_t last = key.find_last_not_of(L" \t\r\n");
			const bool sentence = words >= 3 && last != std::wstring::npos && wcschr(L".!?:", key[last]) != nullptr;
			if ((fragment && words >= 1 && key.size() >= 5) || sentence) {
				AddFragment(*table, key, value);
			}
		}
		for (auto& [prefix, list] : table->fragments) {
			std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
		}
		std::cerr << "[i18n] pt-BR: " << table->exact.size() << " entries, " << table->patterns.size() << " patterns";
		if (skipped) {
			std::cerr << ", " << skipped << " invalid lines skipped";
		}
		std::cerr << std::endl;
		return table;
	}

	bool EnsureTable() {
		if (g_table) {
			return true;
		}
		if (g_tableTried) {
			return false;
		}
		g_tableTried = true;
		std::string data;
		wxString path;
		if (ReadExternalTable(data, path)) {
			std::cerr << "[i18n] Loading " << path.ToStdString(wxConvUTF8) << std::endl;
		} else if (ReadEmbeddedTable(data)) {
			std::cerr << "[i18n] Loading the embedded pt-BR table" << std::endl;
		} else {
			std::cerr << "[i18n] pt-BR table not found (data/lang/pt-BR.txt)" << std::endl;
			return false;
		}
		g_table = ParseTable(data);
		if (g_table->exact.empty()) {
			g_table.reset();
			return false;
		}
		return true;
	}

	// ------------------------------------------------------------------
	// Window walker
	// ------------------------------------------------------------------

	using TranslateFn = bool (*)(const wxString& in, wxString& out);

	bool ForwardFn(const wxString& in, wxString& out) {
		if (in.empty() || !g_table) {
			return false;
		}
		std::wstring o;
		if (!LookupForward(in.ToStdWstring(), o)) {
			return false;
		}
		out = wxString(o);
		return out != in;
	}

	bool ReverseFn(const wxString& in, wxString& out) {
		if (in.empty() || !g_table) {
			return false;
		}
		std::wstring o;
		if (!LookupNormalized(g_table->reverse, in.ToStdWstring(), o, 0)) {
			return false;
		}
		out = wxString(o);
		return out != in;
	}

	struct WalkState {
		TranslateFn fn;
		bool visibleOnly;
		std::vector<wxWindow*> relayout;
	};

	void MarkChanged(WalkState& st, wxWindow* w) {
		w->InvalidateBestSize();
		wxWindow* parent = w->GetParent();
		if (parent && std::find(st.relayout.begin(), st.relayout.end(), parent) == st.relayout.end()) {
			st.relayout.push_back(parent);
		}
	}

	void TranslateLabel(WalkState& st, wxWindow* w) {
		const wxString label = w->GetLabel();
		wxString t;
		if (!st.fn(label, t)) {
			return;
		}
		auto* text = wxDynamicCast(w, wxStaticText);
		const int wrapWidth = text && label.Contains("\n") && !t.Contains("\n") ? w->GetSize().GetWidth() : -1;
		w->SetLabel(t);
		if (wrapWidth > 20) {
			text->Wrap(wrapWidth);
		}
		MarkChanged(st, w);
	}

	void TranslateTree(WalkState& st, wxWindow* w) {
		if (!w || w->IsBeingDeleted() || !w->GetHandle()) {
			return;
		}
		if (wxDynamicCast(w, wxGLCanvas)) {
			return;
		}
		wxString t;
		if (wxToolTip* tip = w->GetToolTip()) {
			if (st.fn(tip->GetTip(), t)) {
				w->SetToolTip(t);
			}
		}
		if (auto* tlw = wxDynamicCast(w, wxTopLevelWindow)) {
			if (st.fn(tlw->GetTitle(), t)) {
				tlw->SetTitle(t);
			}
		} else if (auto* radio = wxDynamicCast(w, wxRadioBox)) {
			TranslateLabel(st, w);
			for (unsigned int i = 0; i < radio->GetCount(); ++i) {
				if (st.fn(radio->GetString(i), t)) {
					radio->SetString(i, t);
					MarkChanged(st, w);
				}
			}
		} else if (wxDynamicCast(w, wxStaticText) || wxDynamicCast(w, wxAnyButton) || wxDynamicCast(w, wxCheckBox) || wxDynamicCast(w, wxRadioButton) || wxDynamicCast(w, wxStaticBox) || wxDynamicCast(w, wxHyperlinkCtrl) || wxDynamicCast(w, wxCollapsiblePane)) {
			TranslateLabel(st, w);
		}

		if (auto* entry = dynamic_cast<wxTextEntryBase*>(w)) {
			const wxString hint = entry->GetHint();
			if (!hint.empty() && st.fn(hint, t)) {
				entry->SetHint(t);
			}
		}

		if (auto* book = wxDynamicCast(w, wxBookCtrlBase)) {
			// wxChoicebook pages are tileset names in the brush palettes (game data,
			// also used as lookup keys), so they are left alone.
			if (!wxDynamicCast(w, wxChoicebook)) {
				for (size_t i = 0; i < book->GetPageCount(); ++i) {
					if (st.fn(book->GetPageText(i), t)) {
						book->SetPageText(i, t);
					}
				}
			}
		}
		if (auto* list = wxDynamicCast(w, wxListCtrl)) {
			if (list->InReportView()) {
				for (int i = 0; i < list->GetColumnCount(); ++i) {
					wxListItem item;
					item.SetMask(wxLIST_MASK_TEXT);
					if (list->GetColumn(i, item) && st.fn(item.GetText(), t)) {
						item.SetText(t);
						list->SetColumn(i, item);
					}
				}
			}
		}
		if (auto* view = wxDynamicCast(w, wxDataViewCtrl)) {
			for (unsigned int i = 0; i < view->GetColumnCount(); ++i) {
				wxDataViewColumn* column = view->GetColumn(i);
				if (column && st.fn(column->GetTitle(), t)) {
					column->SetTitle(t);
				}
			}
		}
		if (auto* grid = wxDynamicCast(w, wxGrid)) {
			for (int i = 0; i < grid->GetNumberCols(); ++i) {
				if (st.fn(grid->GetColLabelValue(i), t)) {
					grid->SetColLabelValue(i, t);
				}
			}
		}
		if (auto* aui = wxDynamicCast(w, wxAuiToolBar)) {
			bool realize = false;
			for (size_t i = 0; i < aui->GetToolCount(); ++i) {
				wxAuiToolBarItem* item = aui->FindToolByIndex(static_cast<int>(i));
				if (!item) {
					continue;
				}
				if (st.fn(item->GetShortHelp(), t)) {
					item->SetShortHelp(t);
				}
				if (st.fn(item->GetLongHelp(), t)) {
					item->SetLongHelp(t);
				}
				if (st.fn(item->GetLabel(), t)) {
					item->SetLabel(t);
					realize = true;
				}
			}
			if (realize) {
				aui->Realize();
			}
		} else if (auto* bar = wxDynamicCast(w, wxToolBar)) {
			for (size_t i = 0; i < bar->GetToolsCount(); ++i) {
				const wxToolBarToolBase* tool = bar->GetToolByPos(static_cast<int>(i));
				if (!tool) {
					continue;
				}
				if (st.fn(tool->GetShortHelp(), t)) {
					bar->SetToolShortHelp(tool->GetId(), t);
				}
				if (st.fn(tool->GetLongHelp(), t)) {
					bar->SetToolLongHelp(tool->GetId(), t);
				}
			}
		}
		// Status bars are not walked: their texts mix UI words with map data and
		// are translated where they are set (GUI::SetStatusText, MapCanvas).

		for (wxWindow* child : w->GetChildren()) {
			if (!child || child->IsTopLevel()) {
				continue;
			}
			if (st.visibleOnly && !child->IsShown()) {
				continue;
			}
			TranslateTree(st, child);
		}
	}

	// Lets a dialog grow when the translated texts need more room.
	bool CanGrow(wxWindow* top) {
		return top && wxDynamicCast(top, wxDialog) && top->GetSizer() && !static_cast<wxTopLevelWindow*>(top)->IsMaximized();
	}

	// Grows a dialog only by what the translated labels added to its fitting
	// size (before = fitting size with the original labels), so dialogs that
	// were deliberately sized smaller or larger than their sizer keep that.
	void GrowToFit(wxTopLevelWindow* tlw, const wxSize& before) {
		if (!CanGrow(tlw)) {
			return;
		}
		const wxSize fit = tlw->GetSizer()->ComputeFittingWindowSize(tlw);
		const wxSize grow(std::max(0, fit.x - before.x), std::max(0, fit.y - before.y));
		if (grow.x == 0 && grow.y == 0) {
			tlw->Layout();
			return;
		}
		const wxSize cur = tlw->GetSize();
		wxSize size(cur.x + grow.x, cur.y + grow.y);
		const int displayIndex = wxDisplay::GetFromWindow(tlw);
		const wxRect area = wxDisplay(displayIndex == wxNOT_FOUND ? 0u : static_cast<unsigned int>(displayIndex)).GetClientArea();
		size.x = std::min(size.x, area.width);
		size.y = std::min(size.y, area.height);
		const wxSize minSize = tlw->GetMinSize();
		if (minSize.IsFullySpecified()) {
			tlw->SetMinSize(wxSize(std::min(minSize.x + grow.x, area.width), std::min(minSize.y + grow.y, area.height)));
		}
		if (size != cur) {
			wxPoint pos = tlw->GetPosition();
			pos.x -= (size.x - cur.x) / 2;
			pos.y -= (size.y - cur.y) / 2;
			pos.x = std::max(area.x, std::min(pos.x, area.GetRight() - size.x + 1));
			pos.y = std::max(area.y, std::min(pos.y, area.GetBottom() - size.y + 1));
			tlw->SetSize(wxRect(pos, size));
		}
		tlw->Layout();
	}

	void RunWalk(wxWindow* root, TranslateFn fn, bool visibleOnly, bool grow) {
		if (!root || g_inWalk) {
			return;
		}
		g_inWalk = true;
		wxWindow* top = wxGetTopLevelParent(root);
		const bool canGrow = grow && CanGrow(top);
		const wxSize before = canGrow ? top->GetSizer()->ComputeFittingWindowSize(top) : wxDefaultSize;
		WalkState st { fn, visibleOnly, {} };
		TranslateTree(st, root);
		for (wxWindow* parent : st.relayout) {
			parent->Layout();
		}
		if (!st.relayout.empty() && top) {
			top->Layout();
			if (canGrow) {
				GrowToFit(static_cast<wxTopLevelWindow*>(top), before);
			}
		}
		g_inWalk = false;
	}

	// withTitle = false for menubar menus: on MSW wxMenu::SetTitle inserts a
	// title item into the drop-down, and their label lives in the menubar.
	void WalkMenu(wxMenu* menu, TranslateFn fn, bool withTitle = true) {
		if (!menu) {
			return;
		}
		wxString t;
		if (withTitle && fn(menu->GetTitle(), t)) {
			menu->SetTitle(t);
		}
		for (wxMenuItem* item : menu->GetMenuItems()) {
			if (!item || item->IsSeparator()) {
				continue;
			}
			if (fn(item->GetItemLabel(), t)) {
				item->SetItemLabel(t);
			}
			if (fn(item->GetHelp(), t)) {
				item->SetHelp(t);
			}
			if (item->GetSubMenu()) {
				WalkMenu(item->GetSubMenu(), fn);
			}
		}
	}

	void WalkMenuBar(wxMenuBar* bar, TranslateFn fn) {
		if (!bar) {
			return;
		}
		wxString t;
		for (size_t i = 0; i < bar->GetMenuCount(); ++i) {
			// MainMenuBar clears the menu titles after Append, so GetMenuLabel()
			// can be empty: read the label shown by the native menubar instead.
			wxString label = bar->GetMenuLabel(i);
#ifdef __WXMSW__
			if (label.empty() && bar->IsAttached() && bar->GetHMenu()) {
				wchar_t buffer[256] = {};
				if (::GetMenuStringW(static_cast<HMENU>(bar->GetHMenu()), static_cast<UINT>(i), buffer, 256, MF_BYPOSITION) > 0) {
					label = buffer;
				}
			}
#endif
			if (fn(label, t)) {
				bar->SetMenuLabel(i, t);
			}
			WalkMenu(bar->GetMenu(i), fn, false);
		}
	}

	void WalkPaneCaptions(TranslateFn fn) {
		wxAuiManager* manager = g_gui.GetAuiManager();
		if (!manager) {
			return;
		}
		bool changed = false;
		wxString t;
		wxAuiPaneInfoArray& panes = manager->GetAllPanes();
		for (size_t i = 0; i < panes.GetCount(); ++i) {
			if (fn(panes.Item(i).caption, t)) {
				panes.Item(i).Caption(t);
				changed = true;
			}
		}
		if (changed) {
			manager->Update();
		}
	}

	void WalkAllTopLevelWindows(TranslateFn fn, bool visibleOnly) {
		for (wxWindow* tlw : wxTopLevelWindows) {
			if (!tlw || tlw->IsBeingDeleted() || (visibleOnly && !tlw->IsShown())) {
				continue;
			}
			RunWalk(tlw, fn, visibleOnly, false);
		}
	}

	// ------------------------------------------------------------------
	// Automatic translator: windows when they are shown, popup menus when they
	// open, and a light periodic pass for labels changed at runtime.
	// ------------------------------------------------------------------

	// Child windows receive wxEVT_SHOW while they are still being created
	// (WS_VISIBLE inside CreateWindowEx), so they are only remembered here and
	// walked later from the event loop, once fully constructed.
	std::vector<wxWeakRef<wxWindow>> g_pendingShown;
	bool g_pendingScheduled = false;

	void FlushPendingShown() {
		g_pendingScheduled = false;
		std::vector<wxWeakRef<wxWindow>> pending;
		pending.swap(g_pendingShown);
		if (g_active != Language::Portuguese) {
			return;
		}
		for (auto& ref : pending) {
			wxWindow* w = ref.get();
			if (w && !w->IsBeingDeleted() && w->IsShownOnScreen()) {
				RunWalk(w, ForwardFn, false, false);
			}
		}
	}

	class AutoTranslator : public wxEventFilter {
	public:
		int FilterEvent(wxEvent& event) override {
			const wxEventType type = event.GetEventType();
			if (type == wxEVT_SHOW) {
				auto* w = wxDynamicCast(event.GetEventObject(), wxWindow);
				if (w && !g_inWalk && static_cast<wxShowEvent&>(event).IsShown()) {
					if (w->IsTopLevel()) {
						// Top-level windows are complete when Show() is called: translate
						// before they become visible so the layout can grow in time.
						RunWalk(w, ForwardFn, false, true);
					} else {
						wxWindow* top = wxGetTopLevelParent(w);
						if (top && top->IsShown() && !top->IsBeingDeleted()) {
							g_pendingShown.emplace_back(w);
							if (!g_pendingScheduled && wxTheApp) {
								g_pendingScheduled = true;
								wxTheApp->CallAfter([] { FlushPendingShown(); });
							}
						}
					}
				}
			} else if (type == wxEVT_MENU_OPEN) {
				if (wxMenu* menu = static_cast<wxMenuEvent&>(event).GetMenu()) {
					WalkMenu(menu, ForwardFn);
				}
			}
			return Event_Skip;
		}
	};

	class PeriodicTranslator : public wxTimer {
	public:
		void Notify() override {
			if (g_active == Language::Portuguese) {
				WalkAllTopLevelWindows(ForwardFn, true);
			}
		}
	};

	AutoTranslator* g_filter = nullptr;
	PeriodicTranslator* g_timer = nullptr;

	void StartAutoTranslator() {
		if (!g_filter) {
			g_filter = new AutoTranslator();
			wxEvtHandler::AddFilter(g_filter);
		}
		if (!g_timer) {
			g_timer = new PeriodicTranslator();
			g_timer->Start(800);
		}
	}

	void StopAutoTranslator() {
		if (g_timer) {
			g_timer->Stop();
			delete g_timer;
			g_timer = nullptr;
		}
		if (g_filter) {
			wxEvtHandler::RemoveFilter(g_filter);
			delete g_filter;
			g_filter = nullptr;
		}
	}

} // namespace

namespace i18n {

	void Initialize() {
		const int configured = g_settings.getInteger(Config::LANGUAGE);
		g_preferred = configured == 1 ? Language::Portuguese : Language::English;
		g_active = Language::English;
		if (g_preferred == Language::Portuguese) {
			if (EnsureTable()) {
				g_active = Language::Portuguese;
				StartAutoTranslator();
				std::cerr << "[i18n] Interface language: Portuguese (Brazil)" << std::endl;
			} else {
				std::cerr << "[i18n] Portuguese selected but no translation table was found; using English" << std::endl;
			}
		}
	}

	void Shutdown() {
		StopAutoTranslator();
	}

	Language GetPreferredLanguage() {
		return g_preferred;
	}

	bool IsActive() {
		return g_active == Language::Portuguese && g_table != nullptr;
	}

	size_t EntryCount() {
		return g_table ? g_table->exact.size() : 0;
	}

	wxString Translate(const wxString& text) {
		if (!IsActive() || text.empty()) {
			return text;
		}
		std::wstring out;
		if (LookupForward(text.ToStdWstring(), out)) {
			return wxString(out);
		}
		return text;
	}

	void TranslateWindow(wxWindow* window) {
		if (IsActive()) {
			RunWalk(window, ForwardFn, false, window && window->IsTopLevel());
		}
	}

	void TranslateMenu(wxMenu* menu) {
		if (IsActive()) {
			WalkMenu(menu, ForwardFn);
		}
	}

	void TranslateMenuBar(wxMenuBar* menubar) {
		if (IsActive()) {
			WalkMenuBar(menubar, ForwardFn);
		}
	}

	void SwitchLanguage(Language language, wxWindow* parent) {
		if (language == Language::Portuguese && !EnsureTable()) {
			wxMessageBox("The Portuguese translation (data/lang/pt-BR.txt) could not be loaded.", "Language", wxOK | wxICON_ERROR, parent);
			return;
		}
		g_preferred = language;
		g_settings.setInteger(Config::LANGUAGE, language == Language::Portuguese ? 1 : 0);
		g_settings.save();

		if (language == Language::Portuguese) {
			g_active = Language::Portuguese;
			StartAutoTranslator();
			for (wxWindow* tlw : wxTopLevelWindows) {
				if (auto* frame = wxDynamicCast(tlw, wxFrame)) {
					WalkMenuBar(frame->GetMenuBar(), ForwardFn);
				}
			}
			WalkAllTopLevelWindows(ForwardFn, false);
			WalkPaneCaptions(ForwardFn);
			wxMessageBox(wxString::FromUTF8("O NexaMap Editor agora está em português.\n\n"
											"Menus, painéis e janelas novas já aparecem traduzidos. "
											"Se algum texto continuar em inglês, feche e abra o editor de novo."),
						 "Idioma", wxOK | wxICON_INFORMATION, parent);
		} else {
			g_active = Language::English;
			StopAutoTranslator();
			for (wxWindow* tlw : wxTopLevelWindows) {
				if (auto* frame = wxDynamicCast(tlw, wxFrame)) {
					WalkMenuBar(frame->GetMenuBar(), ReverseFn);
				}
			}
			WalkAllTopLevelWindows(ReverseFn, false);
			WalkPaneCaptions(ReverseFn);
			wxMessageBox("NexaMap Editor is now in English.\n\n"
						 "Menus, panels and new windows already use English. "
						 "If some text is still in Portuguese, close and reopen the editor.",
						 "Language", wxOK | wxICON_INFORMATION, parent);
		}
	}

} // namespace i18n

wxString TR(const char* text) {
	if (!i18n::IsActive() || !text || !*text) {
		return wxString(text);
	}
	return i18n::Translate(wxString::FromUTF8(text));
}

wxString TR(const wchar_t* text) {
	return i18n::IsActive() ? i18n::Translate(wxString(text)) : wxString(text);
}

wxString TR(const wxString& text) {
	return i18n::IsActive() ? i18n::Translate(text) : text;
}

wxString TR(const std::string& text) {
	return i18n::IsActive() ? i18n::Translate(wxString::FromUTF8(text)) : wxString(text);
}

int TRMessageBox(const wxString& message, const wxString& caption, long style, wxWindow* parent, int x, int y) {
	const wxString title = caption.empty() ? wxString(wxMessageBoxCaptionStr) : caption;
	if (!i18n::IsActive()) {
		return wxMessageBox(message, title, style, parent, x, y);
	}
	return wxMessageBox(i18n::Translate(message), i18n::Translate(title), style, parent, x, y);
}
