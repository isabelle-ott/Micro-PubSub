#ifndef SOC_MPS_OTA_H
#define SOC_MPS_OTA_H

#include "mps_protocol.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef SOC_MPS_OTA_DEFAULT_CHUNK_SIZE
#define SOC_MPS_OTA_DEFAULT_CHUNK_SIZE 32U
#endif

typedef enum {
  SOC_MPS_OTA_OK = 0,
  SOC_MPS_OTA_ERR_BAD_ARG = -1,
  SOC_MPS_OTA_ERR_BUSY = -2,
  SOC_MPS_OTA_ERR_PUBLISH = -3,
  SOC_MPS_OTA_ERR_STATUS = -4,
  SOC_MPS_OTA_ERR_FILE = -5,
  SOC_MPS_OTA_ERR_TOO_LARGE = -6
} SocMpsOtaResult_t;

typedef enum {
  SOC_MPS_OTA_STATE_IDLE = 0,
  SOC_MPS_OTA_STATE_SEND_START,
  SOC_MPS_OTA_STATE_WAIT_START_STATUS,
  SOC_MPS_OTA_STATE_SEND_CHUNK,
  SOC_MPS_OTA_STATE_WAIT_CHUNK_STATUS,
  SOC_MPS_OTA_STATE_SEND_FINISH,
  SOC_MPS_OTA_STATE_WAIT_FINAL_STATUS,
  SOC_MPS_OTA_STATE_DONE,
  SOC_MPS_OTA_STATE_FAILED
} SocMpsOtaState_t;

typedef struct {
  uint32_t ota_bytes_sent;
  uint32_t ota_chunks_sent;
  uint32_t ota_chunks_acked;
  uint32_t ota_chunk_retries;
  uint32_t ota_crc_failures;
  uint32_t ota_offset_mismatch;
  uint32_t ota_resume_count;
  uint32_t ota_abort_count;
} SocMpsOtaStats_t;

SocMpsOtaResult_t soc_mps_ota_init(void);
SocMpsOtaResult_t soc_mps_ota_start(const uint8_t *image,
                                    uint32_t image_size,
                                    uint16_t chunk_size,
                                    uint32_t image_version);
SocMpsOtaResult_t soc_mps_ota_abort(uint16_t reason);
SocMpsOtaState_t soc_mps_ota_state(void);
const SocMpsOtaStats_t *soc_mps_ota_stats(void);
uint32_t soc_mps_ota_crc32(const uint8_t *data, uint32_t len);
SocMpsOtaResult_t soc_mps_ota_load_file(const char *path,
                                        uint8_t *buffer,
                                        uint32_t buffer_capacity,
                                        uint32_t *image_size,
                                        uint32_t *crc32);

#ifdef __cplusplus
}
#endif

#endif /* SOC_MPS_OTA_H */
