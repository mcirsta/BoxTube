#include "windowframe.h"
#include <QGuiApplication>

#ifdef Q_OS_WIN
#include <windows.h>
#include <windowsx.h>

namespace {
// The resize frame's thickness on each side (invisible on Windows 10 and later, except at the top).
int frameThickness(HWND h) {
  const UINT dpi = GetDpiForWindow(h);
  return GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}
// Full screen has no caption style: the window is then left to Qt and the system.
bool framed(HWND h) { return (GetWindowLongPtrW(h, GWL_STYLE) & WS_CAPTION) == WS_CAPTION; }
}

WindowFrame::~WindowFrame() { if (m_hwnd) qApp->removeNativeEventFilter(this); }
bool WindowFrame::active() const { return true; }

void WindowFrame::attach(QQuickWindow* window) {
  if (!window || m_hwnd) return;
  m_window = window;
  m_hwnd = reinterpret_cast<void*>(window->winId());
  qApp->installNativeEventFilter(this);
  SetWindowPos(HWND(m_hwnd), nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void WindowFrame::place(int x, int y, int width, int height) {
  if (!m_hwnd || !m_window) return;
  const HWND h = HWND(m_hwnd);
  const qreal r = m_window->devicePixelRatio();
  const int f = frameThickness(h);   // left, right and bottom; nothing at the top
  SetWindowPos(h, nullptr, qRound(x * r) - f, qRound(y * r), qRound(width * r) + 2 * f, qRound(height * r) + f, SWP_NOZORDER | SWP_NOACTIVATE);
}

bool WindowFrame::nativeEventFilter(const QByteArray&, void* message, qintptr* result) {
  const MSG* m = static_cast<const MSG*>(message);
  const HWND h = HWND(m_hwnd);
  if (!h || m->hwnd != h || !m_window) return false;
  if (m->message == WM_NCCALCSIZE && m->wParam && framed(h)) {
    // The system's frame on the left, right and bottom; at the top the content starts at the window's edge.
    // Maximised, the frame hangs over the screen's edges on every side, the top included.
    NCCALCSIZE_PARAMS* p = reinterpret_cast<NCCALCSIZE_PARAMS*>(m->lParam);
    const LONG top = p->rgrc[0].top;
    const LRESULT r = DefWindowProcW(h, WM_NCCALCSIZE, m->wParam, m->lParam);
    if (r == 0) p->rgrc[0].top = top + (IsZoomed(h) ? frameThickness(h) : 0);
    *result = r;
    return true;
  }
  if (m->message == WM_NCHITTEST && framed(h)) {
    if (DefWindowProcW(h, WM_NCHITTEST, m->wParam, m->lParam) != HTCLIENT) return false;   // the frame: the system's
    POINT pt{GET_X_LPARAM(m->lParam), GET_Y_LPARAM(m->lParam)};
    ScreenToClient(h, &pt);
    RECT rc; GetClientRect(h, &rc);
    const qreal r = m_window->devicePixelRatio();
    const int edge = qRound(5 * r);
    if (!IsZoomed(h) && pt.y < edge) {   // the top resize edge, which the title bar used to hold
      *result = pt.x < 2 * edge ? HTTOPLEFT : pt.x >= rc.right - 2 * edge ? HTTOPRIGHT : HTTOP;
      return true;
    }
    if (pt.y < m_height * r && pt.x >= m_left * r && pt.x < m_right * r) { *result = HTCAPTION; return true; }
  }
  return false;
}

#else

WindowFrame::~WindowFrame() {}
bool WindowFrame::active() const { return false; }
void WindowFrame::attach(QQuickWindow*) {}
void WindowFrame::place(int, int, int, int) {}
bool WindowFrame::nativeEventFilter(const QByteArray&, void*, qintptr*) { return false; }

#endif
