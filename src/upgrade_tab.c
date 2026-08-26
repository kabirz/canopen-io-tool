/* 固件升级 tab: 浏览 .bin -> MCUboot 头校验 -> CiA 302-2 块下载 (worker 线程)
 * worker 只 PostMessage 到 g_hMain, main.c 转发本 tab 处理 (LOG 的堆串在此释放).
 */
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include "upgrade_tab.h"
#include "fw_image.h"
#include "fw_upgrade.h"
#include "canopen_master.h"
#include "ui_util.h"
#include "app.h"
#include "resource.h"

/* 进度阶段码 (与 fw_upgrade.c 一致) */
enum { STAGE_DATA = 0, STAGE_REBOOT = 1, STAGE_SWAP = 2, STAGE_VERIFY = 3 };

typedef struct {
	HWND hPath, hInfo;         /* 镜像路径回显 / 头校验结果 */
	HWND hBrowse, hStart, hCancel;
	HWND hProg, hStage;        /* 进度条 / 阶段文字 */
	HWND hLog;
	HANDLE hThread;            /* 升级 worker 句柄 (DONE/DESTROY 有界等待) */
} UpgUi;

static UpgUi g_u;
static FwUpgradeJob g_job;

/* ===== WM_CREATE: 创建所有控件 (绝对坐标, tab 宽约 890) ===== */

static void create_controls(HWND hWnd)
{
	/* 镜像选择: 路径回显 (只读) + 浏览 */
	UiGroup(hWnd, L"固件镜像", 8, 8, 874, 60);
	UiLabel(hWnd, L"镜像:", 18, 34, 34, 14, 0);
	g_u.hPath = UiEdit(hWnd, L"", 56, 30, 680, 20, IDC_UPG_PATH, TRUE);
	g_u.hBrowse = UiButton(hWnd, L"浏览...", IDC_UPG_BROWSE, 744, 27, 66, 26);
	g_u.hInfo = UiLabel(hWnd, L"未选择镜像", 18, 76, 400, 14, IDC_UPG_INFO);

	/* 操作: 升级 (载入有效镜像前禁用) / 取消 (升级中可用) + 进度条 + 阶段文字 */
	g_u.hStart = UiButton(hWnd, L"开始升级", IDC_UPG_START, 8, 98, 110, 28);
	EnableWindow(g_u.hStart, FALSE);
	g_u.hCancel = UiButton(hWnd, L"取消", IDC_UPG_CANCEL, 126, 98, 110, 28);
	EnableWindow(g_u.hCancel, FALSE);

	g_u.hProg = CreateWindowExW(0, PROGRESS_CLASSW, L"",
				    WS_CHILD | WS_VISIBLE, 248, 102, 300, 20,
				    hWnd, (HMENU)(INT_PTR)IDC_UPG_PROGRESS,
				    NULL, NULL);
	SendMessageW(g_u.hProg, WM_SETFONT,
		     (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
	SendMessageW(g_u.hProg, PBM_SETRANGE32, 0, 100);
	SendMessageW(g_u.hProg, PBM_SETPOS, 0, 0);
	g_u.hStage = UiLabel(hWnd, L"", 556, 102, 330, 14, IDC_UPG_STAGE);

	/* 日志 */
	g_u.hLog = UiLog(hWnd, IDC_UPG_LOG, 8, 134, 874, 340);
}

/* ===== 事件处理 ===== */

/* 浏览: 选文件 -> FwImage_Load 校验; 失败保留原状态 (旧镜像不丢弃) */
static void on_browse(HWND hWnd)
{
	wchar_t path[MAX_PATH] = {0};
	OPENFILENAMEW ofn;
	uint8_t *img = NULL;
	uint32_t len = 0;
	char err[128];

	memset(&ofn, 0, sizeof(ofn));
	ofn.lStructSize = sizeof(ofn);
	ofn.hwndOwner = hWnd;
	ofn.lpstrFilter = L"MCUboot 签名镜像 (*.signed.bin)\0*.signed.bin\0"
			  L"固件镜像 (*.bin)\0*.bin\0所有文件\0*.*\0";
	ofn.lpstrFile = path;
	ofn.nMaxFile = MAX_PATH;
	ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
	if (!GetOpenFileNameW(&ofn)) {
		return;   /* 用户取消: 状态不变 */
	}

	err[0] = '\0';
	if (!FwImage_Load(path, &img, &len, err, sizeof(err))) {
		wchar_t werr[256];

		MultiByteToWideChar(CP_UTF8, 0, err, -1, werr, 256);
		MessageBoxW(hWnd, werr, L"镜像无效", MB_ICONWARNING);
		return;
	}

	free(g_job.image);   /* 换新: 释放上一次镜像 */
	g_job.image = img;
	g_job.len = len;
	SetWindowTextW(g_u.hPath, path);
	wchar_t info[128];
	swprintf(info, 128, L"有效 MCUboot 镜像, %u 字节", (unsigned)len);
	SetWindowTextW(g_u.hInfo, info);
	EnableWindow(g_u.hStart, TRUE);
	UiLog_Printf(g_u.hLog, L"已加载镜像: %s", path);
}

/* 开始升级: 前置检查 -> 禁用控件 -> 起 worker 线程 (句柄留待有界等待) */
static void on_start(HWND hWnd)
{
	HANDLE th;

	(void)hWnd;
	if (g_upgActive || !g_job.image) {
		return;
	}
	if (!ComMaster_IsConnected()) {
		UiLog_Printf(g_u.hLog, L"未连接设备, 请先在监控 tab 连接");
		return;
	}

	g_upgActive = 1;
	InterlockedExchange(&g_job.cancel, 0);
	EnableWindow(g_u.hStart, FALSE);
	EnableWindow(g_u.hBrowse, FALSE);
	EnableWindow(g_u.hCancel, TRUE);
	SendMessageW(g_u.hProg, PBM_SETPOS, 0, 0);
	SetWindowTextW(g_u.hStage, L"准备中...");

	th = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)FwUpgrade_RunThread,
			  &g_job, 0, NULL);
	if (!th) {
		UiLog_Printf(g_u.hLog, L"创建升级线程失败");
		g_upgActive = 0;
		EnableWindow(g_u.hStart, TRUE);
		EnableWindow(g_u.hBrowse, TRUE);
		EnableWindow(g_u.hCancel, FALSE);
		return;
	}
	if (g_u.hThread) {   /* 上一次升级 (已 DONE) 的残留句柄 */
		CloseHandle(g_u.hThread);
	}
	g_u.hThread = th;
}

/* 取消: 置标志, worker 在块下载间隙/等待循环中退出 */
static void on_cancel(void)
{
	if (!g_upgActive) {
		return;
	}
	InterlockedExchange(&g_job.cancel, 1);
	UiLog_Printf(g_u.hLog, L"请求取消...");
}

/* worker -> main.c 转发来的三条消息 */

static void on_progress(WPARAM wParam, LPARAM lParam)
{
	int pct = (int)wParam;
	int stage = (int)lParam;
	wchar_t s[64];

	switch (stage) {
	case STAGE_REBOOT: wcscpy(s, L"等待设备重启"); break;
	case STAGE_SWAP:   wcscpy(s, L"MCUboot 交换中"); break;
	case STAGE_VERIFY: wcscpy(s, L"校验新版本"); break;
	default:
		swprintf(s, 64, L"发送固件数据 (%d%%)", pct);
		break;
	}
	SendMessageW(g_u.hProg, PBM_SETPOS, pct, 0);
	SetWindowTextW(g_u.hStage, s);
}

static void on_done(WPARAM wParam)
{
	g_upgActive = 0;
	EnableWindow(g_u.hStart, g_job.image ? TRUE : FALSE);
	EnableWindow(g_u.hBrowse, TRUE);
	EnableWindow(g_u.hCancel, FALSE);
	/* worker 发完 DONE 即结束, 句柄可关 (下次升级/销毁前不再等待) */
	if (g_u.hThread) {
		CloseHandle(g_u.hThread);
		g_u.hThread = NULL;
	}
	if (wParam == 1) {
		SetWindowTextW(g_u.hStage, L"升级成功");
	}
}

/* ===== 窗口过程 ===== */

static LRESULT CALLBACK upg_wndproc(HWND hWnd, UINT msg, WPARAM wParam,
				    LPARAM lParam)
{
	switch (msg) {
	case WM_CREATE:
		create_controls(hWnd);
		UiLog_Printf(g_u.hLog,
			     L"就绪. 先浏览选择 MCUboot 签名镜像 (.bin), 连接设备后开始升级");
		return 0;
	case WM_COMMAND: {
		int id = (int)LOWORD(wParam);
		if (HIWORD(wParam) != BN_CLICKED) {
			return 0;
		}
		switch (id) {
		case IDC_UPG_BROWSE: on_browse(hWnd); break;
		case IDC_UPG_START:  on_start(hWnd); break;
		case IDC_UPG_CANCEL: on_cancel(); break;
		default: break;
		}
		return 0;
	}
	case WM_APP_UPG_PROGRESS:
		on_progress(wParam, lParam);
		return 0;
	case WM_APP_UPG_LOG:
		UiLog_Printf(g_u.hLog, L"%s", (const wchar_t *)lParam);
		free((void *)lParam);   /* worker 堆分配的日志串, 消费即释放 */
		return 0;
	case WM_APP_UPG_DONE:
		on_done(wParam);
		return 0;
	case WM_CTLCOLORSTATIC: {
		HDC hdc = (HDC)wParam;

		if (GetDlgCtrlID((HWND)lParam) == IDC_UPG_LOG) {
			/* 只读日志 EDIT: 白底不透明防残影 */
			SetBkMode(hdc, OPAQUE);
			SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
			SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
			return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
		}
		return DefWindowProcW(hWnd, msg, wParam, lParam);
	}
	case WM_DESTROY:
		if (g_upgActive && g_u.hThread) {
			/* 有界等待: 置取消后最多等 3s, 干净退出才释放镜像 */
			InterlockedExchange(&g_job.cancel, 1);
			if (WaitForSingleObject(g_u.hThread, 3000) == WAIT_OBJECT_0) {
				CloseHandle(g_u.hThread);
				g_u.hThread = NULL;
				g_upgActive = 0;
				free(g_job.image);
				g_job.image = NULL;
				g_job.len = 0;
			} else {
				/* worker 仍阻塞 (SDO 超时不可中断): 只关句柄让
				 * 进程可退出; 镜像有意不释放 (worker 可能仍在
				 * 读, 释放即 use-after-free, 泄漏由 OS 回收). */
				CloseHandle(g_u.hThread);
				g_u.hThread = NULL;
			}
		} else {
			free(g_job.image);
			g_job.image = NULL;
			g_job.len = 0;
		}
		return 0;
	}
	return DefWindowProcW(hWnd, msg, wParam, lParam);
}

HWND UpgradeTab_Create(HWND hParent, HINSTANCE hInst)
{
	WNDCLASSEXW wc = { .cbSize = sizeof(wc) };
	wc.lpfnWndProc = upg_wndproc;
	wc.hInstance = hInst;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
	wc.lpszClassName = L"CanopenIoUpgTab";
	RegisterClassExW(&wc);
	return CreateWindowExW(0, wc.lpszClassName, L"", WS_CHILD | WS_CLIPCHILDREN,
			       0, 0, 0, 0, hParent, NULL, hInst, NULL);
}
