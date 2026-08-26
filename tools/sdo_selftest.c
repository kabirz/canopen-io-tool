/* canopen-io-tool 协议自测 (控制台): 复用产品协议模块做真机 bring-up 验证.
 *
 * 构建: cmake 选项 CANOPEN_IO_TOOL_SELFTEST=ON 时追加 canopen-io-selftest 目标.
 * 用法: canopen-io-selftest [node_id] [--upgrade image.bin]
 *   无 --upgrade: 读一圈 OD 对象 + DO 翻转测试
 *   --upgrade: 走完整 CiA 302 固件升级流程 (含版本对比)
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pcan_loader.h"
#include "canopen_master.h"
#include "sdo_client.h"
#include "fw_image.h"

/* canopen_master 引用的全局 (无 UI, PostMessage 到 NULL 静默失败) */
HINSTANCE g_hInst;
HWND g_hMain;

static int g_pass, g_fail;

static void check(const char *name, int rc, const char *extra)
{
	if (rc == 0) {
		g_pass++;
		printf("[PASS] %s%s\n", name, extra ? extra : "");
	} else {
		g_fail++;
		printf("[FAIL] %s: rc=%d (%ls) abort=0x%08X\n", name, rc,
		       Sdo_StrError(rc), Sdo_LastAbortCode());
	}
}

static void wait_hb(int seconds)
{
	for (int i = 0; i < seconds * 10; i++) {
		ComIoSnapshot s;

		ComMaster_GetSnapshot(&s);
		if (s.hb_online) {
			printf("心跳在线: NMT=0x%02X 周期=%lums AI=%d/%d/%d/%d DI=0x%04X DO=0x%04X\n",
			       s.nmt_state, s.hb_period_ms,
			       (int16_t)s.ai[0], (int16_t)s.ai[1],
			       (int16_t)s.ai[2], (int16_t)s.ai[3], s.di, s.do_state);
			return;
		}
		Sleep(100);
	}
	printf("[FAIL] %d 秒内无心跳\n", seconds);
	g_fail++;
}

static void read_str(const char *name, uint16_t idx)
{
	char buf[128];
	int rc = Sdo_ReadString(idx, 0, buf, sizeof(buf));

	check(name, rc, rc == 0 ? buf : "");
}

int main(int argc, char **argv)
{
	uint8_t node = 10;
	const char *upgrade_img = NULL;
	uint32_t chans[16];

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--upgrade") && i + 1 < argc) {
			upgrade_img = argv[++i];
		} else if (!strcmp(argv[i], "--checkimg") && i + 1 < argc) {
			/* 只做镜像头校验, 不碰 CAN */
			wchar_t wpath[MAX_PATH];
			uint8_t *img = NULL;
			uint32_t len = 0;
			char err[128];

			MultiByteToWideChar(CP_UTF8, 0, argv[++i], -1, wpath, MAX_PATH);
			if (FwImage_Load(wpath, &img, &len, err, sizeof(err))) {
				printf("[PASS] 镜像有效: %u 字节\n", len);
				free(img);
				return 0;
			}
			printf("[FAIL] 镜像无效: %s\n", err);
			return 1;
		} else {
			node = (uint8_t)strtoul(argv[i], NULL, 0);
		}
	}

	int n = ComMaster_ScanChannels(chans);
	if (n <= 0) {
		printf("[FAIL] 未找到 PCAN 通道 (rc=%d)\n", n);
		return 1;
	}
	printf("找到 %d 个 PCAN 通道, 使用通道 0x%08X, 节点 %u\n", n, chans[0], node);

	char err[128];
	if (!ComMaster_Connect(chans[0], 0x011C /*250k*/, node, err, sizeof(err))) {
		printf("[FAIL] 连接失败: %s\n", err);
		return 1;
	}
	printf("已连接, 等待心跳...\n");
	wait_hb(5);
	ComMaster_SendNmt(0x01); /* 进入 Operational, RPDO1/TPDO 才生效 */
	Sleep(300);

	/* ===== OD 读取 ===== */
	read_str("读 0x1008 设备名称", 0x1008);
	read_str("读 0x1009 硬件版本", 0x1009);
	read_str("读 0x100A 软件版本", 0x100A);

	uint16_t v16 = 0;
	check("读 0x1017 心跳时间", Sdo_ReadU16(0x1017, 0, &v16), NULL);
	printf("       0x1017 = %u ms\n", v16);

	uint32_t v32 = 0;
	for (uint8_t s = 1; s <= 4; s++) {
		char name[32];

		snprintf(name, sizeof(name), "读 0x1018:%u 身份", s);
		check(name, Sdo_ReadU32(0x1018, s, &v32), NULL);
	}

	for (uint8_t sub = 1; sub <= 4; sub++) {
		char name[32];

		snprintf(name, sizeof(name), "读 0x2000:%u AI%u", sub, sub);
		check(name, Sdo_ReadU16(0x2000, sub, &v16), NULL);
	}
	check("读 0x2001 DI", Sdo_ReadU16(0x2001, 0, &v16), NULL);
	check("读 0x2002 DO", Sdo_ReadU16(0x2002, 0, &v16), NULL);
	check("读 0x1F51 固件状态", Sdo_ReadU32(0x1F51, 0, &v32), NULL);
	printf("       0x1F51 = %u\n", v32);

	/* ===== DO 翻转 (RPDO1 + TPDO2 回读) ===== */
	{
		ComIoSnapshot s;

		ComMaster_GetSnapshot(&s);
		printf("DO 测试前: NMT=0x%02X TPDO回显DO=0x%04X\n", s.nmt_state, s.do_state);
	}
	printf("DO 测试: 置 0x0005...\n");
	ComMaster_SendRpdo1(0x0005);
	Sleep(700);
	{
		ComIoSnapshot s;

		ComMaster_GetSnapshot(&s);
		printf("写后 700ms: NMT=0x%02X TPDO回显DO=0x%04X\n", s.nmt_state, s.do_state);
	}
	check("写 DO 后读 0x2002", Sdo_ReadU16(0x2002, 0, &v16), NULL);
	printf("       0x2002 = 0x%04X %s\n", v16, v16 == 0x0005 ? "(OK)" : "(期望 0x0005)");
	ComMaster_SendRpdo1(0x0000);
	Sleep(300);

	if (upgrade_img) {
		/* ===== 固件升级全流程 ===== */
		FILE *f = fopen(upgrade_img, "rb");

		if (!f) {
			printf("[FAIL] 打不开镜像 %s\n", upgrade_img);
			return 1;
		}
		fseek(f, 0, SEEK_END);
		long len = ftell(f);
		fseek(f, 0, SEEK_SET);
		uint8_t *img = malloc(len);
		if (fread(img, 1, len, f) != (size_t)len) {
			printf("[FAIL] 读镜像失败\n");
			fclose(f);
			return 1;
		}
		fclose(f);
		printf("镜像 %s: %ld 字节, 开始升级...\n", upgrade_img, len);

		char old_ver[64] = "", new_ver[64] = "";

		Sdo_ReadString(0x100A, 0, old_ver, sizeof(old_ver));
		printf("当前版本: %s\n", old_ver);

		if (Sdo_WriteU32(0x1F51, 0, 0) != 0) {
			printf("[FAIL] 0x1F51=0: abort 0x%08X\n", Sdo_LastAbortCode());
			return 1;
		}
		LONG cancel = 0;
		int rc = Sdo_BlockDownload(0x1F50, 0, img, (uint32_t)len, NULL, NULL, &cancel);
		if (rc != 0) {
			printf("[FAIL] 块下载: rc=%d (%ls) abort 0x%08X\n", rc,
			       Sdo_StrError(rc), Sdo_LastAbortCode());
			return 1;
		}
		printf("块下载完成, 确认升级...\n");
		if (Sdo_WriteU32(0x1F51, 0, 1) != 0) {
			printf("[FAIL] 确认: abort 0x%08X\n", Sdo_LastAbortCode());
			return 1;
		}

		bool saw_off = false;
		for (int i = 0; i < 300; i++) {
			ComIoSnapshot s;

			ComMaster_GetSnapshot(&s);
			if (!s.hb_online) {
				saw_off = true;
			} else if (saw_off) {
				break;
			}
			Sleep(200);
		}
		printf("设备 %s\n", saw_off ? "已离线并重新上线" : "未见离线");
		Sleep(1500);
		if (Sdo_ReadString(0x100A, 0, new_ver, sizeof(new_ver)) == 0) {
			printf("新版本: %s -> %s\n", old_ver, new_ver);
		}
		free(img);
	}

	ComMaster_Disconnect();
	printf("==== 结果: %d 通过, %d 失败 ====\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
