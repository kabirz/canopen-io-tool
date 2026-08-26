/* MCUboot 签名镜像加载与头校验.
 * 字段偏移逐行移植自 io-edge-hub src/fw_image.c (真机验证过的布局):
 *   magic    LE32 @0   == 0x96F3B83D
 *   hdrlen   LE16 @8
 *   img_size LE32 @12
 *   TLV info magic LE16 @ hdrlen+img_size == 0x6907
 */
#include "fw_image.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#define FW_IMG_MAGIC       0x96F3B83Du
#define FW_TLV_INFO_MAGIC  0x6907u
#define FW_IMG_MAX_SIZE    (1024u * 1024u)   /* img_size 上限 1MB */

static uint16_t rd16(const uint8_t *p)
{
	return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
	       ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void set_err(char *err, size_t errsz, const char *msg)
{
	if (err && errsz > 0) {
		snprintf(err, errsz, "%s", msg);
	}
}

/* 镜像头校验 (data 已整读入内存, len 为文件长度). 错误原因写入 err. */
static bool validate_header(const uint8_t *data, uint32_t len,
			     char *err, size_t errsz)
{
	if (len < 16) {   /* 头固定字段最低读到偏移 16 */
		set_err(err, errsz, "文件过短, 非 MCUboot 镜像");
		return false;
	}
	if (rd32(data) != FW_IMG_MAGIC) {
		set_err(err, errsz,
			"非 MCUboot 镜像 (magic 不符)。\n"
			"请选择 sysbuild 产物中的 zephyr.signed.bin\n"
			"(未签名的 zephyr.bin 不能用于升级)");
		return false;
	}

	uint16_t hdrlen = rd16(data + 8);
	/* 对齐参考仓真机验证版: 下限 32 + 4 字节对齐, 不设上限
	 * (Zephyr sysbuild 产物实测 hdrlen=512) */
	if (hdrlen < 32 || (hdrlen & 0x3)) {
		char msg[128];

		snprintf(msg, sizeof(msg),
			 "镜像头长度无效 (%u, 需 >=32 且 4 字节对齐)", hdrlen);
		set_err(err, errsz, msg);
		return false;
	}

	uint32_t img_size = rd32(data + 12);
	if (img_size == 0) {
		set_err(err, errsz, "镜像长度为 0");
		return false;
	}
	if (img_size > FW_IMG_MAX_SIZE) {
		set_err(err, errsz, "镜像长度超过 1MB 上限");
		return false;
	}

	/* 文件须容纳 头 + 镜像 + TLV info (4B) */
	uint32_t tlv_off = (uint32_t)hdrlen + img_size;
	if ((uint64_t)len < (uint64_t)tlv_off + 4) {
		set_err(err, errsz, "文件长度不足 (头+镜像+TLV 区被截断)");
		return false;
	}
	if (rd16(data + tlv_off) != FW_TLV_INFO_MAGIC) {
		set_err(err, errsz,
			"镜像缺少 TLV 签名信息区。\n"
			"请选择 sysbuild 产物中的 zephyr.signed.bin\n"
			"(未签名的 zephyr.bin 不能用于升级)");
		return false;
	}
	return true;
}

bool FwImage_Load(const wchar_t *path, uint8_t **out, uint32_t *len,
		  char *err, size_t errsz)
{
	*out = NULL;
	*len = 0;
	if (err && errsz > 0) {
		err[0] = '\0';
	}

	HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
				OPEN_EXISTING, 0, NULL);
	if (hf == INVALID_HANDLE_VALUE) {
		set_err(err, errsz, "无法打开文件");
		return false;
	}

	DWORD size = GetFileSize(hf, NULL);
	if (size == INVALID_FILE_SIZE || size == 0) {
		CloseHandle(hf);
		set_err(err, errsz, "文件为空或读取大小失败");
		return false;
	}

	uint8_t *buf = (uint8_t *)malloc(size);
	if (!buf) {
		CloseHandle(hf);
		set_err(err, errsz, "内存不足");
		return false;
	}

	DWORD rd = 0;
	BOOL ok = ReadFile(hf, buf, size, &rd, NULL);
	CloseHandle(hf);
	if (!ok || rd != size) {
		free(buf);
		set_err(err, errsz, "读取文件不完整");
		return false;
	}

	if (!validate_header(buf, size, err, errsz)) {
		free(buf);
		return false;
	}

	*out = buf;
	*len = size;
	return true;
}
