#ifndef MPS_OTA_RECEIVER_H
#define MPS_OTA_RECEIVER_H

#include "mps_protocol.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef MPS_OTA_RECEIVER_STORAGE_SIZE
#define MPS_OTA_RECEIVER_STORAGE_SIZE 4096U
#endif

typedef enum {
  MPS_OTA_RECEIVER_OK = 0,
  MPS_OTA_RECEIVER_ERR_BAD_ARG = -1,
  MPS_OTA_RECEIVER_ERR_BAD_STATE = -2,
  MPS_OTA_RECEIVER_ERR_TOO_LARGE = -3,
  MPS_OTA_RECEIVER_ERR_CRC = -4,
  MPS_OTA_RECEIVER_ERR_OFFSET = -5
} MPS_OtaReceiverResult_t;

typedef enum {
  MPS_OTA_RECEIVER_STATE_IDLE = 0,
  MPS_OTA_RECEIVER_STATE_RECEIVING,
  MPS_OTA_RECEIVER_STATE_DONE,
  MPS_OTA_RECEIVER_STATE_ABORTED,
  MPS_OTA_RECEIVER_STATE_FAILED
} MPS_OtaReceiverState_t;

typedef struct {
  MPS_OtaReceiverState_t state;
  uint32_t expected_size;
  uint32_t next_offset;
  uint32_t expected_crc32;
  uint32_t computed_crc32;
  uint16_t chunk_size;
  uint16_t status;
  uint16_t error;
} MPS_OtaReceiverStatus_t;

void MPS_OtaReceiver_Init(void);
MPS_OtaReceiverResult_t MPS_OtaReceiver_OnCtrl(const void *payload,
                                               size_t len);
MPS_OtaReceiverResult_t MPS_OtaReceiver_OnChunk(const void *payload,
                                                size_t len);
MPS_OtaReceiverStatus_t MPS_OtaReceiver_GetStatus(void);
const uint8_t *MPS_OtaReceiver_GetStorage(void);
uint32_t MPS_OtaReceiver_Crc32(const uint8_t *data, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif /* MPS_OTA_RECEIVER_H */
