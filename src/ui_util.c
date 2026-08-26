/* UI 控件工厂与日志框工具 (全 tab 共享) */
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <wchar.h>
#include "ui_util.h"

static void set_font(HWND h)
{
	SendMessageW(h, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
}

HWND UiLabel(HWND parent, const wchar_t *text, int x, int y, int w, int h, int id)
{
	HWND hCtl = CreateWindowExW(0, L"STATIC", text,
				 WS_CHILD | WS_VISIBLE, x, y, w, h,
				 parent, (HMENU)(INT_PTR)id, NULL, NULL);
	set_font(hCtl);
	return hCtl;
}

HWND UiEdit(HWND parent, wchar_t *text, int x, int y, int w, int h, int id, BOOL readonly)
{
	HWND hCtl = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text,
				 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL |
				 (readonly ? ES_READONLY : 0),
				 x, y, w, h, parent, (HMENU)(INT_PTR)id, NULL, NULL);
	set_font(hCtl);
	return hCtl;
}

HWND UiButton(HWND parent, const wchar_t *text, int id, int x, int y, int w, int h)
{
	HWND hCtl = CreateWindowExW(0, L"BUTTON", text,
				 WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
				 x, y, w, h, parent, (HMENU)(INT_PTR)id, NULL, NULL);
	set_font(hCtl);
	return hCtl;
}

HWND UiGroup(HWND parent, const wchar_t *text, int x, int y, int w, int h)
{
	HWND hCtl = CreateWindowExW(0, L"BUTTON", text,
				 WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
				 x, y, w, h, parent, NULL, NULL, NULL);
	set_font(hCtl);
	return hCtl;
}

HWND UiLog(HWND parent, int id, int x, int y, int w, int h)
{
	HWND hLog = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
				    WS_CHILD | WS_VISIBLE | WS_VSCROLL |
				    ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
				    x, y, w, h, parent, (HMENU)(INT_PTR)id, NULL, NULL);
	set_font(hLog);
	return hLog;
}

void UiLog_Printf(HWND hLog, const wchar_t *fmt, ...)
{
	if (!hLog) {
		return;
	}
	wchar_t line[512];
	va_list ap;
	SYSTEMTIME st;

	va_start(ap, fmt);
	_vsnwprintf(line, 512, fmt, ap);
	va_end(ap);

	GetLocalTime(&st);

	wchar_t entry[576];
	_snwprintf(entry, 576, L"[%02u:%02u:%02u] %s\r\n",
		   st.wHour, st.wMinute, st.wSecond, line);

	/* 限制总行数: 超过约 400 行截断头部 */
	int total = GetWindowTextLengthW(hLog);
	if (total > 60 * 1024) {
		SendMessageW(hLog, EM_SETSEL, 0, total / 2);
		SendMessageW(hLog, EM_REPLACESEL, FALSE, (LPARAM)L"...\r\n");
	}
	SendMessageW(hLog, EM_SETSEL, total, total);
	SendMessageW(hLog, EM_REPLACESEL, FALSE, (LPARAM)entry);
}
