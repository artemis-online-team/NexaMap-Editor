#ifndef RME_SAFE_MOUSE_CAPTURE_H_
#define RME_SAFE_MOUSE_CAPTURE_H_

// Captura do mouse segura (Artemis, 11/12/2026).
// No wxMSW o HasCapture() consulta a captura NATIVA (::GetCapture), que pode estar com a janela sem que o wx a tenha
// empilhado (wxMouseCapture::stack). Soltar nesse caso dispara o assert "Releasing mouse capture but capture stack
// empty?" (janela "wxWidgets Debug Alert" no meio da edicao). Aqui so soltamos a captura que NOS pegamos pelo wx.

#include <wx/window.h>
#include <unordered_set>

namespace SafeMouseCapture {

inline std::unordered_set<const wxWindow*>& owned() {
	static std::unordered_set<const wxWindow*> windows;
	return windows;
}

// Pega a captura se a janela ainda nao a tem; lembra que foi ela quem pegou.
inline void capture(wxWindow* window) {
	if (!window || window->HasCapture()) {
		return;
	}
	window->CaptureMouse();
	owned().insert(window);
}

// Solta so a captura que esta janela pegou com capture(); captura nativa de terceiros fica com quem a fez.
inline void release(wxWindow* window) {
	if (!window || owned().erase(window) == 0) {
		return;
	}
	if (window->HasCapture()) {
		window->ReleaseMouse();
	}
}

// Chamar no wxEVT_MOUSE_CAPTURE_LOST: o wx ja tirou a janela da pilha.
inline void lost(wxWindow* window) {
	owned().erase(window);
}

} // namespace SafeMouseCapture

#endif
