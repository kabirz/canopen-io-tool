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
#define IDC_OD_READALL      2008  /* 一键读取全部预设对象 */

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
