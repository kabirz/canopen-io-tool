#ifndef CANOPEN_MASTER_H
#define CANOPEN_MASTER_H

#include <windows.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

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

#endif /* CANOPEN_MASTER_H */
