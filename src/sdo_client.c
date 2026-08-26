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
	if ((resp[0] & 0xE0) != 0xA0 || resp[1] != req[1] || resp[2] != req[2] || resp[3] != req[3]) {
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
			if ((resp[0] & 0xE0) == 0x80) { /* 数据阶段收到 server abort */
				s_last_abort = (uint32_t)resp[4] | ((uint32_t)resp[5] << 8) |
					       ((uint32_t)resp[6] << 16) | ((uint32_t)resp[7] << 24);
				sdo_abort(0x05040000);
				return -2;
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
