#ifndef SDO_CLIENT_H
#define SDO_CLIENT_H

#include <windows.h>
#include <stdint.h>
#include <stddef.h>

/* CANopen SDO 客户端 (expedited / segmented / 块下载).
 *
 * 返回码: 0=成功 -1=通信超时 -2=设备 abort -3=参数 -4=协议序列错 -5=用户取消
 * 设备 abort 时可用 Sdo_LastAbortCode() 取设备回的 abort code,
 * Sdo_StrError() 取中文文案.
 *
 * 块下载序列对齐 python-canopen 2.4.1 BlockDownloadStream 已对本设备
 * 验证通过的实现 (init 0xC6 CRC+size -> 数据帧 seq|0x80 -> 块尾 0xA2 ->
 * 结束 0xC1 + CRC16 -> 0xA1).
 */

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

#endif /* SDO_CLIENT_H */
