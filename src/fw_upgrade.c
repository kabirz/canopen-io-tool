/* CiA 302-2 固件升级全流程 (worker 线程): 只经 PostMessage 与 UI 通信.
 * 流程: 0x1F51=0 复位状态机 -> 0x1F50 块下载 -> 0x1F51=1 确认 ->
 * 等设备离线/上线 (MCUboot 交换) -> 读 0x100A 版本校验.
 */
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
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
	vswprintf(buf, 512, fmt, ap);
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
	wchar_t wold[64], wnew[64];
	bool saw_offline = false;

	post_log(L"开始固件升级 (%u 字节)", (unsigned)job->len);

	/* 旧版本 (失败不阻断) */
	if (Sdo_ReadString(0x100A, 0, old_ver, sizeof(old_ver)) != 0) {
		post_log(L"警告: 读取当前版本失败");
	}

	/* 1. 复位下载状态机 (设备预擦 slot1 trailer, 应答约 100ms) */
	int rc = Sdo_WriteU32(0x1F51, 0, 0);
	if (rc != 0) {
		post_log(L"0x1F51=0 失败: %s (abort 0x%08X)",
			 Sdo_StrError(rc), (unsigned)Sdo_LastAbortCode());
		goto done;
	}

	/* 2. 块下载 */
	rc = Sdo_BlockDownload(0x1F50, 0, job->image, job->len,
			       block_progress, NULL, &job->cancel);
	if (rc != 0) {
		post_log(L"固件下载失败: %s (abort 0x%08X)",
			 Sdo_StrError(rc), (unsigned)Sdo_LastAbortCode());
		goto done;
	}

	/* 3. 确认 -> 设备 500ms 后重启, MCUboot SWAP_SCRATCH 交换 10-30s */
	rc = Sdo_WriteU32(0x1F51, 0, 1);
	if (rc != 0) {
		post_log(L"确认失败: %s (abort 0x%08X)",
			 Sdo_StrError(rc), (unsigned)Sdo_LastAbortCode());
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

	/* 5. 版本校验: 上线后读 0x100A, 版本变化才算成功 */
	Sleep(1000);
	if (Sdo_ReadString(0x100A, 0, new_ver, sizeof(new_ver)) == 0) {
		if (strcmp(old_ver, new_ver) != 0 ||
		    (old_ver[0] == '\0' && saw_offline)) {
			/* 版本变化, 或旧版本未知但设备确实离线重启过 -> 成功 */
			MultiByteToWideChar(CP_UTF8, 0, old_ver, -1, wold, 64);
			MultiByteToWideChar(CP_UTF8, 0, new_ver, -1, wnew, 64);
			post_log(L"升级成功: %s → %s", wold, wnew);
			post_progress(100, STAGE_VERIFY);
			goto done_ok;
		} else if (saw_offline) {
			MultiByteToWideChar(CP_UTF8, 0, new_ver, -1, wnew, 64);
			post_log(L"设备已重启, 版本未变化 (%s): 同版本重刷属正常; "
				 L"若刷的是新版本则可能被 MCUboot 回滚 (签名/密钥不符)",
				 wnew);
			post_progress(100, STAGE_VERIFY);
			goto done;   /* DONE 0 */
		} else {
			post_log(L"版本未变化且未见设备离线, 升级未生效");
			post_progress(100, STAGE_VERIFY);
			goto done;
		}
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
