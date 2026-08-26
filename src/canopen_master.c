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
				if (id == 0x580U + g_node && msg.len >= 8) {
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
