/* canopen-io 调试工具 - Win32 GUI 主入口
 * Tab1: 监控 (连接/心跳/NMT/TPDO 实时 IO)
 * Tab2: OD 对象字典调试 (SDO 读写)
 * Tab3: 固件升级 (CiA 302-2 SDO 块传输)
 */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <stdarg.h>
#include "app.h"
#include "monitor_tab.h"
#include "od_tab.h"
#include "upgrade_tab.h"
#include "resource.h"

#pragma comment(lib, "comctl32.lib")

HINSTANCE g_hInst;
HWND g_hMain;
/* 固件升级进行中标志, 其他 tab 据此禁用手动 SDO */
volatile LONG g_upgActive = 0;
static HWND g_hTab;
static HWND g_hTabDlg[3];
static HWND g_hStatus;
static CRITICAL_SECTION g_logCs;

enum { TAB_MONITOR = 0, TAB_OD = 1, TAB_UPGRADE = 2 };

/* AppLog_Printf: 状态栏临时显示 */
void AppLog_Printf(const wchar_t *fmt, ...)
{
	wchar_t buf[512];
	va_list ap;
	va_start(ap, fmt);
	vswprintf(buf, 512, fmt, ap);
	va_end(ap);

	EnterCriticalSection(&g_logCs);
	if (g_hStatus) {
		SendMessageW(g_hStatus, SB_SETTEXTW, 0, (LPARAM)buf);
	}
	LeaveCriticalSection(&g_logCs);
}

static void main_on_size(int cx, int cy)
{
	if (g_hStatus) {
		SendMessageW(g_hStatus, WM_SIZE, 0, 0);
	}
	RECT rcStatus = {0};
	GetWindowRect(g_hStatus, &rcStatus);
	int statusH = rcStatus.bottom - rcStatus.top;

	if (g_hTab) {
		MoveWindow(g_hTab, 0, 0, cx, cy - statusH, TRUE);
		RECT rcDisp = {0};
		TabCtrl_GetItemRect(g_hTab, 0, &rcDisp);
		int top = rcDisp.bottom + 4;
		for (int i = 0; i < 3; i++) {
			if (g_hTabDlg[i]) {
				MoveWindow(g_hTabDlg[i], 4, top, cx - 8,
					   cy - statusH - top - 4, TRUE);
			}
		}
	}
}

static LRESULT CALLBACK main_wndproc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg) {
	case WM_CREATE: {
		g_hTab = CreateWindowExW(0, WC_TABCONTROLW, L"",
					 WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | TCS_TABS,
					 0, 0, 0, 0, hWnd, (HMENU)0, g_hInst, NULL);
		SendMessageW(g_hTab, WM_SETFONT,
			     (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);

		TCITEMW it = { .mask = TCIF_TEXT };
		it.pszText = (LPWSTR)L"监控";
		TabCtrl_InsertItem(g_hTab, TAB_MONITOR, &it);
		it.pszText = (LPWSTR)L"OD 调试";
		TabCtrl_InsertItem(g_hTab, TAB_OD, &it);
		it.pszText = (LPWSTR)L"固件升级";
		TabCtrl_InsertItem(g_hTab, TAB_UPGRADE, &it);

		g_hStatus = CreateWindowExW(0, STATUSCLASSNAMEW, L"就绪",
					    WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
					    0, 0, 0, 0, hWnd,
					    (HMENU)IDC_STATUSBAR, g_hInst, NULL);

		g_hTabDlg[TAB_MONITOR] = MonitorTab_Create(g_hTab, g_hInst);
		g_hTabDlg[TAB_OD]      = OdTab_Create(g_hTab, g_hInst);
		g_hTabDlg[TAB_UPGRADE] = UpgradeTab_Create(g_hTab, g_hInst);
		for (int i = 0; i < 3; i++) {
			ShowWindow(g_hTabDlg[i], i == TAB_MONITOR ? SW_SHOW : SW_HIDE);
		}
		return 0;
	}
	case WM_NOTIFY: {
		LPNMHDR pnmh = (LPNMHDR)lParam;
		if (pnmh->hwndFrom == g_hTab && pnmh->code == TCN_SELCHANGE) {
			int sel = TabCtrl_GetCurSel(g_hTab);
			for (int i = 0; i < 3; i++) {
				ShowWindow(g_hTabDlg[i], i == sel ? SW_SHOW : SW_HIDE);
			}
		}
		return 0;
	}
	case WM_APP_IO_CHANGED:
		/* RX 线程发到主窗口; 转发监控 tab (心跳到达立即刷新状态区) */
		if (g_hTabDlg[TAB_MONITOR]) {
			SendMessageW(g_hTabDlg[TAB_MONITOR], msg, wParam, lParam);
		}
		return 0;
	case WM_APP_UPG_PROGRESS:
	case WM_APP_UPG_LOG:
	case WM_APP_UPG_DONE:
		/* 升级 worker 发到主窗口; 转发升级 tab (LOG 的堆串由 tab 释放) */
		if (g_hTabDlg[TAB_UPGRADE]) {
			SendMessageW(g_hTabDlg[TAB_UPGRADE], msg, wParam, lParam);
		}
		return 0;
	case WM_SIZE:
		main_on_size(LOWORD(lParam), HIWORD(lParam));
		return 0;
	case WM_GETMINMAXINFO: {
		MINMAXINFO *mmi = (MINMAXINFO *)lParam;
		mmi->ptMinTrackSize.x = 900;
		mmi->ptMinTrackSize.y = 680;
		return 0;
	}
	case WM_DESTROY:
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(hWnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrev, PWSTR cmdLine, int show)
{
	(void)hPrev;
	(void)cmdLine;

	INITCOMMONCONTROLSEX icc = {
		.dwSize = sizeof(icc),
		.dwICC = ICC_TAB_CLASSES | ICC_BAR_CLASSES | ICC_LISTVIEW_CLASSES,
	};
	InitCommonControlsEx(&icc);

	InitializeCriticalSection(&g_logCs);
	g_hInst = hInstance;

	WNDCLASSEXW wc = { .cbSize = sizeof(wc) };
	wc.lpfnWndProc = main_wndproc;
	wc.hInstance = hInstance;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
	wc.lpszClassName = L"CanopenIoToolCls";
	wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
	RegisterClassExW(&wc);

	g_hMain = CreateWindowExW(0, wc.lpszClassName,
				  L"canopen-io 调试工具 v" APP_VERSION_W,
				  WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX,
				  0, 0, 900, 680, NULL, NULL, hInstance, NULL);

	RECT rcWnd, rcWork;
	GetWindowRect(g_hMain, &rcWnd);
	SystemParametersInfoW(SPI_GETWORKAREA, 0, &rcWork, 0);
	int wndW = rcWnd.right - rcWnd.left;
	int wndH = rcWnd.bottom - rcWnd.top;
	int cx = rcWork.left + ((rcWork.right - rcWork.left) - wndW) / 2;
	int cy = rcWork.top + ((rcWork.bottom - rcWork.top) - wndH) / 2;
	SetWindowPos(g_hMain, NULL, cx, cy, 0, 0, SWP_NOSIZE | SWP_NOZORDER);

	ShowWindow(g_hMain, show);
	UpdateWindow(g_hMain);

	MSG msg;
	while (GetMessageW(&msg, NULL, 0, 0)) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}

	DeleteCriticalSection(&g_logCs);
	return (int)msg.wParam;
}
