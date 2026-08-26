#ifndef FW_IMAGE_H
#define FW_IMAGE_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* 读取固件文件并逐项校验 MCUboot 镜像头 (magic / hdrlen / img_size / TLV info
 * magic), 用于在升级前拒绝非固件文件.
 *
 * 字段偏移与 io-edge-hub fw_image.c 同源 (真机验证):
 *   magic    LE32 @0   == 0x96F3B83D
 *   hdrlen   LE16 @8   (8..64)
 *   img_size LE32 @12  (0 < size <= 1MB)
 *   TLV info magic LE16 @ hdrlen+img_size == 0x6907
 *
 * 成功: *out 指向整文件堆缓冲 (调用方 free()), *len 为文件长度.
 * 失败: *out=NULL, 中文错误文案写入 err (UTF-8, 可为 NULL 忽略). */
bool FwImage_Load(const wchar_t *path, uint8_t **out, uint32_t *len,
		  char *err, size_t errsz);

#endif /* FW_IMAGE_H */
