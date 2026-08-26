#ifndef UI_UTIL_H
#define UI_UTIL_H

#include <windows.h>

/* 控件工厂 (统一 DEFAULT_GUI_FONT, 子窗口相对坐标) */
HWND UiLabel(HWND parent, const wchar_t *text, int x, int y, int w, int h, int id);
HWND UiEdit(HWND parent, wchar_t *text, int x, int y, int w, int h, int id, BOOL readonly);
HWND UiButton(HWND parent, const wchar_t *text, int id, int x, int y, int w, int h);
HWND UiGroup(HWND parent, const wchar_t *text, int x, int y, int w, int h);
/* 多行只读日志框 (WS_VSCROLL + ES_MULTILINE + ES_READONLY) */
HWND UiLog(HWND parent, int id, int x, int y, int w, int h);
/* 追加一行 [HH:MM:SS] 前缀日志, 超长自动截断头部 (只允许 UI 线程调用;
 * worker 线程先 PostMessage WM_APP_UPG_LOG) */
void UiLog_Printf(HWND hLog, const wchar_t *fmt, ...);

#endif /* UI_UTIL_H */
