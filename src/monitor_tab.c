/* 监控 tab (桩: 后续任务实现) */
#include <windows.h>
#include "monitor_tab.h"

static LRESULT CALLBACK mon_wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	if (m == WM_CTLCOLORSTATIC || m == WM_ERASEBKGND) {
		return DefWindowProcW(h, m, w, l);
	}
	return DefWindowProcW(h, m, w, l);
}

HWND MonitorTab_Create(HWND hParent, HINSTANCE hInst)
{
	WNDCLASSEXW wc = { .cbSize = sizeof(wc) };
	wc.lpfnWndProc = mon_wndproc;
	wc.hInstance = hInst;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
	wc.lpszClassName = L"CanopenIoMonTab";
	RegisterClassExW(&wc);
	return CreateWindowExW(0, wc.lpszClassName, L"", WS_CHILD | WS_CLIPCHILDREN,
			       0, 0, 0, 0, hParent, NULL, hInst, NULL);
}
