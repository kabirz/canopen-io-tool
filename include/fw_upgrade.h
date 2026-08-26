#ifndef FW_UPGRADE_H
#define FW_UPGRADE_H

#include <windows.h>
#include <stdint.h>

/* CiA 302-2 固件升级任务 (upgrade_tab 静态持有, 镜像由 FwImage_Load 提供) */
typedef struct {
	uint8_t *image;           /* MCUboot 镜像 (FwImage_Load 结果) */
	uint32_t len;
	volatile LONG cancel;     /* UI 置 1 中止 */
} FwUpgradeJob;

/* 升级 worker 入口 (CreateThread 用, 全程只经 PostMessage 与 UI 通信) */
void FwUpgrade_RunThread(FwUpgradeJob *job);

#endif /* FW_UPGRADE_H */
