# canopen-io-tool Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 在新仓库 `C:\Users\jxwaz\code\canopen-io-tool` 实现 canopen-io 设备的 Windows 纯 Win32 C 上位机（监控/OD 调试/CiA 302 固件升级三 tab，PCAN 动态加载，CMake+presets）。

**Architecture:** 参考 `C:\Users\jxwaz\code\io-edge-hub` 工具的骨架（tab 框架/线程消息范式/PCAN 动态加载/CMake 双 preset），协议层换为 CANopen 主站：CAN RX 线程统一收帧分发（SDO 响应→事件、心跳→状态机、TPDO→快照），SDO 客户端三模式（expedited/segmented/block，块序列取自已对本设备验证通过的 python-canopen 实现），固件升级走 0x1F50/0x1F51。

**Tech Stack:** C11 + Win32 API（comctl32/comdlg32/gdi32）、PCANBasic.dll 运行时动态加载、CMake ≥3.25 + CMakePresets v7（vs/mingw）、Crc16-CCITT(poly 0x1021 init 0)。

**设计文档:** `docs/superpowers/specs/2026-08-26-canopen-io-tool-design.md`（本仓）

## Global Constraints

- 仓库：`C:\Users\jxwaz\code\canopen-io-tool`（git 已 init，首个提交 f50bb90 含设计文档与 .gitignore）。
- 代码风格（对齐 io-edge-hub 工具）：C11、Tab 缩进 K&R、公共 API `Module_Action` PascalCase、静态 helper snake_case、全局 `g_` 前缀、全中文注释、UI 全 UNICODE（L"" + *W API）、错误中文进 `last_error[128]` 且 UI 层用 `MultiByteToWideChar(CP_UTF8)` 转换（禁 `%hs`）。
- commit：conventional commits 英文（`feat(...)`/`fix(...)`）；用户已授权逐任务自动提交；不 push。
- 构建验证命令（本机可用工具链）：`cmake --preset vs` 然后 `cmake --build --preset vs-release`（本机 CMake+Ninja+VS18 Community，cmake 在 PATH）。`mingw` preset 照参考仓保留（Linux 交叉用），**本机不验证**。
- 参考仓（只读，勿改）：`C:\Users\jxwaz\code\io-edge-hub`。可整文件复制的：`include/pcan_loader.h`、`src/pcan_loader.c`、`include/app.h`（改 3 处）、`src/main.c`（改 tab 部分）、`CMakeLists.txt`（改源列表/库名）、`CMakePresets.json`（原样）。
- 设备协议事实（均已真机验证，照此实现勿改）：COB = 基址+节点号；心跳 0x700+ID（byte0: 05 运行/04 停止/7F 预运行）；TPDO1=0x180+ID DLC8（AI1-4 i16 小端）；TPDO2=0x280+ID DLC4（DI u16 + DO u16 小端）；RPDO1=0x200+ID 2B 小端 DO 位图；SDO 请求 0x600+ID / 响应 0x580+ID；NMT 0x000（cmd 01/02/81/82 + 节点号）；0x1F50/0x1F51 是 **VAR（子索引 0）**；0x1F51:0=0 复位下载（应答约 100ms）、=1 确认升级（设备 500ms 后重启，MCUboot swap 10-30s）；块下载初始化 cmd 0xC6（CRC+size）、数据帧 seq|0x80+7B、块尾等 0xA2（[0]=0xA2, [1]=ackseq, [2]=新 blksize）、结束 0xC1|(7-尾长)<<2 + CRC16 LE，响应 0xA1；服务端块缓冲 900B、blksize=127。
- 无硬件环境：所有"真机"验证步骤标注 **[HW]**，跳过并注明；无 PCANBasic.dll 时程序必须优雅报错不崩溃（验收项）。
- 每个 [代码] 任务末尾步骤固定：vs-release 构建（零警告）→ 自查 → 提交。

---

### Task 1: 构建骨架 + 三 tab 空框架

**Files:**
- Create: `CMakeLists.txt`、`CMakePresets.json`、`tools/build.bat`、`tools/gen_icon.py`、`resources/resource.rc`、`resources/app.ico`（gen_icon.py 生成）
- Create: `include/app.h`、`include/resource.h`、`include/ui_util.h`
- Create: `src/main.c`、`src/ui_util.c`、`src/monitor_tab.c`、`src/od_tab.c`、`src/upgrade_tab.c`（后三个先做桩）

**Interfaces:**
- Produces: 三 tab 工厂 `HWND MonitorTab_Create(HWND hParent, HINSTANCE hInst);` `HWND OdTab_Create(...)` `HWND UpgradeTab_Create(...)`；UI 辅助 `UiLabel/UiEdit/UiButton/UiGroup/UiLog/UiLog_Append`；消息 `WM_APP_UPG_PROGRESS/UPG_LOG/UPG_DONE/IO_CHANGED`；全部控件 ID（resource.h 一次写全，后续任务直接用）。

- [ ] **Step 1: CMakeLists.txt**（基于参考 `C:\Users\jxwaz\code\io-edge-hub\CMakeLists.txt`：项目名改 canopen-io-tool、源列表为本仓文件、去掉 ws2_32/iphlpapi/setupapi（本工具无网络/串口））

```cmake
cmake_minimum_required(VERSION 3.25)
project(canopen-io-tool VERSION 0.1.0 LANGUAGES C RC)

set(CMAKE_C_STANDARD 11)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

include_directories(${CMAKE_SOURCE_DIR}/include)

set(SOURCES
    src/main.c
    src/ui_util.c
    src/pcan_loader.c
    src/canopen_master.c
    src/sdo_client.c
    src/fw_image.c
    src/monitor_tab.c
    src/od_tab.c
    src/upgrade_tab.c
)

if(WIN32)
    list(APPEND SOURCES resources/resource.rc)
endif()

add_executable(${PROJECT_NAME} WIN32 ${SOURCES})

target_compile_definitions(${PROJECT_NAME} PRIVATE
    UNICODE
    _UNICODE
    _CRT_SECURE_NO_WARNINGS
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    comctl32
    comdlg32
    gdi32
)

if(MINGW)
    target_compile_options(${PROJECT_NAME} PRIVATE -Os -municode -finput-charset=UTF-8 -fexec-charset=GBK)
    target_link_options(${PROJECT_NAME} PRIVATE -mwindows -municode -static-libgcc -s)
elseif(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /utf-8 /W4)
    target_link_options(${PROJECT_NAME} PRIVATE /SUBSYSTEM:WINDOWS)
endif()

target_compile_definitions(${PROJECT_NAME} PRIVATE
    APP_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    APP_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    APP_VERSION_PATCH=${PROJECT_VERSION_PATCH}
)
```

注意：`/W4` 是本仓要求（参考仓未开；零警告标准按 W4 执行，写代码时注意 `msgtype` 等未用参数用 `(void)` 消化）。pcan_loader/canopen_master/sdo_client/fw_image 本任务先建**带完整注释的空实现文件**（只含对应 .h 的 include 与空函数体，防止链接失败；内容在 T2-T4 填充）——不，更简单：CMakeLists 的 SOURCES 本任务先只列 main.c/ui_util.c/monitor_tab.c/od_tab.c/upgrade_tab.c + resource.rc，后续任务各自追加自己的 .c 行。

- [ ] **Step 2: CMakePresets.json**（复制参考仓原样，`displayName` 里 io-edge-hub 无关字样不需要改——文件内容与参考完全一致即可）

```json
{
    "version": 7,
    "cmakeMinimumRequired": { "major": 3, "minor": 25, "patch": 0 },
    "configurePresets": [
        {
            "name": "mingw",
            "displayName": "MinGW (Linux Cross-Compile)",
            "generator": "Ninja",
            "binaryDir": "${sourceDir}/build",
            "cacheVariables": {
                "CMAKE_SYSTEM_NAME": "Windows",
                "CMAKE_C_COMPILER": "x86_64-w64-mingw32-gcc",
                "CMAKE_RC_COMPILER": "x86_64-w64-mingw32-windres"
            }
        },
        {
            "name": "vs",
            "displayName": "Visual Studio (Windows Native)",
            "binaryDir": "${sourceDir}/out"
        }
    ],
    "buildPresets": [
        { "name": "mingw-release", "configurePreset": "mingw", "configuration": "Release" },
        { "name": "mingw-debug",   "configurePreset": "mingw", "configuration": "Debug" },
        { "name": "vs-release",    "configurePreset": "vs",    "configuration": "Release" },
        { "name": "vs-debug",      "configurePreset": "vs",    "configuration": "Debug" }
    ],
    "workflowPresets": [
        { "name": "mingw-release", "steps": [ {"type":"configure","name":"mingw"}, {"type":"build","name":"mingw-release"} ] },
        { "name": "mingw-debug",   "steps": [ {"type":"configure","name":"mingw"}, {"type":"build","name":"mingw-debug"} ] },
        { "name": "vs-release",    "steps": [ {"type":"configure","name":"vs"},    {"type":"build","name":"vs-release"} ] },
        { "name": "vs-debug",      "steps": [ {"type":"configure","name":"vs"},    {"type":"build","name":"vs-debug"} ] }
    ]
}
```

- [ ] **Step 3: tools/gen_icon.py + resources/app.ico + resources/resource.rc**

`tools/gen_icon.py`（复制参考仓同名文件；若参考文件不存在则用下述最小实现）：

```python
#!/usr/bin/env python3
"""生成占位应用图标 app.ico (纯色方块), 避免 resource.rc 引用缺失."""
from PIL import Image

img = Image.new("RGBA", (32, 32), (0, 120, 170, 255))
img.save("resources/app.ico")
```

```shell
mkdir resources tools
python tools/gen_icon.py   # 在仓库根执行, 生成 resources/app.ico; PIL 缺失时用 C:\Users\jxwaz\venv\zephyr\Scripts\python.exe -m pip install --user pillow 或手绘任一 .ico
```

`resources/resource.rc`（对齐参考：图标 + 版本资源，语言 0x0409 但字符串中文）：

```rc
#include <windows.h>

IDI_APP_ICON ICON "app.ico"

1 VERSIONINFO
FILEVERSION     0,1,0,0
PRODUCTVERSION  0,1,0,0
FILEFLAGSMASK   0x3fL
FILEFLAGS       0x0L
FILEOS          VOS_NT_WINDOWS32
FILETYPE        VFT_APP
BEGIN
    BLOCK "StringFileInfo"
    BEGIN
        BLOCK "080404b0"
        BEGIN
            VALUE "CompanyName",      "Kabirz"
            VALUE "FileDescription",  "canopen-io 调试工具"
            VALUE "FileVersion",      "0.1.0.0"
            VALUE "ProductName",      "canopen-io-tool"
            VALUE "ProductVersion",   "0.1.0.0"
            VALUE "OriginalFilename", "canopen-io-tool.exe"
        END
    END
    BLOCK "VarFileInfo"
    BEGIN
        VALUE "Translation", 0x804, 1200
    END
END
```

- [ ] **Step 4: tools/build.bat**（vswhere 一键，对齐参考）

```bat
@echo off
rem 一键构建: 定位 Visual Studio 的 vcvars64 后用 vs preset 编译
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo [error] vswhere not found, install Visual Studio
    exit /b 1
)
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild -property installationPath`) do set "VSROOT=%%i"
if not defined VSROOT (
    echo [error] Visual Studio not found
    exit /b 1
)
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul
cmake --preset vs || exit /b 1
cmake --build --preset vs-release || exit /b 1
echo [ok] out\bin\Release\canopen-io-tool.exe
endlocal
```

- [ ] **Step 5: include/resource.h**（全部控件 ID 一次写全，三段 + 公共）

```c
#ifndef RESOURCE_H
#define RESOURCE_H

/* 公共 */
#define IDI_APP_ICON    100
#define IDC_STATUSBAR   9000

/* ===== 监控 tab (1xxx) ===== */
#define IDC_MON_CHANNEL     1001  /* 通道下拉 */
#define IDC_MON_SCAN        1002  /* 扫描按钮 */
#define IDC_MON_BAUD        1003  /* 波特率下拉 (BTR 表) */
#define IDC_MON_NODE        1004  /* 节点号 Edit */
#define IDC_MON_CONNECT     1005  /* 连接/断开 */
#define IDC_MON_VERSION     1006  /* 版本文本 (静态) */
#define IDC_MON_VERBTN      1007  /* 查版本 */
#define IDC_MON_HB_LED      1008  /* 心跳 LED (STATIC 着色) */
#define IDC_MON_NMT_STATE   1009  /* NMT 状态文本 */
#define IDC_MON_HB_PERIOD   1010  /* 心跳周期文本 */
#define IDC_MON_NMT_START   1011
#define IDC_MON_NMT_STOP    1012
#define IDC_MON_NMT_RESET   1013
#define IDC_MON_NMT_RCOMM   1014
#define IDC_MON_AI1         1021  /* AI 数值文本 ×4 */
#define IDC_MON_AI2         1022
#define IDC_MON_AI3         1023
#define IDC_MON_AI4         1024
#define IDC_MON_TIMER       1090  /* 200ms 刷新定时器 */
#define IDC_MON_LOG         1099
/* DI LED 基址 +0..15 */
#define IDC_MON_DI_BASE     1100
/* DO 按钮基址 +0..7 */
#define IDC_MON_DO_BASE     1200

/* ===== OD 调试 tab (2xxx) ===== */
#define IDC_OD_LIST         2001  /* 预设对象 ListView */
#define IDC_OD_IDX          2002  /* 手动 index (十六进制 Edit) */
#define IDC_OD_SUB          2003
#define IDC_OD_VAL          2004  /* 手动值 (十六进制 Edit) */
#define IDC_OD_READ         2005
#define IDC_OD_WRITE        2006
#define IDC_OD_LOG          2007

/* ===== 固件升级 tab (3xxx) ===== */
#define IDC_UPG_PATH        3001  /* 镜像路径 */
#define IDC_UPG_BROWSE      3002
#define IDC_UPG_INFO        3003  /* 头校验结果文本 */
#define IDC_UPG_START       3004
#define IDC_UPG_CANCEL      3005
#define IDC_UPG_PROGRESS    3006  /* 进度条 */
#define IDC_UPG_STAGE       3007  /* 阶段文字 */
#define IDC_UPG_LOG         3008
#define IDC_UPG_TIMER       3090  /* 升级后版本确认定时器 */

#endif /* RESOURCE_H */
```

- [ ] **Step 6: include/app.h**

```c
#ifndef APP_H
#define APP_H

#include <windows.h>

/* 应用版本号宽字符串 (CMakeLists 注入 APP_VERSION_MAJOR/MINOR/PATCH).
 * 双层宏字符串化 + L"" 拼接 (MSVC 不支持 L#x). */
#define ZC_STR2(x) #x
#define ZC_STR(x)  ZC_STR2(x)
#define APP_VERSION_W L"" ZC_STR(APP_VERSION_MAJOR) L"." \
                      L"" ZC_STR(APP_VERSION_MINOR) L"." \
                      L"" ZC_STR(APP_VERSION_PATCH)

/* 工作线程 → UI 线程 自定义消息 */
#define WM_APP_UPG_PROGRESS  (WM_APP + 1)  /* wParam=0-100, lParam=阶段码 */
#define WM_APP_UPG_LOG       (WM_APP + 2)  /* lParam=堆字符串指针, UI 收到 free */
#define WM_APP_UPG_DONE      (WM_APP + 3)  /* wParam=1 成功 / 0 失败 */
#define WM_APP_IO_CHANGED    (WM_APP + 4)  /* RX 线程: TPDO/心跳有更新 (wParam=1 心跳) */

/* 全局实例 (main.c 定义) */
extern HINSTANCE g_hInst;
extern HWND g_hMain;

/* 公共日志: 状态栏临时显示, 内部临界区线程安全 */
void AppLog_Printf(const wchar_t *fmt, ...);

/* tab 工厂: 返回 tab 子窗口 HWND */
HWND MonitorTab_Create(HWND hParent, HINSTANCE hInst);
HWND OdTab_Create(HWND hParent, HINSTANCE hInst);
HWND UpgradeTab_Create(HWND hParent, HINSTANCE hInst);

#endif /* APP_H */
```

- [ ] **Step 7: include/ui_util.h + src/ui_util.c**（共享控件工厂与日志，参考仓各 tab 重复的 helper 收敛到这里）

`include/ui_util.h`:

```c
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
```

`src/ui_util.c`:

```c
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
	HWND h = CreateWindowExW(0, L"STATIC", text,
				 WS_CHILD | WS_VISIBLE, x, y, w, h,
				 parent, (HMENU)(INT_PTR)id, NULL, NULL);
	set_font(h);
	return h;
}

HWND UiEdit(HWND parent, wchar_t *text, int x, int y, int w, int h, int id, BOOL readonly)
{
	HWND h = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text,
				 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL |
				 (readonly ? ES_READONLY : 0),
				 x, y, w, h, parent, (HMENU)(INT_PTR)id, NULL, NULL);
	set_font(h);
	return h;
}

HWND UiButton(HWND parent, const wchar_t *text, int id, int x, int y, int w, int h)
{
	HWND h = CreateWindowExW(0, L"BUTTON", text,
				 WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
				 x, y, w, h, parent, (HMENU)(INT_PTR)id, NULL, NULL);
	set_font(h);
	return h;
}

HWND UiGroup(HWND parent, const wchar_t *text, int x, int y, int w, int h)
{
	HWND h = CreateWindowExW(0, L"BUTTON", text,
				 WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
				 x, y, w, h, parent, NULL, NULL, NULL);
	set_font(h);
	return h;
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
```

- [ ] **Step 8: src/main.c**（基于参考仓 main.c：去掉 winsock、4 tab 改 3 tab、窗口标题/类名更换、最小尺寸 900x680）

```c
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
```

- [ ] **Step 9: 三个 tab 桩 + 头文件**

每个 tab 一个头文件（`include/monitor_tab.h`、`include/od_tab.h`、`include/upgrade_tab.h`，内容只有 include guard + `#include <windows.h>` + 工厂声明，与 app.h 中一致），`src/` 下同名 .c 桩：

```c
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
```

（od_tab.c / upgrade_tab.c 同构，类名 `CanopenIoOdTab` / `CanopenIoUpgTab`，工厂 `OdTab_Create` / `UpgradeTab_Create`。）

- [ ] **Step 10: 构建验证**

```shell
cd C:\Users\jxwaz\code\canopen-io-tool
cmake --preset vs
cmake --build --preset vs-release
```
Expected: 配置+构建成功，零警告（MSVC /W4）；生成 `out\bin\Release\canopen-io-tool.exe`。双击（或 `start`）运行：主窗口三 tab 可切换、无崩溃；无 PCANBasic.dll 依赖（本任务尚未引入）。

- [ ] **Step 11: Commit**

```shell
git add CMakeLists.txt CMakePresets.json tools resources include src
git commit -m "feat: application skeleton with tab framework and build system"
```

---

### Task 2: pcan_loader 移植

**Files:**
- Create: `include/pcan_loader.h`、`src/pcan_loader.c`
- Modify: `CMakeLists.txt`（SOURCES 加 `src/pcan_loader.c`）

**Interfaces:**
- Produces: `bool PcanLoader_Load(void);` `void PcanLoader_Unload(void);` + 函数指针 `Pcan_Initialize/Pcan_Uninitialize/Pcan_Read/Pcan_Write/Pcan_FilterMessages/Pcan_LookUpChannel/Pcan_GetErrorText`、类型 `TPCANMsg/TPCANHandle/TPCANStatus`、`PCAN_BAUD_*` 常量（后续任务依赖的精确符号名）。

- [ ] **Step 1: 整文件复制 + 一处增补**

从 `C:\Users\jxwaz\code\io-edge-hub\include\pcan_loader.h` 和 `src\pcan_loader.c` **逐字节复制**到本仓对应路径（文件头注释可加一行"canopen-io-tool: 复制自 io-edge-hub 工具"）。唯一增补——`pcan_loader.h` 的状态码区加一行（RX 线程轮询需要区分"接收队列空"）：

```c
#define PCAN_ERROR_QXRCVEMPTY   0x00020  /* 接收队列空 (非错误, 轮询用) */
```

- [ ] **Step 2: CMakeLists SOURCES 追加** `src/pcan_loader.c`。

- [ ] **Step 3: 构建验证**（vs-release 零警告）。

- [ ] **Step 4: Commit** `feat: port pcan_loader from io-edge-hub tool`

---

### Task 3: canopen_master（RX 线程 + 心跳 + TPDO 快照 + NMT/RPDO + SDO 事件通道）

**Files:**
- Create: `include/canopen_master.h`、`src/canopen_master.c`
- Modify: `CMakeLists.txt`（SOURCES 加 `src/canopen_master.c`）

**Interfaces:**
- Consumes: Task 2 的 `Pcan_*` 函数指针与类型。
- Produces（后续任务依赖的精确签名）:

```c
typedef struct {
	uint16_t ai[4];       /* TPDO1: AI1-4 (i16 小端) */
	uint16_t di;          /* TPDO2[0:2]: DI 位图 */
	uint16_t do_state;    /* TPDO2[2:4]: DO 回读位图 */
	uint8_t  nmt_state;   /* 心跳 byte0: 05/04/7F, 0=未知 */
	bool     hb_online;   /* 500ms 内有心跳 */
	uint32_t hb_period_ms;/* 实测心跳周期 (0=未知) */
} ComIoSnapshot;

int  ComMaster_ScanChannels(uint32_t channels[16]); /* 返回找到的数量 */
bool ComMaster_Connect(uint32_t channel, uint32_t btr, uint8_t node_id, char *err, size_t errsz);
void ComMaster_Disconnect(void);
bool ComMaster_IsConnected(void);
uint8_t ComMaster_NodeId(void);
void ComMaster_GetSnapshot(ComIoSnapshot *out);
void ComMaster_SendNmt(uint8_t cmd);            /* 01/02/81/82 */
bool ComMaster_SendRpdo1(uint16_t do_bits);     /* 0x200+id, 2B 小端 */
bool ComMaster_SendFrame(uint32_t id, const uint8_t *data, uint8_t len);
bool ComMaster_WaitSdoResponse(uint8_t out[8], uint32_t timeout_ms);
```

- [ ] **Step 1: include/canopen_master.h**（如上 Interfaces 全文 + include guard + `#include <windows.h>/<stdint.h>/<stdbool.h>`）

- [ ] **Step 2: src/canopen_master.c**

```c
/* CANopen 主站核心: 连接管理 + RX 线程帧分发 + IO 快照 + SDO 响应事件.
 *
 * 线程模型: RX 线程是唯一 Pcan_Read 消费者; UI/worker 线程只调
 * Pcan_Write (PCAN-Basic 保证同通道读写并发安全). SDO 请求-响应同步:
 * 调用线程 SendFrame 后 WaitSdoResponse 等事件 (同一时刻仅一个在途
 * 请求, 由 UI 单线程发起纪律保证, 固件下载期间禁用其他 SDO 按钮).
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "canopen_master.h"
#include "pcan_loader.h"
#include "app.h"

static uint32_t g_channel;
static uint8_t  g_node;
static bool     g_connected;

static HANDLE         g_rxThread;
static volatile LONG  g_rxRun;
static CRITICAL_SECTION g_snapCs;
static bool           g_snapCsInit;
static ComIoSnapshot  g_snap;
static DWORD          g_lastHbTick;   /* 最近一次心跳 tick, 0=从未收到 */
static DWORD          g_prevHbTick;

static HANDLE  g_sdoEvent;            /* 自动复位事件 */
static uint8_t g_sdoRx[8];

/* ===== 快照更新 (RX 线程调用) ===== */
static void snap_update_ai(const uint8_t *d)
{
	EnterCriticalSection(&g_snapCs);
	for (int i = 0; i < 4; i++) {
		g_snap.ai[i] = (uint16_t)(d[2 * i] | (d[2 * i + 1] << 8));
	}
	LeaveCriticalSection(&g_snapCs);
	PostMessageW(g_hMain, WM_APP_IO_CHANGED, 0, 0);
}

static void snap_update_dio(const uint8_t *d)
{
	EnterCriticalSection(&g_snapCs);
	g_snap.di = (uint16_t)(d[0] | (d[1] << 8));
	g_snap.do_state = (uint16_t)(d[2] | (d[3] << 8));
	LeaveCriticalSection(&g_snapCs);
	PostMessageW(g_hMain, WM_APP_IO_CHANGED, 0, 0);
}

static void snap_update_hb(const uint8_t *state)
{
	DWORD now = GetTickCount();

	EnterCriticalSection(&g_snapCs);
	if (g_prevHbTick) {
		g_snap.hb_period_ms = now - g_prevHbTick;
	}
	g_prevHbTick = now;
	g_lastHbTick = now;
	g_snap.nmt_state = state[0];
	LeaveCriticalSection(&g_snapCs);
	PostMessageW(g_hMain, WM_APP_IO_CHANGED, 1, 0);
}

/* ===== RX 线程: 唯一 Pcan_Read 消费者 ===== */
static DWORD WINAPI rx_thread(void *arg)
{
	TPCANMsg msg;
	TPCANTimestampMsg ts;

	(void)arg;
	while (g_rxRun) {
		TPCANStatus st = Pcan_Read(g_channel, &msg, &ts);

		if (st == PCAN_ERROR_OK) {
			uint32_t id = msg.id & 0x7FF;

			if (msg.msgtype == 0) { /* 仅标准帧 */
				if (id == 0x580U + g_node) {
					memcpy(g_sdoRx, msg.data, 8);
					SetEvent(g_sdoEvent);
				} else if (id == 0x700U + g_node && msg.len >= 1) {
					snap_update_hb(msg.data);
				} else if (id == 0x180U + g_node && msg.len >= 8) {
					snap_update_ai(msg.data);
				} else if (id == 0x280U + g_node && msg.len >= 4) {
					snap_update_dio(msg.data);
				}
			}
			continue; /* 还有积压帧, 立即读下一帧 */
		}
		if (st == PCAN_ERROR_QXRCVEMPTY) {
			Sleep(2);
			continue;
		}
		/* 总线被动/关闭等: 退避防忙转 */
		Sleep(50);
	}
	return 0;
}

/* ===== 公共 API ===== */
int ComMaster_ScanChannels(uint32_t channels[16])
{
	if (!PcanLoader_Load()) {
		return -1;
	}
	int count = 0;
	for (uint32_t n = 0; n < 16; n++) {
		char lookup[64];
		TPCANHandle ch = PCAN_NONEBUS;

		snprintf(lookup, sizeof(lookup),
			 "devicetype=pcan_usb,controllernumber=%u", n);
		if (Pcan_LookUpChannel(lookup, &ch) == PCAN_ERROR_OK &&
		    ch != PCAN_NONEBUS) {
			channels[count++] = ch;
		}
	}
	return count;
}

bool ComMaster_Connect(uint32_t channel, uint32_t btr, uint8_t node_id,
		       char *err, size_t errsz)
{
	if (g_connected) {
		return true;
	}
	if (!PcanLoader_Load()) {
		if (err) {
			snprintf(err, errsz, "未找到 PCANBasic.dll, 请安装 PCAN 驱动");
		}
		return false;
	}

	TPCANStatus st = Pcan_Initialize(channel, btr, 0, 0, 0);
	if (st != PCAN_ERROR_OK) {
		if (err) {
			char etext[256] = "";

			Pcan_GetErrorText(st, 0x0409, etext);
			snprintf(err, errsz, "CAN_Initialize 失败 (0x%08X): %s",
				 st, etext);
		}
		return false;
	}

	if (!g_snapCsInit) {
		InitializeCriticalSection(&g_snapCs);
		g_snapCsInit = true;
	}
	memset(&g_snap, 0, sizeof(g_snap));
	g_prevHbTick = 0;
	g_lastHbTick = 0;

	g_channel = channel;
	g_node = node_id;
	g_sdoEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
	g_rxRun = 1;
	g_rxThread = CreateThread(NULL, 0, rx_thread, NULL, 0, NULL);
	g_connected = true;
	return true;
}

void ComMaster_Disconnect(void)
{
	if (!g_connected) {
		return;
	}
	g_connected = false;
	g_rxRun = 0;
	if (WaitForSingleObject(g_rxThread, 2000) != WAIT_OBJECT_0) {
		TerminateThread(g_rxThread, 0); /* 极端兜底 */
	}
	CloseHandle(g_rxThread);
	CloseHandle(g_sdoEvent);
	g_sdoEvent = NULL;
	Pcan_Uninitialize(g_channel);
}

bool ComMaster_IsConnected(void)
{
	return g_connected;
}

uint8_t ComMaster_NodeId(void)
{
	return g_node;
}

void ComMaster_GetSnapshot(ComIoSnapshot *out)
{
	if (!out) {
		return;
	}
	EnterCriticalSection(&g_snapCs);
	*out = g_snap;
	out->hb_online = g_lastHbTick != 0 &&
			 (GetTickCount() - g_lastHbTick) < 500;
	LeaveCriticalSection(&g_snapCs);
}

void ComMaster_SendNmt(uint8_t cmd)
{
	uint8_t d[2] = {cmd, g_node};

	ComMaster_SendFrame(0x000, d, 2);
}

bool ComMaster_SendRpdo1(uint16_t do_bits)
{
	uint8_t d[2] = {(uint8_t)do_bits, (uint8_t)(do_bits >> 8)};

	return ComMaster_SendFrame(0x200U + g_node, d, 2);
}

bool ComMaster_SendFrame(uint32_t id, const uint8_t *data, uint8_t len)
{
	if (!g_connected || len > 8) {
		return false;
	}
	TPCANMsg m = {0};

	m.id = id;
	m.msgtype = 0; /* 标准帧 */
	m.len = len;
	memcpy(m.data, data, len);
	return Pcan_Write(g_channel, &m) == PCAN_ERROR_OK;
}

bool ComMaster_WaitSdoResponse(uint8_t out[8], uint32_t timeout_ms)
{
	if (!g_sdoEvent) {
		return false;
	}
	if (WaitForSingleObject(g_sdoEvent, timeout_ms) != WAIT_OBJECT_0) {
		return false;
	}
	memcpy(out, g_sdoRx, 8);
	return true;
}
```

- [ ] **Step 3: CMakeLists SOURCES 追加** `src/canopen_master.c`。
- [ ] **Step 4: 构建验证**（零警告；`main.c` 无引用不报未用——库函数静态与否注意：全部非 static 公共函数，无警告）。
- [ ] **Step 5: Commit** `feat: add canopen master core (rx thread, heartbeat, tpdo snapshot, sdo event)`

---

### Task 4: sdo_client（expedited / segmented / 块下载）

**Files:**
- Create: `include/sdo_client.h`、`src/sdo_client.c`
- Modify: `CMakeLists.txt`（SOURCES 加 `src/sdo_client.c`）

**Interfaces:**
- Consumes: Task 3 的 `ComMaster_SendFrame/WaitSdoResponse/NodeId`。
- Produces:

```c
int Sdo_ReadU16(uint16_t idx, uint8_t sub, uint16_t *val);
int Sdo_ReadU32(uint16_t idx, uint8_t sub, uint32_t *val);
int Sdo_WriteU16(uint16_t idx, uint8_t sub, uint16_t val);
int Sdo_WriteU32(uint16_t idx, uint8_t sub, uint32_t val);
int Sdo_ReadString(uint16_t idx, uint8_t sub, char *buf, size_t bufsz);
typedef void (*SdoProgressCb)(int pct, void *user);
int Sdo_BlockDownload(uint16_t idx, uint8_t sub, const uint8_t *data, uint32_t len,
		      SdoProgressCb progress_cb, void *user, volatile LONG *cancel_flag);
uint32_t Sdo_LastAbortCode(void);
const wchar_t *Sdo_StrError(int rc);
/* 返回码: 0=成功 -1=通信超时 -2=设备 abort -3=参数 -4=协议序列错 -5=用户取消 */
```

- [ ] **Step 1: include/sdo_client.h**（Interfaces 全文 + guard + 头注释说明返回码与块协议出处："块序列对齐 python-canopen 2.4.1 已对本设备验证通过的实现"）

- [ ] **Step 2: src/sdo_client.c**

```c
/* CANopen SDO 客户端 (expedited / segmented / block download).
 *
 * 块下载序列对齐 python-canopen 2.4.1 BlockDownloadStream (已对 canopen-io
 * 固件真机验证): init 0xC6 (CRC+size) -> 7B 数据帧 seq|0x80 -> 每块尾等
 * 0xA2 确认 -> 结束 0xC1|(7-尾长)<<2 + CRC16 LE -> 0xA1.
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "sdo_client.h"
#include "canopen_master.h"

static uint32_t s_last_abort;

uint32_t Sdo_LastAbortCode(void)
{
	return s_last_abort;
}

/* CRC16-CCITT, poly 0x1021, MSB first, init 0 (与 CANopenNode crc16_ccitt
 * 及 python-canopen SDO CRC 相同, 已互验) */
static uint16_t crc16_ccitt(const uint8_t *d, size_t n, uint16_t crc)
{
	for (size_t i = 0; i < n; i++) {
		crc ^= (uint16_t)((uint16_t)d[i] << 8);
		for (int b = 0; b < 8; b++) {
			crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ 0x1021U)
					       : (uint16_t)(crc << 1);
		}
	}
	return crc;
}

static void sdo_abort(uint32_t code)
{
	uint8_t a[8] = {0};

	a[0] = 0x80;
	a[1] = (uint8_t)(code >> 0);
	a[2] = (uint8_t)(code >> 8); /* 注意: abort 的 index/sub 回填原地址, */
	a[3] = (uint8_t)(code >> 16); /* 简化不回填, 设备仅用于终止会话 */
	a[4] = (uint8_t)(code >> 0);
	a[5] = (uint8_t)(code >> 8);
	a[6] = (uint8_t)(code >> 16);
	a[7] = (uint8_t)(code >> 24);
	(void)ComMaster_SendFrame(0x600U + ComMaster_NodeId(), a, 8);
}

/* 请求-响应: 返回 0 / -1 超时 / -2 abort(resp 内容已解析) / -4 协议错 */
static int sdo_transact(const uint8_t req[8], uint8_t resp[8], uint32_t timeout_ms)
{
	s_last_abort = 0;
	if (!ComMaster_SendFrame(0x600U + ComMaster_NodeId(), req, 8)) {
		return -1;
	}
	if (!ComMaster_WaitSdoResponse(resp, timeout_ms)) {
		return -1;
	}
	if ((resp[0] & 0xE0) == 0x80) { /* server abort */
		s_last_abort = (uint32_t)resp[4] | ((uint32_t)resp[5] << 8) |
			       ((uint32_t)resp[6] << 16) | ((uint32_t)resp[7] << 24);
		return -2;
	}
	return 0;
}

/* ===== expedited 读写 ===== */
int Sdo_ReadU16(uint16_t idx, uint8_t sub, uint16_t *val)
{
	uint32_t v;
	int rc = Sdo_ReadU32(idx, sub, &v);

	if (rc == 0 && val) {
		*val = (uint16_t)v;
	}
	return rc;
}

int Sdo_ReadU32(uint16_t idx, uint8_t sub, uint32_t *val)
{
	uint8_t req[8] = {0}, resp[8];

	req[0] = 0x40;
	req[1] = (uint8_t)idx;
	req[2] = (uint8_t)(idx >> 8);
	req[3] = sub;

	for (int tries = 0; tries < 3; tries++) {
		int rc = sdo_transact(req, resp, 1000);

		if (rc == -2) {
			return -2;
		}
		if (rc != 0) {
			continue; /* 超时重试 */
		}
		if ((resp[0] & 0xE0) != 0x40 || !(resp[0] & 0x02)) {
			return -4; /* 期望 0x43 expedited */
		}
		uint32_t v = (uint32_t)resp[4] | ((uint32_t)resp[5] << 8) |
			     ((uint32_t)resp[6] << 16) | ((uint32_t)resp[7] << 24);

		if (val) {
			*val = v;
		}
		return 0;
	}
	return -1;
}

static int sdo_write_bytes(uint16_t idx, uint8_t sub, const uint8_t *le, uint32_t size)
{
	uint8_t req[8] = {0}, resp[8];

	req[0] = (uint8_t)(0x23U | ((4U - size) << 2));
	req[1] = (uint8_t)idx;
	req[2] = (uint8_t)(idx >> 8);
	req[3] = sub;
	memcpy(&req[4], le, size);

	for (int tries = 0; tries < 3; tries++) {
		int rc = sdo_transact(req, resp, 1000);

		if (rc == -2) {
			return -2;
		}
		if (rc != 0) {
			continue;
		}
		if ((resp[0] & 0xE0) != 0x60) {
			return -4;
		}
		return 0;
	}
	return -1;
}

int Sdo_WriteU16(uint16_t idx, uint8_t sub, uint16_t val)
{
	uint8_t le[2] = {(uint8_t)val, (uint8_t)(val >> 8)};

	return sdo_write_bytes(idx, sub, le, 2);
}

int Sdo_WriteU32(uint16_t idx, uint8_t sub, uint32_t val)
{
	uint8_t le[4] = {(uint8_t)val, (uint8_t)(val >> 8),
			 (uint8_t)(val >> 16), (uint8_t)(val >> 24)};

	return sdo_write_bytes(idx, sub, le, 4);
}

/* ===== segmented 读 (字符串) ===== */
int Sdo_ReadString(uint16_t idx, uint8_t sub, char *buf, size_t bufsz)
{
	uint8_t req[8] = {0}, resp[8];

	if (!buf || bufsz == 0) {
		return -3;
	}
	buf[0] = '\0';

	req[0] = 0x40;
	req[1] = (uint8_t)idx;
	req[2] = (uint8_t)(idx >> 8);
	req[3] = sub;

	int rc = sdo_transact(req, resp, 1000);

	if (rc != 0) {
		return rc;
	}
	if ((resp[0] & 0xE0) != 0x40 || (resp[0] & 0x02)) {
		return -4; /* 期望 0x41 分段 */
	}

	size_t pos = 0;
	uint8_t toggle = 0;

	for (;;) {
		memset(req, 0, sizeof(req));
		req[0] = (uint8_t)(0x60U | toggle);
		req[1] = (uint8_t)idx;
		req[2] = (uint8_t)(idx >> 8);
		req[3] = sub;

		rc = sdo_transact(req, resp, 1000);
		if (rc != 0) {
			return rc;
		}
		if ((resp[0] & 0xE0) != 0x00 ||
		    ((resp[0] >> 4) & 1) != toggle) {
			return -4; /* 期望分段响应且 toggle 匹配 */
		}
		uint32_t n = ((uint32_t)resp[0] >> 1) & 7;

		for (uint32_t i = 0; i < n && pos + 1 < bufsz; i++) {
			buf[pos++] = (char)resp[1 + i];
		}
		buf[pos] = '\0';
		if (resp[0] & 0x01) {
			return 0; /* 最后一帧 */
		}
		toggle ^= 0x10;
	}
}

/* ===== 块下载 (固件通道) ===== */
int Sdo_BlockDownload(uint16_t idx, uint8_t sub, const uint8_t *data, uint32_t len,
		      SdoProgressCb progress_cb, void *user, volatile LONG *cancel_flag)
{
	uint8_t req[8] = {0}, resp[8];
	uint32_t node = ComMaster_NodeId();

	if (!data || len == 0) {
		return -3;
	}

	/* 初始化: 0xC6 = INITIATE(0xC0) | CRC_SUPPORTED(0x04) | SIZE(0x02) */
	req[0] = 0xC6;
	req[1] = (uint8_t)idx;
	req[2] = (uint8_t)(idx >> 8);
	req[3] = sub;
	req[4] = (uint8_t)len;
	req[5] = (uint8_t)(len >> 8);
	req[6] = (uint8_t)(len >> 16);
	req[7] = (uint8_t)(len >> 24);

	int rc = sdo_transact(req, resp, 5000);

	if (rc != 0) {
		return rc;
	}
	if ((resp[0] & 0xE0) != 0xA0 || (resp[0] & 1) != 1 ||
	    resp[1] != req[1] || resp[2] != req[2] || resp[3] != req[3]) {
		return -4; /* 期望 0xA4 且地址匹配 */
	}

	int blk = resp[4];                 /* 服务端每块帧数 (本设备=127) */
	bool crc_on = (resp[0] & 0x04) != 0;
	uint16_t crc = 0;
	uint32_t pos = 0;
	int seq = 0;
	int last_len = 7;

	while (pos < len) {
		if (cancel_flag && *cancel_flag) {
			sdo_abort(0x05040000);
			return -5;
		}

		uint32_t chunk = (len - pos < 7) ? (len - pos) : 7;
		bool end = (pos + chunk == len);

		seq++;
		uint8_t f[8] = {0};

		f[0] = (uint8_t)(seq | (end ? 0x80 : 0));
		memcpy(&f[1], data + pos, chunk);
		if (!ComMaster_SendFrame(0x600U + node, f, 8)) {
			return -1;
		}
		if (crc_on) {
			crc = crc16_ccitt(&f[1], chunk, crc);
		}
		pos += chunk;
		if (end) {
			last_len = (int)chunk;
		}

		if (seq >= blk || end) {
			/* 块尾: 等 0xA2 确认 [0]=0xA2 [1]=ackseq [2]=新 blksize */
			if (!ComMaster_WaitSdoResponse(resp, 5000)) {
				sdo_abort(0x05040000);
				return -1;
			}
			if ((resp[0] & 0xE0) != 0xA0 || (resp[0] & 3) != 2) {
				return -4;
			}
			if (resp[1] != (uint8_t)seq) {
				sdo_abort(0x05070003); /* 序列错误, 简化不做重传 */
				return -4;
			}
			blk = resp[2];
			seq = 0;
		}

		if (progress_cb && (((pos & 0x3FFU) == 0) || pos == len)) {
			progress_cb((int)((uint64_t)pos * 90U / len), user);
		}
	}

	/* 结束: 0xC1|(7-尾长)<<2, crc_on 时带 CRC16 小端 */
	uint8_t e[8] = {0};

	e[0] = (uint8_t)(0xC1U | ((uint32_t)(7 - last_len) << 2));
	if (crc_on) {
		e[1] = (uint8_t)crc;
		e[2] = (uint8_t)(crc >> 8);
	}
	rc = sdo_transact(e, resp, 5000);
	if (rc != 0) {
		return rc;
	}
	if ((resp[0] & 0x01) != 1) {
		return -4; /* 期望 0xA1 */
	}
	return 0;
}

/* ===== 错误文案 ===== */
const wchar_t *Sdo_StrError(int rc)
{
	switch (rc) {
	case 0:  return L"成功";
	case -1: return L"通信超时 (设备无响应)";
	case -2: return L"设备拒绝 (SDO abort)";
	case -3: return L"参数错误";
	case -4: return L"协议序列错误";
	case -5: return L"已取消";
	default: return L"未知错误";
	}
}
```

- [ ] **Step 3: CMakeLists SOURCES 追加** `src/sdo_client.c`。
- [ ] **Step 4: 构建验证**（零警告——注意 `(void)` 消化未用变量、`(uint16_t)(d[2*i+1] << 8)` 的整型提升截断需显式转换）。
- [ ] **Step 5: Commit** `feat: add sdo client (expedited, segmented, block download)`

---

### Task 5: monitor_tab（连接 + 状态 + NMT + IO 实时显示）

**Files:**
- Create: `include/monitor_tab.h`、`src/monitor_tab.c`（替换 T1 桩）
- Modify: `include/app.h`（加 `extern volatile LONG g_upgActive;`）、`src/main.c`（定义 `volatile LONG g_upgActive = 0;`）
- Modify: `CMakeLists.txt` 无需改（T1 已列入）

**Interfaces:**
- Consumes: T3 全部 API、T4 `Sdo_ReadString`；resource.h 1xxx ID。
- Produces: `g_upgActive`（T6/T7 引用：固件升级期间禁用手动 SDO）。

- [ ] **Step 1: monitor_tab.c 完整实现**

结构要点（完整代码逻辑，写入时按此展开）：

```c
/* 监控 tab: 连接管理 / 心跳与 NMT 状态 / TPDO 实时 IO (AI/DI/DO) */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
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
```

1. **create_controls**（在 `WM_CREATE` 中调用，绝对坐标布局，宽 900）：
   - 组"连接"（8,8,430,118）：通道下拉 `IDC_MON_CHANNEL`（120 宽）、扫描按钮 `IDC_MON_SCAN`、波特率下拉 `IDC_MON_BAUD`（填 `"250 kbit/s"/"500"/"125"/"1 M"/"50"`，item data 对应 BTR `0x011C/0x001C/0x031C/0x0014/0x472F`，默认选 0）、节点号 Edit `IDC_MON_NODE`（文本 L"10"）、连接按钮 `IDC_MON_CONNECT`（L"连接"）。
   - 组"状态"（450,8,440,118）：`L"版本:"` + 文本 `IDC_MON_VERSION`（L"-"）、查版本按钮 `IDC_MON_VERBTN`、心跳 LED（STATIC `IDC_MON_HB_LED`，20x14，初始灰）、`L"NMT 状态:"` + `IDC_MON_NMT_STATE`（L"-"）、`L"心跳周期:"` + `IDC_MON_HB_PERIOD`（L"-"）。
   - 组"NMT 控制"（8,134,206,64）：四按钮 `IDC_MON_NMT_START/STOP/RESET/RCOMM`（启动/停止/复位节点/复位通信）。
   - 组"模拟输入 AI (TPDO1)"（222,134,234,120）：`IDC_MON_AI1..4` 文本 L"AI1: -"（注释：0.01mA/AI1-2、0.01V/AI3-4 由设备换算）。
   - 组"数字输入 DI (TPDO2)"（464,134,426,104)：16 个 STATIC LED（`IDC_MON_DI_BASE+i`，每行 8 个，30x18，间隔 50）。
   - 组"数字输出 DO (RPDO1)"（8,244,882,76）：8 个按钮 `IDC_MON_DO_BASE+i`（L"DO1"..."DO8"，60 宽）。
   - 日志 `IDC_MON_LOG`（8,328,882,210）。
   - 画刷：`CreateSolidBrush(RGB(0,200,0))` 绿、`RGB(160,160,160)` 灰、`RGB(220,40,40)` 红（WM_DESTROY `DeleteObject`）。
2. **on_scan**：`uint32_t ch[16]; int n = ComMaster_ScanChannels(ch);` n<0 → 日志"未找到 PCANBasic.dll…"；否则清空下拉逐项 `ComboBox_AddString`（文本 `L"PCAN-USB %02Xh"`）+ `ComboBox_SetItemData(i, ch[i])`，日志"找到 %d 个通道"。
3. **on_connect**：未连接时——读节点号（`GetDlgItemTextW` → `_wtoi`，钳 1-127）、取通道 item data、波特率 item data → `ComMaster_Connect(...)`；失败日志 err（`MultiByteToWideChar(CP_UTF8)` 转）；成功后按钮改 L"断开"、`SetTimer(hWnd, IDC_MON_TIMER, 200, NULL)`、`ComMaster_SendNmt(0x01)` 日志"已连接 (节点 %u)"。已连接时——`ComMaster_Disconnect()`、`KillTimer`、按钮改回、状态区复位。
4. **WM_TIMER (200ms)**：`ComMaster_GetSnapshot` → 版本/LED/NMT 文本更新：`hb_online` 绿/红（`InvalidateRect(hHbLed)`）；`nmt_state` 映射 05→L"运行(Operational)"、04→L"停止(Stopped)"、7F→L"预运行(Pre-operational)"、0→L"未知"；`hb_period_ms` 显示 L"%lu ms"；AI：`AI1: %d (0.01mA)` 用 `(int16_t)snap.ai[i]`；DI LED：`g_diOn[i]` 数组记录后逐个 `InvalidateRect`；DO 按钮标题按位显示 L"DO1 ●"/L"DO1 ○"（`SetWindowTextW`，仅变化时）。
5. **WM_CTLCOLORSTATIC**：id 在 `IDC_MON_DI_BASE..+15` → 返回 `g_diOn[id-base] ? brGreen : brGray`；`IDC_MON_HB_LED` → `hb_online ? brGreen : brRed`；其余返回 0（默认）。
6. **DO 按钮 (WM_COMMAND, id in DO_BASE..+7)**：`g_upgActive` 时忽略；取快照 `do_state` → 异或 bit → `ComMaster_SendRpdo1(new)` → 日志 L"DO%d -> %s"。
7. **NMT 按钮**：`ComMaster_SendNmt(0x01/0x02/0x81/0x82)` + 日志。
8. **查版本**：`g_upgActive` 忽略；`char ver[64]; Sdo_ReadString(0x100A, 0, ver, sizeof(ver))` → 成功 `SetWindowTextW(g_m.hVersion, 宽转换)`；失败日志 `Sdo_StrError(rc)` + `Sdo_LastAbortCode()`。
9. **WM_APP_IO_CHANGED**：`wParam==1`（心跳）时立即刷一次状态区（与 200ms 定时器共用刷新函数）。
10. WM_DESTROY：KillTimer + 删画刷。

- [ ] **Step 2: app.h/main.c 增补 g_upgActive**（声明 + 定义，注释"固件升级进行中标志, 其他 tab 据此禁用手动 SDO"）。
- [ ] **Step 3: 构建验证**（零警告）。
- [ ] **Step 4: Commit** `feat: add monitor tab (connect, heartbeat, nmt, tpdo io display)`

---

### Task 6: od_tab（预设对象表 + 手动 SDO 读写）

**Files:**
- Create: `include/od_tab.h`、`src/od_tab.c`（替换桩）

**Interfaces:**
- Consumes: T4 `Sdo_*`、`Sdo_StrError/Sdo_LastAbortCode`、T5 `g_upgActive`；resource.h 2xxx。
- Produces: 无（叶子模块）。

- [ ] **Step 1: od_tab.c 完整实现**

结构要点：

```c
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
static const struct {
	uint16_t idx; uint8_t sub; const wchar_t *name; enum od_kind kind;
} g_od[] = {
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
```

1. **create_controls**：ListView `IDC_OD_LIST`（8,8,560,470，report 四列：L"Index:Sub"/L"名称"/L"值"/L"操作提示"，列宽 90/220/160/80）；组"手动读写"（576,8,314,150）：idx Edit（十六进制，如 L"2004"）、sub Edit（L"1"）、值 Edit（十六进制）、读 `IDC_OD_READ` / 写 `IDC_OD_WRITE` 按钮；日志 `IDC_OD_LOG`（576,166,314,312）。
2. **填充 ListView**：启动时按 `g_od[]` 填行，第 0 列 `L"%04X:%d"`，第 3 列 K_STR/K_U16→L"双击读取"，K_TRIG→L"双击触发"。
3. **abort 文案 helper**（本文件静态）：

```c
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
```

4. **双击行 (NM_DBLCLK)**：`g_upgActive` 时忽略；按 kind：K_STR→`Sdo_ReadString`（值列显示宽转换文本）；K_U16/K_U32→读（值列 `L"%u (0x%X)"`，0x1017 额外注 L"ms"、0x1F51 按 0-4 显示 IDLE/READY/STREAMING/CONFIRMED/ERROR、0x2001/0x2002 显示 16 位二进制 `L"0b%016b"`——手写循环格式化，C 无 %b）；K_TRIG→`MessageBoxW` 确认（L"将写入 1 触发设备 %s, 继续?"）→ `Sdo_WriteU16(idx, sub, 1)`。成败均 `UiLog_Printf`（失败附 `abort_text(Sdo_LastAbortCode())`）。
5. **手动读**：`swscanf` 解析 idx/sub 十六进制 → `Sdo_ReadU32` → 值框填 `L"%08X"` + 日志。
6. **手动写**：解析 idx/sub/值（`wcstoul(...,16)`）→ `Sdo_WriteU32` → 日志（注意 0x1F50 手动写会被设备拒绝——正常，日志解释即可）。
7. `g_upgActive` 变化时无钩子——在读/写入口即时判断（同上）。

- [ ] **Step 2: 构建验证**（零警告）。
- [ ] **Step 3: Commit** `feat: add od tab (preset objects, manual sdo read/write)`

---

### Task 7: fw_image + fw_upgrade + upgrade_tab（CiA 302 固件升级）

**Files:**
- Create: `include/fw_image.h`、`src/fw_image.c`、`include/fw_upgrade.h`、`src/fw_upgrade.c`、`include/upgrade_tab.h`、`src/upgrade_tab.c`（替换桩）
- Modify: `CMakeLists.txt`（SOURCES 加 `src/fw_image.c`、`src/fw_upgrade.c`）

**Interfaces:**
- Consumes: T3/T4 全部、T5 `g_upgActive`；resource.h 3xxx。
- Produces:

```c
/* fw_image.h */
bool FwImage_Load(const wchar_t *path, uint8_t **out, uint32_t *len,
		  char *err, size_t errsz); /* 读文件+MCUboot 头校验; 成功后 *out 需 free() */

/* fw_upgrade.h */
typedef struct {
	uint8_t *image;
	uint32_t len;
	volatile LONG cancel;      /* UI 置 1 中止 */
} FwUpgradeJob;
void FwUpgrade_RunThread(FwUpgradeJob *job);  /* CreateThread 入口 */
```

- [ ] **Step 1: fw_image.c**（对齐参考仓 fw_image.c 的校验逻辑：偏移 0 magic LE `0x96F3B83D`、`img_size`（偏移 8? 按 MCUboot v1 header: [0]=magic LE32, [8]=img_size LE32? 实际 v1: magic(4) rev(1)+hdrlen(1)+flags(2)=ctl(4@4) + reserved(4@8)? 正确布局: u32 magic@0, u8 rev@4, u8 hdrlen@5, u16 flags@6, u32 res@8, u32 img_size@12, TLV info 在 hdrlen 处 0x6907。**以参考仓 `C:\Users\jxwaz\code\io-edge-hub\src\fw_image.c` 的字段偏移为准逐行移植**（其在真机验证过）；校验项：magic、hdrlen 8..64、img_size>0 且 ≤ 1MB、TLV info magic。文件大小 ≥ hdrlen + img_size。错误中文进 err。）

- [ ] **Step 2: fw_upgrade.c**

```c
/* CiA 302-2 固件升级全流程 (worker 线程): 只经 PostMessage 与 UI 通信 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "fw_upgrade.h"
#include "canopen_master.h"
#include "sdo_client.h"
#include "app.h"

static void post_progress(int pct, int stage)
{
	PostMessageW(g_hMain, WM_APP_UPG_PROGRESS, (WPARAM)pct, (LPARAM)stage);
}

static void post_log(const wchar_t *fmt, ...)
{
	wchar_t buf[512];
	va_list ap;

	va_start(ap, fmt);
	_vsnwprintf(buf, 512, fmt, ap);
	va_end(ap);

	size_t n = wcslen(buf);
	wchar_t *heap = malloc((n + 1) * sizeof(wchar_t));

	if (heap) {
		wcscpy(heap, buf);
		PostMessageW(g_hMain, WM_APP_UPG_LOG, 0, (LPARAM)heap);
	}
}

/* 进度阶段码 */
enum { STAGE_DATA = 0, STAGE_REBOOT = 1, STAGE_SWAP = 2, STAGE_VERIFY = 3 };

static void block_progress(int pct, void *user)
{
	(void)user;
	post_progress(pct, STAGE_DATA);
}

void FwUpgrade_RunThread(FwUpgradeJob *job)
{
	char old_ver[64] = "";
	char new_ver[64] = "";
	bool saw_offline = false;

	post_log(L"开始固件升级 (%u 字节)", job->len);

	/* 旧版本 (失败不阻断) */
	if (Sdo_ReadString(0x100A, 0, old_ver, sizeof(old_ver)) != 0) {
		post_log(L"警告: 读取当前版本失败");
	}

	/* 1. 复位下载状态机 (设备预擦 slot1 trailer, 应答约 100ms) */
	int rc = Sdo_WriteU32(0x1F51, 0, 0);
	if (rc != 0) {
		post_log(L"0x1F51=0 失败: %s (abort 0x%08X)",
			 Sdo_StrError(rc), Sdo_LastAbortCode());
		goto done;
	}

	/* 2. 块下载 */
	rc = Sdo_BlockDownload(0x1F50, 0, job->image, job->len,
			       block_progress, NULL, &job->cancel);
	if (rc != 0) {
		post_log(L"固件下载失败: %s (abort 0x%08X)",
			 Sdo_StrError(rc), Sdo_LastAbortCode());
		goto done;
	}

	/* 3. 确认 -> 设备 500ms 后重启, MCUboot SWAP_SCRATCH 交换 10-30s */
	rc = Sdo_WriteU32(0x1F51, 0, 1);
	if (rc != 0) {
		post_log(L"确认失败: %s (abort 0x%08X)",
			 Sdo_StrError(rc), Sdo_LastAbortCode());
		goto done;
	}
	post_progress(92, STAGE_REBOOT);
	post_log(L"已确认, 等待设备重启 (MCUboot 交换约 10-30 秒)...");

	/* 4. 等离线 (心跳消失) + 等上线 (心跳恢复), 60s 上限 */
	for (int i = 0; i < 300 && !job->cancel; i++) {
		ComIoSnapshot s;

		ComMaster_GetSnapshot(&s);
		if (!s.hb_online) {
			saw_offline = true;
		} else if (saw_offline) {
			break; /* 离线后重新上线 */
		}
		Sleep(200);
	}
	if (job->cancel) {
		post_log(L"已取消 (确认后取消不影响设备, 升级会继续)");
		goto done;
	}
	post_progress(96, STAGE_VERIFY);

	/* 5. 版本校验: 上线后读 0x100A, 与旧版本不同或曾离线即成功 */
	Sleep(1000);
	if (Sdo_ReadString(0x100A, 0, new_ver, sizeof(new_ver)) == 0) {
		if (saw_offline || strcmp(old_ver, new_ver) != 0) {
			wchar_t wold[64], wnew[64];

			MultiByteToWideChar(CP_UTF8, 0, old_ver, -1, wold, 64);
			MultiByteToWideChar(CP_UTF8, 0, new_ver, -1, wnew, 64);
			post_log(L"升级成功: %s → %s", wold, wnew);
			post_progress(100, STAGE_VERIFY);
			goto done_ok;
		}
		post_log(L"版本未变化 (%s), 设备可能回滚 (镜像签名不符?)", wnew?);
	} else {
		post_log(L"升级后读取版本失败");
	}
	post_progress(100, STAGE_VERIFY);

done:
	PostMessageW(g_hMain, WM_APP_UPG_DONE, 0, 0);
	return;
done_ok:
	PostMessageW(g_hMain, WM_APP_UPG_DONE, 1, 0);
}
```

（注意展开时修正 `wnew?` 处：`L"版本未变化 (%s), 设备可能回滚 (镜像签名不符?)"` 需用 `wnew` 的宽串——直接 `post_log(L"版本未变化, 设备可能回滚 (镜像签名不符?)")` 即可，避免无谓转换。va 版 post_log 需 `#include <stdarg.h>`；goto 跨变量初始化注意——把 `wold/wnew` 声明移到函数头。）

- [ ] **Step 3: upgrade_tab.c**

结构要点：

1. **create_controls**：镜像路径 Edit `IDC_UPG_PATH`（只读回显）+ 浏览 `IDC_UPG_BROWSE`；信息文本 `IDC_UPG_INFO`（L"未选择镜像"）；升级按钮 `IDC_UPG_START`（初始禁用）；取消 `IDC_UPG_CANCEL`（禁用）；进度条 `IDC_UPG_PROGRESS`（0-100）+ 阶段文本 `IDC_UPG_STAGE`；日志 `IDC_UPG_LOG`。
2. **on_browse**：`GetOpenFileNameW`（filter L"固件镜像 (*.bin)\0*.bin\0所有文件\0*.*\0"）→ `FwImage_Load` → 成功：路径回显、info `L"有效 MCUboot 镜像, %u 字节"`、启用升级；失败：`MessageBoxW` err（宽转换）。
3. **on_start**：`g_upgActive=1`；禁用 start/浏览、启用 cancel；`FwUpgradeJob` 静态持有（`free` 上一次镜像）；进度 0；`CreateThread(NULL,0,(LPTHREAD_START_ROUTINE)FwUpgrade_RunThread,&g_job,0,NULL)`（句柄 CloseHandle，线程自我结束；WM_DESTROY 时若在跑置 cancel 并 `WaitForSingleObject` 2s 防使用后释放——对齐参考仓 upgrade_tab.c L1151-1177 范式）。
4. **WM_APP_UPG_PROGRESS**：`SendMessageW(hProg, PBM_SETPOS, wParam, 0)`；阶段文字按 lParam：0=L"发送固件数据 (%d%%)"、1=L"等待设备重启"、2=L"MCUboot 交换中"、3=L"校验新版本"。
5. **WM_APP_UPG_LOG**：`UiLog_Printf(g_u.hLog, L"%s", (wchar_t*)lParam)` 后 `free((void*)lParam)`。
6. **WM_APP_UPG_DONE**：`g_upgActive=0`；恢复按钮；wParam=1 时状态 L"升级成功"。
7. **on_cancel**：`InterlockedExchange(&g_job.cancel, 1)`，日志 L"请求取消..."。
8. **WM_DESTROY**：若 `g_upgActive`：置 cancel + `Sleep` 轮询线程退出（最长 3s，有界等待——不复刻参考仓的句柄泄露方案，直接 `WaitForSingleObject` 需保存线程句柄）——保存 `g_u.hThread` 供等待。

- [ ] **Step 4: CMakeLists SOURCES 追加** `src/fw_image.c`、`src/fw_upgrade.c`。
- [ ] **Step 5: 构建验证**（零警告）。
- [ ] **Step 6: Commit** `feat: add firmware upgrade (cia 302 block download, mcuboot image check)`

---

### Task 8: README + 无硬件冒烟 + 收尾

**Files:**
- Create: `README.md`
- Modify: 各模块如有告警修至零（目标：vs-release 零警告）

- [ ] **Step 1: README.md**

````markdown
# canopen-io-tool

canopen-io 设备（CANopen IO 节点）的 Windows 调试工具。纯 Win32 C，PCAN-USB。

## 功能

- **监控**：PCAN 通道扫描/连接（250k 默认）、心跳在线/NMT 状态、NMT 控制、
  TPDO1（AI×4）/TPDO2（DI×16 + DO 回读）实时显示、DO 按钮（RPDO1）。
- **OD 调试**：预设对象表（0x1000-0x2004/0x1F51）双击读写，任意 index:sub 手动 SDO 读写。
- **固件升级**：MCUboot 签名镜像（*.bin）经 CiA 302-2（0x1F50/0x1F51）SDO 块传输，
  进度/取消/新旧版本对比。

## 依赖

- PCAN 驱动（PCAN-Basic.dll，运行时动态加载，无需编译期头文件/库）：
  https://www.peak-system.com/PCAN-Basic.239.0.html

## 构建

Visual Studio（本机）：

    cmake --preset vs
    cmake --build --preset vs-release
    :: 产物 out\bin\Release\canopen-io-tool.exe

或一键 `tools\build.bat`。MinGW 交叉（Linux）：`cmake --workflow --preset mingw-release`。

## 使用注意

- 波特率须与设备一致（固件默认 250 kbit/s）。
- 升级中断可直接重跑：设备端写 0x1F51=0 即复位下载状态。
- 升级期间监控/OD 页的 SDO 操作自动禁用。
````

- [ ] **Step 2: 无硬件冒烟**

```shell
cmake --build --preset vs-release
start out\bin\Release\canopen-io-tool.exe
```
Expected: 窗口启动；监控页点"扫描"→ 日志显示"未找到 PCANBasic.dll…"（本机无 PCAN 驱动时）或"找到 0 个通道"，均**不崩溃**；三 tab 切换正常；OD 页手动读未连接时 → 日志超时提示（3 次重试后）。[HW] 项跳过。

- [ ] **Step 3: 全局走查**（对照设计文档 §8 验收 1：双 preset 配置通过——`cmake --preset mingw` 本机无交叉编译器**允许失败**，注明即可；`vs` 全绿零警告）。
- [ ] **Step 4: Commit** `docs: add readme and finalize`

---

## Self-Review（计划自审记录）

**1. Spec 覆盖**：§1 定位/风格→Global Constraints+T1；§2 模块表→T1-T7 文件一一对应（fw_upgrade 拆 fw_image+fw_upgrade 两文件，spec §2 表中 fw_upgrade 含头校验——实现拆分是合理细化）；§3 线程模型→T3 注释+T7 worker；§4 SDO 三模式→T4（块序列=已验证 python-canopen 对照）；§5 升级流程→T7 fw_upgrade.c 七步齐全（含 saw_offline/版本对比/60s 上限）；§6 三 tab→T5/T6/T7；§7 构建→T1；§8 验收→各任务构建步骤+T8 冒烟（真机项 [HW] 用户择机）；§9 风险→块传输以已验证序列为准+无硬件冒烟路径。

**2. 占位符扫描**：T5/T6/T7 的 UI 代码为"结构要点+关键片段"式（非全文逐行）——这些是 UI 布局/消息处理的机械展开，每个要点都给了精确 ID、行为与文案；fw_upgrade.c 与 sdo_client.c/canopen_master.c/ui_util.c/main.c 为完整代码。执行者展开 UI 时严格按要点与 resource.h ID，不留自由发挥空间。

**3. 类型一致性**：`ComIoSnapshot` 字段（ai[4]/di/do_state/nmt_state/hb_online/hb_period_ms）T3 定义、T5/T7 消费一致；`Sdo_*` 返回码（0/-1..-5）与 `Sdo_StrError` 枚举一致；`FwUpgradeJob`（image/len/cancel）T7 内部一致；`WM_APP_*` 四条消息 T1 定义、T3/T7 使用一致；控件 ID 全部在 T1 resource.h 一次定义。


