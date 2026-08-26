/* 监控 tab: 连接管理 / 心跳与 NMT 状态 / TPDO 实时 IO (AI/DI/DO) */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include "monitor_tab.h"
#include "canopen_master.h"
#include "sdo_client.h"
#include "ui_util.h"
#include "app.h"
#include "resource.h"

typedef struct {
	HWND hChannel, hBaud, hNode, hConnect;
	HWND hVersion, hVerBtn, hHbLed, hNmtState, hHbPeriod;
	HWND hNmt[4];
	HWND hAi[4];
	HWND hDi[16];
	HWND hDo[8];
	HWND hLog;
	HBRUSH brGreen, brGray, brRed;
} MonUi;

static MonUi g_m;

/* LED / DO 按钮当前显示状态缓存:
 * DI 由 WM_CTLCOLORSTATIC 直接读取; DO 标题仅变化时 SetWindowTextW. */
static bool g_diOn[16];
static bool g_hbOnline;
static bool g_doOn[8];
static bool g_doValid;   /* 连接后是否已按快照同步过一轮 DO 标题 */

/* 波特率下拉: 显示文本 + PCAN BTR 寄存器值 (item data) */
static const struct {
	const wchar_t *text;
	uint32_t btr;
} g_bauds[] = {
	{ L"250 kbit/s", 0x011C },
	{ L"500",        0x001C },
	{ L"125",        0x031C },
	{ L"1 M",        0x0014 },
	{ L"50",         0x472F },
};
#define BAUD_COUNT (int)(sizeof(g_bauds) / sizeof(g_bauds[0]))

/* ===== 控件创建辅助 (组合框/LED 静态框 ui_util 未覆盖) ===== */

static HWND mon_combo(HWND parent, int id, int x, int y, int w, int h)
{
	HWND hCtl = CreateWindowExW(0, L"COMBOBOX", L"",
			WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
			x, y, w, h, parent, (HMENU)(INT_PTR)id, NULL, NULL);
	SendMessageW(hCtl, WM_SETFONT,
		     (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
	return hCtl;
}

static HWND mon_led(HWND parent, int id, const wchar_t *text,
		    int x, int y, int w, int h)
{
	HWND hCtl = CreateWindowExW(0, L"STATIC", text,
			WS_CHILD | WS_VISIBLE | SS_CENTER,
			x, y, w, h, parent, (HMENU)(INT_PTR)id, NULL, NULL);
	SendMessageW(hCtl, WM_SETFONT,
		     (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
	return hCtl;
}

/* ===== 状态区刷新 (200ms 定时器与心跳到达共用) ===== */

/* 断开后复位状态区: 文本回 "-", LED 回灰, DO 标题回初始 */
static void mon_reset_display(void)
{
	wchar_t buf[32];

	g_hbOnline = false;
	g_doValid = false;
	SetWindowTextW(g_m.hVersion, L"-");
	SetWindowTextW(g_m.hNmtState, L"-");
	SetWindowTextW(g_m.hHbPeriod, L"-");
	for (int i = 0; i < 4; i++) {
		swprintf(buf, 32, L"AI%d: -", i + 1);
		SetWindowTextW(g_m.hAi[i], buf);
	}
	for (int i = 0; i < 16; i++) {
		g_diOn[i] = false;
		InvalidateRect(g_m.hDi[i], NULL, TRUE);
	}
	for (int i = 0; i < 8; i++) {
		g_doOn[i] = false;
		swprintf(buf, 32, L"DO%d", i + 1);
		SetWindowTextW(g_m.hDo[i], buf);
	}
	InvalidateRect(g_m.hHbLed, NULL, TRUE);
}

static void mon_refresh(void)
{
	ComIoSnapshot snap;
	wchar_t buf[64];

	if (!ComMaster_IsConnected()) {
		return;
	}
	ComMaster_GetSnapshot(&snap);

	/* 心跳 LED: 在线绿 / 离线红 (未连接时 WM_CTLCOLORSTATIC 给灰) */
	if (g_hbOnline != snap.hb_online) {
		g_hbOnline = snap.hb_online;
		InvalidateRect(g_m.hHbLed, NULL, TRUE);
	}

	/* NMT 状态 (心跳 byte0) */
	switch (snap.nmt_state) {
	case 0x05: SetWindowTextW(g_m.hNmtState, L"运行(Operational)"); break;
	case 0x04: SetWindowTextW(g_m.hNmtState, L"停止(Stopped)"); break;
	case 0x7F: SetWindowTextW(g_m.hNmtState, L"预运行(Pre-operational)"); break;
	default:   SetWindowTextW(g_m.hNmtState, L"未知"); break; /* 0=未收到 */
	}

	swprintf(buf, 64, L"%lu ms", (unsigned long)snap.hb_period_ms);
	SetWindowTextW(g_m.hHbPeriod, buf);

	/* AI (TPDO1, i16): AI1-2 单位 0.01mA, AI3-4 单位 0.01V, 由设备换算 */
	for (int i = 0; i < 4; i++) {
		swprintf(buf, 64, L"AI%d: %d (0.01%s)", i + 1,
			 (int)(int16_t)snap.ai[i], i < 2 ? L"mA" : L"V");
		SetWindowTextW(g_m.hAi[i], buf);
	}

	/* DI LED (TPDO2 位图): 状态变化时重绘 */
	for (int i = 0; i < 16; i++) {
		bool on = (snap.di & (1u << i)) != 0;
		if (on != g_diOn[i]) {
			g_diOn[i] = on;
			InvalidateRect(g_m.hDi[i], NULL, TRUE);
		}
	}

	/* DO 按钮 (TPDO2 回读位图): 连接后首轮全部同步一次, 之后仅变化时 */
	if (!g_doValid) {
		g_doValid = true;
		for (int i = 0; i < 8; i++) {
			g_doOn[i] = false;
		}
	}
	for (int i = 0; i < 8; i++) {
		bool on = (snap.do_state & (1u << i)) != 0;
		if (on != g_doOn[i]) {
			g_doOn[i] = on;
			swprintf(buf, 64, L"DO%d %s", i + 1,
				 on ? L"●" : L"○");
			SetWindowTextW(g_m.hDo[i], buf);
		}
	}
}

/* ===== 事件处理 ===== */

static void on_scan(void)
{
	uint32_t ch[16];
	int n = ComMaster_ScanChannels(ch);

	if (n < 0) {
		UiLog_Printf(g_m.hLog,
			     L"未找到 PCANBasic.dll, 请安装 PCAN 驱动");
		return;
	}
	SendMessageW(g_m.hChannel, CB_RESETCONTENT, 0, 0);
	for (int i = 0; i < n; i++) {
		wchar_t text[32];
		swprintf(text, 32, L"PCAN-USB %02Xh", ch[i]);
		int item = (int)SendMessageW(g_m.hChannel, CB_ADDSTRING,
					     0, (LPARAM)text);
		SendMessageW(g_m.hChannel, CB_SETITEMDATA, (WPARAM)item,
			     (LPARAM)ch[i]);
	}
	if (n > 0) {
		SendMessageW(g_m.hChannel, CB_SETCURSEL, 0, 0);
	}
	UiLog_Printf(g_m.hLog, L"找到 %d 个通道", n);
}

static void on_version(void)
{
	char ver[64];
	int rc;

	if (g_upgActive) {   /* 固件升级中: 禁止手动 SDO */
		UiLog_Printf(g_m.hLog, L"固件升级进行中, SDO 操作已暂停");
		return;
	}
	if (!ComMaster_IsConnected()) {
		UiLog_Printf(g_m.hLog, L"未连接");
		return;
	}
	rc = Sdo_ReadString(0x100A, 0, ver, sizeof(ver));
	if (rc == 0) {
		wchar_t wver[64];
		MultiByteToWideChar(CP_UTF8, 0, ver, -1, wver, 64);
		SetWindowTextW(g_m.hVersion, wver);
		UiLog_Printf(g_m.hLog, L"版本: %s", wver);
	} else {
		UiLog_Printf(g_m.hLog, L"读 0x100A 失败: %s (abort=0x%04X)",
			     Sdo_StrError(rc), (unsigned)Sdo_LastAbortCode());
	}
}

static void on_nmt(uint8_t cmd, const wchar_t *name)
{
	if (!ComMaster_IsConnected()) {
		UiLog_Printf(g_m.hLog, L"未连接");
		return;
	}
	if (g_upgActive) {   /* 固件升级中: NMT 会打断设备下载流程 */
		UiLog_Printf(g_m.hLog, L"固件升级进行中, 忽略 NMT 命令");
		return;
	}
	ComMaster_SendNmt(cmd);
	UiLog_Printf(g_m.hLog, L"NMT %s 已发送 (0x%02X)", name, (unsigned)cmd);
}

static void on_do_click(int idx)
{
	ComIoSnapshot snap;
	uint16_t mask = (uint16_t)(1u << idx);
	uint16_t bits;

	if (g_upgActive) {   /* 固件升级中: 禁止手动 RPDO */
		UiLog_Printf(g_m.hLog, L"固件升级进行中, SDO 操作已暂停");
		return;
	}
	if (!ComMaster_IsConnected()) {
		UiLog_Printf(g_m.hLog, L"未连接");
		return;
	}
	ComMaster_GetSnapshot(&snap);
	bits = (uint16_t)(snap.do_state ^ mask);
	if (!ComMaster_SendRpdo1(bits)) {
		UiLog_Printf(g_m.hLog, L"DO%d 写入失败 (RPDO1 发送失败)",
			     idx + 1);
		return;
	}
	UiLog_Printf(g_m.hLog, L"DO%d -> %s", idx + 1,
		     (bits & mask) ? L"ON" : L"OFF");
}

static void on_connect(HWND hWnd)
{
	wchar_t wnode[16];
	char err[256] = "";
	uint32_t channel, btr;
	int node, chsel, bsel;

	if (ComMaster_IsConnected()) {
		if (g_upgActive) {   /* 断开会中止升级 worker 的 SDO 传输 */
			UiLog_Printf(g_m.hLog, L"固件升级进行中, 不可断开");
			return;
		}
		ComMaster_Disconnect();
		KillTimer(hWnd, IDC_MON_TIMER);
		SetWindowTextW(g_m.hConnect, L"连接");
		mon_reset_display();
		UiLog_Printf(g_m.hLog, L"已断开");
		return;
	}

	GetDlgItemTextW(hWnd, IDC_MON_NODE, wnode, 16);
	node = _wtoi(wnode);
	if (node < 1) {
		node = 1;
	}
	if (node > 127) {   /* 节点号钳 1-127 */
		node = 127;
	}

	chsel = (int)SendMessageW(g_m.hChannel, CB_GETCURSEL, 0, 0);
	if (chsel < 0) {
		UiLog_Printf(g_m.hLog, L"请先\"扫描\"并选择 PCAN 通道");
		return;
	}
	channel = (uint32_t)SendMessageW(g_m.hChannel, CB_GETITEMDATA,
					 (WPARAM)chsel, 0);
	bsel = (int)SendMessageW(g_m.hBaud, CB_GETCURSEL, 0, 0);
	btr = (bsel >= 0)
		? (uint32_t)SendMessageW(g_m.hBaud, CB_GETITEMDATA,
					 (WPARAM)bsel, 0)
		: g_bauds[0].btr;

	if (!ComMaster_Connect(channel, btr, (uint8_t)node, err, sizeof(err))) {
		wchar_t werr[256];
		MultiByteToWideChar(CP_UTF8, 0, err, -1, werr, 256);
		UiLog_Printf(g_m.hLog, L"连接失败: %s", werr);
		return;
	}

	SetWindowTextW(g_m.hConnect, L"断开");
	SetTimer(hWnd, IDC_MON_TIMER, 200, NULL);
	ComMaster_SendNmt(0x01);   /* 启动节点, 使 TPDO 开始发送 */
	UiLog_Printf(g_m.hLog, L"已连接 (节点 %u)", (unsigned)node);
}

/* ===== WM_CREATE: 创建所有控件 (绝对坐标, tab 宽 900) ===== */

static void create_controls(HWND hWnd)
{
	/* 组 "连接" (8,8,430,118): 通道 + 扫描 / 波特率 / 节点号 + 连接 */
	UiGroup(hWnd, L"连接", 8, 8, 430, 118);
	UiLabel(hWnd, L"通道:", 16, 34, 36, 14, 0);
	g_m.hChannel = mon_combo(hWnd, IDC_MON_CHANNEL, 56, 30, 130, 220);
	UiButton(hWnd, L"扫描", IDC_MON_SCAN, 196, 30, 60, 22);
	UiLabel(hWnd, L"波特率:", 16, 64, 46, 14, 0);
	g_m.hBaud = mon_combo(hWnd, IDC_MON_BAUD, 68, 60, 130, 220);
	for (int i = 0; i < BAUD_COUNT; i++) {
		int item = (int)SendMessageW(g_m.hBaud, CB_ADDSTRING, 0,
					     (LPARAM)g_bauds[i].text);
		SendMessageW(g_m.hBaud, CB_SETITEMDATA, (WPARAM)item,
			     (LPARAM)g_bauds[i].btr);
	}
	SendMessageW(g_m.hBaud, CB_SETCURSEL, 0, 0);   /* 默认 250 kbit/s */
	UiLabel(hWnd, L"节点号:", 16, 98, 46, 14, 0);
	g_m.hNode = UiEdit(hWnd, L"10", 68, 94, 44, 20, IDC_MON_NODE, FALSE);
	g_m.hConnect = UiButton(hWnd, L"连接", IDC_MON_CONNECT, 130, 92, 90, 24);

	/* 组 "状态" (450,8,440,118): 版本 / 心跳 LED + NMT / 心跳周期 */
	UiGroup(hWnd, L"状态", 450, 8, 440, 118);
	UiLabel(hWnd, L"版本:", 462, 34, 36, 14, 0);
	g_m.hVersion = UiLabel(hWnd, L"-", 500, 34, 240, 14, IDC_MON_VERSION);
	g_m.hVerBtn = UiButton(hWnd, L"查版本", IDC_MON_VERBTN, 790, 30, 70, 22);
	g_m.hHbLed = mon_led(hWnd, IDC_MON_HB_LED, L"", 462, 62, 20, 14);
	UiLabel(hWnd, L"NMT 状态:", 490, 64, 60, 14, 0);
	g_m.hNmtState = UiLabel(hWnd, L"-", 552, 64, 170, 14,
				IDC_MON_NMT_STATE);
	UiLabel(hWnd, L"心跳周期:", 462, 94, 60, 14, 0);
	g_m.hHbPeriod = UiLabel(hWnd, L"-", 524, 94, 100, 14,
				IDC_MON_HB_PERIOD);

	/* 组 "NMT 控制" (8,134,206,64): 四命令 2x2 */
	UiGroup(hWnd, L"NMT 控制", 8, 134, 206, 64);
	g_m.hNmt[0] = UiButton(hWnd, L"启动", IDC_MON_NMT_START, 16, 152, 90, 20);
	g_m.hNmt[1] = UiButton(hWnd, L"停止", IDC_MON_NMT_STOP, 112, 152, 90, 20);
	g_m.hNmt[2] = UiButton(hWnd, L"复位节点", IDC_MON_NMT_RESET, 16, 176, 90, 20);
	g_m.hNmt[3] = UiButton(hWnd, L"复位通信", IDC_MON_NMT_RCOMM, 112, 176, 90, 20);

	/* 组 "模拟输入 AI (TPDO1)" (222,134,234,120) */
	UiGroup(hWnd, L"模拟输入 AI (TPDO1)", 222, 134, 234, 120);
	for (int i = 0; i < 4; i++) {
		wchar_t t[16];
		swprintf(t, 16, L"AI%d: -", i + 1);
		g_m.hAi[i] = UiLabel(hWnd, t, 236, 158 + i * 24, 200, 14,
				     IDC_MON_AI1 + i);
	}

	/* 组 "数字输入 DI (TPDO2)" (464,134,426,104): 16 LED, 每行 8 个 */
	UiGroup(hWnd, L"数字输入 DI (TPDO2)", 464, 134, 426, 104);
	for (int i = 0; i < 16; i++) {
		wchar_t t[8];
		swprintf(t, 8, L"%d", i + 1);
		g_m.hDi[i] = mon_led(hWnd, IDC_MON_DI_BASE + i, t,
				     478 + (i % 8) * 50, 158 + (i / 8) * 36,
				     30, 18);
	}

	/* 组 "数字输出 DO (RPDO1)" (8,244,882,76): 8 按钮 */
	UiGroup(hWnd, L"数字输出 DO (RPDO1)", 8, 244, 882, 76);
	for (int i = 0; i < 8; i++) {
		wchar_t t[16];
		swprintf(t, 16, L"DO%d", i + 1);
		g_m.hDo[i] = UiButton(hWnd, t, IDC_MON_DO_BASE + i,
				      24 + i * 108, 270, 60, 28);
	}

	/* 日志 (8,328,882,210) */
	g_m.hLog = UiLog(hWnd, IDC_MON_LOG, 8, 328, 882, 210);
}

/* ===== 窗口过程 ===== */

static LRESULT CALLBACK mon_wndproc(HWND hWnd, UINT msg, WPARAM wParam,
				    LPARAM lParam)
{
	switch (msg) {
	case WM_CREATE:
		create_controls(hWnd);
		g_m.brGreen = CreateSolidBrush(RGB(0, 200, 0));
		g_m.brGray = CreateSolidBrush(RGB(160, 160, 160));
		g_m.brRed = CreateSolidBrush(RGB(220, 40, 40));
		UiLog_Printf(g_m.hLog, L"就绪. 已自动扫描通道, 选择后连接设备");
		on_scan();   /* 打开窗口即自动扫描一次 */
		return 0;
	case WM_COMMAND: {
		int id = (int)LOWORD(wParam);
		if (HIWORD(wParam) != BN_CLICKED) {
			return 0;
		}
		if (id >= IDC_MON_DO_BASE && id < IDC_MON_DO_BASE + 8) {
			on_do_click(id - IDC_MON_DO_BASE);
			return 0;
		}
		switch (id) {
		case IDC_MON_SCAN:      on_scan(); break;
		case IDC_MON_CONNECT:   on_connect(hWnd); break;
		case IDC_MON_VERBTN:    on_version(); break;
		case IDC_MON_NMT_START: on_nmt(0x01, L"启动"); break;
		case IDC_MON_NMT_STOP:  on_nmt(0x02, L"停止"); break;
		case IDC_MON_NMT_RESET: on_nmt(0x81, L"复位节点"); break;
		case IDC_MON_NMT_RCOMM: on_nmt(0x82, L"复位通信"); break;
		default: break;
		}
		return 0;
	}
	case WM_TIMER:
		if (wParam == IDC_MON_TIMER) {
			mon_refresh();
		}
		return 0;
	case WM_APP_IO_CHANGED:
		if (wParam == 1) {   /* 心跳到达: 立即刷一次状态区 */
			mon_refresh();
		}
		return 0;
	case WM_CTLCOLORSTATIC: {
		HDC hdc = (HDC)wParam;
		int id = GetDlgCtrlID((HWND)lParam);

		if (id >= IDC_MON_DI_BASE && id < IDC_MON_DI_BASE + 16) {
			SetBkMode(hdc, TRANSPARENT);
			SetTextColor(hdc, RGB(255, 255, 255));
			return (LRESULT)(g_diOn[id - IDC_MON_DI_BASE]
					 ? g_m.brGreen : g_m.brGray);
		}
		if (id == IDC_MON_HB_LED) {
			SetBkMode(hdc, TRANSPARENT);
			if (!ComMaster_IsConnected()) {
				return (LRESULT)g_m.brGray;   /* 未连接: 灰 */
			}
			return (LRESULT)(g_hbOnline ? g_m.brGreen : g_m.brRed);
		}
		if (id == IDC_MON_LOG) {
			/* 只读日志 EDIT 也走此消息: 白底不透明防残影 */
			SetBkMode(hdc, OPAQUE);
			SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
			SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
			return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
		}
		return DefWindowProcW(hWnd, msg, wParam, lParam);
	}
	case WM_DESTROY:
		KillTimer(hWnd, IDC_MON_TIMER);
		if (g_m.brGreen) {
			DeleteObject(g_m.brGreen);
			g_m.brGreen = NULL;
		}
		if (g_m.brGray) {
			DeleteObject(g_m.brGray);
			g_m.brGray = NULL;
		}
		if (g_m.brRed) {
			DeleteObject(g_m.brRed);
			g_m.brRed = NULL;
		}
		return 0;
	}
	return DefWindowProcW(hWnd, msg, wParam, lParam);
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
