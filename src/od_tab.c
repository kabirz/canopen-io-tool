/* OD 调试 tab: 预设对象 ListView + 任意 index:sub 手动 SDO 读写 */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include "od_tab.h"
#include "canopen_master.h"
#include "sdo_client.h"
#include "ui_util.h"
#include "app.h"
#include "resource.h"

/* 预设对象表: kind 决定读写方式与展示 */
enum od_kind { K_U16, K_U32, K_STR, K_TRIG };
struct od_preset {
	uint16_t idx; uint8_t sub; const wchar_t *name; enum od_kind kind;
};
static const struct od_preset g_od[] = {
	{0x1000, 0, L"设备类型",           K_U32},
	{0x1008, 0, L"设备名称 (1008)",    K_STR},
	{0x1009, 0, L"硬件版本 (1009)",    K_STR},
	{0x100A, 0, L"软件版本 (100A)",    K_STR},
	{0x1017, 0, L"心跳时间 ms (1017)", K_U16},
	{0x1018, 1, L"身份 供应商ID",      K_U32},
	{0x1018, 2, L"身份 产品码",        K_U32},
	{0x1018, 3, L"身份 修订号",        K_U32},
	{0x1018, 4, L"身份 序列号",        K_U32},
	{0x2000, 1, L"AI1 (0.01 单位)",    K_U16},
	{0x2000, 2, L"AI2 (0.01 单位)",    K_U16},
	{0x2000, 3, L"AI3 (0.01 单位)",    K_U16},
	{0x2000, 4, L"AI4 (0.01 单位)",    K_U16},
	{0x2001, 0, L"DI 位图",            K_U16},
	{0x2002, 0, L"DO 控制",            K_U16},
	{0x2004, 1, L"配置 DI 使能",       K_U16},
	{0x2004, 2, L"配置 AI 使能",       K_U16},
	{0x2004, 3, L"配置 DI 采样间隔ms", K_U16},
	{0x2004, 4, L"配置 AI 采样间隔ms", K_U16},
	{0x2004, 5, L"保存参数 (写1触发)", K_TRIG},
	{0x2004, 6, L"重启设备 (写1触发)", K_TRIG},
	{0x1F51, 0, L"固件下载状态",       K_U32},
};
#define OD_COUNT (int)(sizeof(g_od) / sizeof(g_od[0]))

typedef struct {
	HWND hList;                    /* 预设对象 ListView */
	HWND hIdx, hSub, hVal;         /* 手动读写输入框 */
	HWND hLog;
} OdUi;

static OdUi g_o;

/* 设备 abort code 中文文案 (仅列本设备协议涉及的码) */
static const wchar_t *abort_text(uint32_t code)
{
	switch (code) {
	case 0x06010002: return L"对象为只读/写访问被拒";
	case 0x06010001: return L"对象为只写";
	case 0x06090011: return L"子索引不存在";
	case 0x0609001A: return L"值类型不匹配";
	case 0x06090030: return L"值无效 (如触发值非 1)";
	case 0x06090031: return L"值超出上限 (被钳位前的原始值)";
	case 0x06070013: return L"数据长度不符";
	case 0x08000020: return L"数据传输失败 (设备侧 flash/stream 错误)";
	case 0x08000022: return L"设备当前状态不允许 (如升级中)";
	default:          return L"其他 abort";
	}
}

/* SDO 操作失败统一日志: 通信层文案 + 设备 abort 文案 */
static void log_sdo_fail(const wchar_t *op, uint16_t idx, uint8_t sub, int rc)
{
	UiLog_Printf(g_o.hLog, L"%s %04X:%u 失败: %s (abort=0x%08X %s)",
		     op, (unsigned)idx, (unsigned)sub, Sdo_StrError(rc),
		     (unsigned)Sdo_LastAbortCode(), abort_text(Sdo_LastAbortCode()));
}

/* 0x1F51 固件下载状态 0-4 的名称 */
static const wchar_t *fw_state_name(uint32_t v)
{
	switch (v) {
	case 0: return L"IDLE";
	case 1: return L"READY";
	case 2: return L"STREAMING";
	case 3: return L"CONFIRMED";
	case 4: return L"ERROR";
	default: return L"未知状态";
	}
}

/* 值列格式化: 基础 "十进制 (十六进制)", 部分对象附加注释
 * (0x1017 心跳 ms / 0x1F51 下载状态名 / 0x2001、0x2002 位图 16 位二进制) */
static void format_value(uint16_t idx, uint32_t v, wchar_t *out, int cap)
{
	if (idx == 0x1F51) {
		swprintf(out, cap, L"%u (0x%X) %s", (unsigned)v, (unsigned)v,
			 fw_state_name(v));
		return;
	}
	if (idx == 0x2001 || idx == 0x2002) {
		wchar_t bin[17];   /* C 无 %b, 手写 16 位二进制 */
		for (int i = 0; i < 16; i++) {
			bin[i] = (v & (1u << (15 - i))) ? L'1' : L'0';
		}
		bin[16] = L'\0';
		swprintf(out, cap, L"%u (0x%X) 0b%s", (unsigned)v, (unsigned)v, bin);
		return;
	}
	if (idx == 0x1017) {
		swprintf(out, cap, L"%u (0x%X) ms", (unsigned)v, (unsigned)v);
		return;
	}
	swprintf(out, cap, L"%u (0x%X)", (unsigned)v, (unsigned)v);
}

/* ===== WM_CREATE: 创建所有控件 (绝对坐标, tab 宽 900) ===== */

static void create_controls(HWND hWnd)
{
	LVCOLUMNW col;
	LVITEMW it;

	/* 预设对象 ListView (8,8,560,470): Index:Sub / 名称 / 值 / 操作提示 */
	g_o.hList = CreateWindowExW(0, WC_LISTVIEWW, L"",
			WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL |
			LVS_SHOWSELALWAYS | WS_BORDER,
			8, 8, 560, 470, hWnd, (HMENU)(INT_PTR)IDC_OD_LIST,
			NULL, NULL);
	SendMessageW(g_o.hList, WM_SETFONT,
		     (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
	ListView_SetExtendedListViewStyle(g_o.hList,
					  LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
	memset(&col, 0, sizeof(col));
	col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
	col.cx = 90;  col.pszText = (LPWSTR)L"Index:Sub"; col.iSubItem = 0;
	ListView_InsertColumn(g_o.hList, 0, &col);
	col.cx = 220; col.pszText = (LPWSTR)L"名称";      col.iSubItem = 1;
	ListView_InsertColumn(g_o.hList, 1, &col);
	col.cx = 160; col.pszText = (LPWSTR)L"值";        col.iSubItem = 2;
	ListView_InsertColumn(g_o.hList, 2, &col);
	col.cx = 80;  col.pszText = (LPWSTR)L"操作提示";  col.iSubItem = 3;
	ListView_InsertColumn(g_o.hList, 3, &col);

	/* 预设行: 第 0 列 Index:Sub, 第 3 列操作提示 */
	for (int i = 0; i < OD_COUNT; i++) {
		wchar_t ids[16];
		swprintf(ids, 16, L"%04X:%d", (unsigned)g_od[i].idx,
			 (int)g_od[i].sub);
		memset(&it, 0, sizeof(it));
		it.mask = LVIF_TEXT;
		it.iItem = i;
		it.pszText = ids;
		ListView_InsertItem(g_o.hList, &it);
		ListView_SetItemText(g_o.hList, i, 1, (LPWSTR)g_od[i].name);
		ListView_SetItemText(g_o.hList, i, 2, (LPWSTR)L"-");
		ListView_SetItemText(g_o.hList, i, 3,
			(LPWSTR)(g_od[i].kind == K_TRIG ? L"双击触发" : L"双击读取"));
	}

	/* 组 "手动读写" (576,8,314,150): idx/sub/值 编辑框 + 读/写按钮 */
	UiGroup(hWnd, L"手动读写", 576, 8, 314, 150);
	UiLabel(hWnd, L"Index:", 584, 32, 36, 14, 0);
	g_o.hIdx = UiEdit(hWnd, L"2004", 622, 28, 60, 20, IDC_OD_IDX, FALSE);
	UiLabel(hWnd, L"Sub:", 694, 32, 26, 14, 0);
	g_o.hSub = UiEdit(hWnd, L"1", 724, 28, 46, 20, IDC_OD_SUB, FALSE);
	UiLabel(hWnd, L"值:", 584, 60, 22, 14, 0);
	g_o.hVal = UiEdit(hWnd, L"", 610, 56, 272, 20, IDC_OD_VAL, FALSE);
	UiButton(hWnd, L"读取", IDC_OD_READ, 586, 90, 134, 26);
	UiButton(hWnd, L"写入", IDC_OD_WRITE, 728, 90, 150, 26);
	UiButton(hWnd, L"一键读取预设表", IDC_OD_READALL, 586, 120, 292, 22);
	UiLabel(hWnd, L"Index/Sub/值 均按十六进制 (如 2004 / 1 / 1)",
		584, 146, 300, 12, 0);

	/* 日志 (576,166,314,312) */
	g_o.hLog = UiLog(hWnd, IDC_OD_LOG, 576, 166, 314, 312);
}

/* ===== 事件处理 ===== */

/* 双击预设行: 按对象类型读 / 写 1 触发 */
/* 单行读取 (K_STR/K_U16/K_U32; K_TRIG 不适用): 回填 ListView 值列并记日志,
 * 返回 SDO 结果码. 双击读取与一键读取共用. */
static int od_read_row(int sel)
{
	const struct od_preset *p = &g_od[sel];
	int rc;
	wchar_t vs[128];

	if (p->kind == K_STR) {
		char buf[128];

		rc = Sdo_ReadString(p->idx, p->sub, buf, sizeof(buf));
		if (rc == 0) {
			MultiByteToWideChar(CP_UTF8, 0, buf, -1, vs, 128);
			ListView_SetItemText(g_o.hList, sel, 2, vs);
			UiLog_Printf(g_o.hLog, L"读 %04X:%u %s = \"%s\"",
				     (unsigned)p->idx, (unsigned)p->sub,
				     p->name, vs);
		} else {
			log_sdo_fail(L"读", p->idx, p->sub, rc);
		}
		return rc;
	}

	uint32_t val = 0;

	if (p->kind == K_U16) {
		uint16_t v16 = 0;

		rc = Sdo_ReadU16(p->idx, p->sub, &v16);
		val = v16;
	} else {
		rc = Sdo_ReadU32(p->idx, p->sub, &val);
	}
	if (rc == 0) {
		format_value(p->idx, val, vs, 128);
		ListView_SetItemText(g_o.hList, sel, 2, vs);
		UiLog_Printf(g_o.hLog, L"读 %04X:%u %s = %s",
			     (unsigned)p->idx, (unsigned)p->sub, p->name, vs);
	} else {
		log_sdo_fail(L"读", p->idx, p->sub, rc);
	}
	return rc;
}

/* 一键读取: 遍历全部预设行 (触发类跳过), 汇总成败 */
static void on_read_all(HWND hWnd)
{
	int ok = 0, fail = 0, skip = 0;

	(void)hWnd;
	if (g_upgActive) {
		UiLog_Printf(g_o.hLog, L"固件升级进行中, SDO 操作已暂停");
		return;
	}
	if (!ComMaster_IsConnected()) {
		UiLog_Printf(g_o.hLog, L"未连接");
		return;
	}
	for (int i = 0; i < OD_COUNT; i++) {
		if (g_od[i].kind == K_TRIG) {
			skip++;
			continue;
		}
		if (od_read_row(i) == 0) {
			ok++;
		} else {
			fail++;
		}
	}
	UiLog_Printf(g_o.hLog, L"一键读取完成: %d 成功 / %d 失败 / %d 跳过 (触发类)",
		     ok, fail, skip);
}

static void on_dblclk(HWND hWnd)
{
	int sel, rc;

	if (g_upgActive) {   /* 固件升级中: 禁止手动 SDO */
		UiLog_Printf(g_o.hLog, L"固件升级进行中, SDO 操作已暂停");
		return;
	}
	if (!ComMaster_IsConnected()) {
		UiLog_Printf(g_o.hLog, L"未连接");
		return;
	}
	sel = ListView_GetNextItem(g_o.hList, -1, LVNI_SELECTED);
	if (sel < 0 || sel >= OD_COUNT) {
		return;
	}

	if (g_od[sel].kind == K_TRIG) {
		wchar_t m[128];

		swprintf(m, 128, L"将写入 1 触发设备 %s, 继续?", g_od[sel].name);
		if (MessageBoxW(hWnd, m, L"触发确认",
				MB_YESNO | MB_ICONQUESTION) != IDYES) {
			return;
		}
		rc = Sdo_WriteU16(g_od[sel].idx, g_od[sel].sub, 1);
		if (rc == 0) {
			UiLog_Printf(g_o.hLog, L"已写 %04X:%u = 1 (触发 %s)",
				     (unsigned)g_od[sel].idx,
				     (unsigned)g_od[sel].sub, g_od[sel].name);
		} else {
			log_sdo_fail(L"触发", g_od[sel].idx, g_od[sel].sub, rc);
		}
		return;
	}
	od_read_row(sel);
}

/* 手动读: 解析 Index/Sub (十六进制) → Sdo_ReadU32 → 回填值框 */
static void on_manual_read(HWND hWnd)
{
	wchar_t widx[16], wsub[16];
	unsigned idx, sub;
	uint32_t val = 0;
	int rc;

	if (g_upgActive) {   /* 固件升级中: 禁止手动 SDO */
		UiLog_Printf(g_o.hLog, L"固件升级进行中, SDO 操作已暂停");
		return;
	}
	if (!ComMaster_IsConnected()) {
		UiLog_Printf(g_o.hLog, L"未连接");
		return;
	}
	GetDlgItemTextW(hWnd, IDC_OD_IDX, widx, 16);
	GetDlgItemTextW(hWnd, IDC_OD_SUB, wsub, 16);
	if (swscanf(widx, L"%x", &idx) != 1 || swscanf(wsub, L"%x", &sub) != 1 ||
	    idx > 0xFFFF || sub > 0xFF) {
		UiLog_Printf(g_o.hLog, L"Index/Sub 应为十六进制 (如 2004 / 1)");
		return;
	}
	rc = Sdo_ReadU32((uint16_t)idx, (uint8_t)sub, &val);
	if (rc == 0) {
		wchar_t wv[16];
		swprintf(wv, 16, L"%08X", (unsigned)val);
		SetWindowTextW(g_o.hVal, wv);
		UiLog_Printf(g_o.hLog, L"读 %04X:%02X = 0x%08X (%u)",
			     idx, sub, (unsigned)val, (unsigned)val);
	} else {
		log_sdo_fail(L"读", (uint16_t)idx, (uint8_t)sub, rc);
	}
}

/* 手动写: 解析 Index/Sub/值 (十六进制) → Sdo_WriteU32 */
static void on_manual_write(HWND hWnd)
{
	wchar_t widx[16], wsub[16], wval[16];
	wchar_t *end;
	unsigned long idx, sub, val;
	int rc;

	if (g_upgActive) {   /* 固件升级中: 禁止手动 SDO */
		UiLog_Printf(g_o.hLog, L"固件升级进行中, SDO 操作已暂停");
		return;
	}
	if (!ComMaster_IsConnected()) {
		UiLog_Printf(g_o.hLog, L"未连接");
		return;
	}
	GetDlgItemTextW(hWnd, IDC_OD_IDX, widx, 16);
	GetDlgItemTextW(hWnd, IDC_OD_SUB, wsub, 16);
	GetDlgItemTextW(hWnd, IDC_OD_VAL, wval, 16);
	idx = wcstoul(widx, &end, 16);
	if (end == widx || idx > 0xFFFF) {
		UiLog_Printf(g_o.hLog, L"Index 应为十六进制 (如 2004)");
		return;
	}
	sub = wcstoul(wsub, &end, 16);
	if (end == wsub || sub > 0xFF) {
		UiLog_Printf(g_o.hLog, L"Sub 应为十六进制 (如 1)");
		return;
	}
	val = wcstoul(wval, &end, 16);
	if (end == wval) {
		UiLog_Printf(g_o.hLog, L"值应为十六进制 (如 0001)");
		return;
	}
	if (idx == 0x1F50) {
		UiLog_Printf(g_o.hLog,
			     L"注: 0x1F50 仅供固件块下载流程使用, 手动写会被设备拒绝 (属正常)");
	}
	rc = Sdo_WriteU32((uint16_t)idx, (uint8_t)sub, (uint32_t)val);
	if (rc == 0) {
		UiLog_Printf(g_o.hLog, L"已写 %04X:%02X = 0x%08X",
			     (unsigned)idx, (unsigned)sub, (unsigned)val);
	} else {
		log_sdo_fail(L"写", (uint16_t)idx, (uint8_t)sub, rc);
	}
}

/* ===== 窗口过程 ===== */

static LRESULT CALLBACK od_wndproc(HWND hWnd, UINT msg, WPARAM wParam,
				   LPARAM lParam)
{
	switch (msg) {
	case WM_CREATE:
		create_controls(hWnd);
		UiLog_Printf(g_o.hLog,
			     L"就绪. 双击列表行读取预设对象, 或在右侧输入 Index:Sub 手动读写");
		return 0;
	case WM_COMMAND: {
		int id = (int)LOWORD(wParam);
		if (HIWORD(wParam) != BN_CLICKED) {
			return 0;
		}
		switch (id) {
		case IDC_OD_READ:  on_manual_read(hWnd); break;
		case IDC_OD_READALL: on_read_all(hWnd); break;
		case IDC_OD_WRITE: on_manual_write(hWnd); break;
		default: break;
		}
		return 0;
	}
	case WM_NOTIFY: {
		LPNMHDR pnmh = (LPNMHDR)lParam;
		if (pnmh->hwndFrom == g_o.hList && pnmh->code == NM_DBLCLK) {
			on_dblclk(hWnd);
		}
		return 0;
	}
	case WM_CTLCOLORSTATIC: {
		HDC hdc = (HDC)wParam;

		if (GetDlgCtrlID((HWND)lParam) == IDC_OD_LOG) {
			/* 只读日志 EDIT: 白底不透明防残影 */
			SetBkMode(hdc, OPAQUE);
			SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
			SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
			return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
		}
		return DefWindowProcW(hWnd, msg, wParam, lParam);
	}
	}
	return DefWindowProcW(hWnd, msg, wParam, lParam);
}

HWND OdTab_Create(HWND hParent, HINSTANCE hInst)
{
	WNDCLASSEXW wc = { .cbSize = sizeof(wc) };
	wc.lpfnWndProc = od_wndproc;
	wc.hInstance = hInst;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
	wc.lpszClassName = L"CanopenIoOdTab";
	RegisterClassExW(&wc);
	return CreateWindowExW(0, wc.lpszClassName, L"", WS_CHILD | WS_CLIPCHILDREN,
			       0, 0, 0, 0, hParent, NULL, hInst, NULL);
}
