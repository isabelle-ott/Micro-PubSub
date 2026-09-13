#include "soc_mps_ota.h"

#include "soc_mps_pubsub.h"

#include <stdio.h>
#include <string.h>

#define SOC_MPS_OTA_MIN_CHUNK_SIZE (1U)
#define SOC_MPS_OTA_MAX_CHUNK_SIZE (48U)
#define SOC_MPS_OTA_CRC32_INIT     (0xFFFFFFFFUL)
#define SOC_MPS_OTA_CRC32_POLY     (0xEDB88320UL)

static uint8_t s_initialized;
static SocMpsOtaState_t s_state;
static SocMpsOtaStats_t s_stats;
static const uint8_t *s_image;
static uint32_t s_image_size;
static uint32_t s_image_version;
static uint32_t s_image_crc32;
static uint32_t s_next_offset;
static uint32_t s_inflight_offset;
static uint16_t s_chunk_size;
static uint16_t s_inflight_len;

static SocMpsOtaResult_t ota_publish_start(void);
static SocMpsOtaResult_t ota_publish_chunk(uint32_t offset);
static SocMpsOtaResult_t ota_publish_finish(void);
static SocMpsOtaResult_t ota_publish_abort(uint16_t reason);
static void ota_status_callback(const char *topic,
                                const void *data,
                                size_t len,
                                void *user);
static void ota_fail(void);

uint32_t soc_mps_ota_crc32(const uint8_t *data, uint32_t len)
{
  uint32_t crc = SOC_MPS_OTA_CRC32_INIT;
  uint32_t i;
  uint8_t bit;

  if ((data == NULL) && (len != 0U)) {
    return 0U;
  }

  for (i = 0U; i < len; i++) {
    crc ^= data[i];
    for (bit = 0U; bit < 8U; bit++) {
      if ((crc & 1UL) != 0UL) {
        crc = (crc >> 1) ^ SOC_MPS_OTA_CRC32_POLY;
      } else {
        crc >>= 1;
      }
    }
  }

  return ~crc;
}

SocMpsOtaResult_t soc_mps_ota_init(void)
{
  (void)memset(&s_stats, 0, sizeof(s_stats));
  s_image = NULL;
  s_image_size = 0U;
  s_image_version = 0U;
  s_image_crc32 = 0U;
  s_next_offset = 0U;
  s_inflight_offset = 0U;
  s_chunk_size = SOC_MPS_OTA_DEFAULT_CHUNK_SIZE;
  s_inflight_len = 0U;
  s_state = SOC_MPS_OTA_STATE_IDLE;

  if (soc_subscribe("/sys/ota/status",
                    ota_status_callback,
                    NULL) != SOC_MPS_PUBSUB_OK) {
    s_initialized = 0U;
    return SOC_MPS_OTA_ERR_PUBLISH;
  }

  s_initialized = 1U;
  return SOC_MPS_OTA_OK;
}

SocMpsOtaResult_t soc_mps_ota_start(const uint8_t *image,
                                    uint32_t image_size,
                                    uint16_t chunk_size,
                                    uint32_t image_version)
{
  if ((s_initialized == 0U) || (image == NULL) || (image_size == 0U) ||
      (chunk_size < SOC_MPS_OTA_MIN_CHUNK_SIZE) ||
      (chunk_size > SOC_MPS_OTA_MAX_CHUNK_SIZE)) {
    return SOC_MPS_OTA_ERR_BAD_ARG;
  }

  if ((s_state != SOC_MPS_OTA_STATE_IDLE) &&
      (s_state != SOC_MPS_OTA_STATE_DONE) &&
      (s_state != SOC_MPS_OTA_STATE_FAILED)) {
    return SOC_MPS_OTA_ERR_BUSY;
  }

  (void)memset(&s_stats, 0, sizeof(s_stats));
  s_image = image;
  s_image_size = image_size;
  s_image_version = image_version;
  s_image_crc32 = soc_mps_ota_crc32(image, image_size);
  s_next_offset = 0U;
  s_inflight_offset = 0U;
  s_inflight_len = 0U;
  s_chunk_size = chunk_size;
  s_state = SOC_MPS_OTA_STATE_SEND_START;

  return ota_publish_start();
}

SocMpsOtaResult_t soc_mps_ota_abort(uint16_t reason)
{
  if (s_initialized == 0U) {
    return SOC_MPS_OTA_ERR_BAD_ARG;
  }

  s_stats.ota_abort_count++;
  s_state = SOC_MPS_OTA_STATE_FAILED;
  return ota_publish_abort(reason);
}

SocMpsOtaState_t soc_mps_ota_state(void)
{
  return s_state;
}

const SocMpsOtaStats_t *soc_mps_ota_stats(void)
{
  return &s_stats;
}

SocMpsOtaResult_t soc_mps_ota_load_file(const char *path,
                                        uint8_t *buffer,
                                        uint32_t buffer_capacity,
                                        uint32_t *image_size,
                                        uint32_t *crc32)
{
  FILE *file;
  size_t bytes_read;
  int extra;

  if ((path == NULL) || (buffer == NULL) || (image_size == NULL) ||
      (crc32 == NULL) || (buffer_capacity == 0U)) {
    return SOC_MPS_OTA_ERR_BAD_ARG;
  }

  file = fopen(path, "rb");
  if (file == NULL) {
    return SOC_MPS_OTA_ERR_FILE;
  }

  bytes_read = fread(buffer, 1U, buffer_capacity, file);
  extra = fgetc(file);
  if (ferror(file) != 0) {
    (void)fclose(file);
    return SOC_MPS_OTA_ERR_FILE;
  }
  if (extra != EOF) {
    (void)fclose(file);
    return SOC_MPS_OTA_ERR_TOO_LARGE;
  }
  if (fclose(file) != 0) {
    return SOC_MPS_OTA_ERR_FILE;
  }

  *image_size = (uint32_t)bytes_read;
  *crc32 = soc_mps_ota_crc32(buffer, *image_size);
  return SOC_MPS_OTA_OK;
}

static SocMpsOtaResult_t ota_publish_start(void)
{
  MPS_OtaStartPayload_t payload;

  (void)memset(&payload, 0, sizeof(payload));
  payload.cmd = MPS_OTA_CMD_BEGIN;
  payload.chunk_size = s_chunk_size;
  payload.image_size = s_image_size;
  payload.image_crc32 = s_image_crc32;
  payload.image_version = s_image_version;

  if (soc_publish("/sys/ota/ctrl",
                  &payload,
                  sizeof(payload)) != SOC_MPS_PUBSUB_OK) {
    ota_fail();
    return SOC_MPS_OTA_ERR_PUBLISH;
  }

  s_state = SOC_MPS_OTA_STATE_WAIT_START_STATUS;
  return SOC_MPS_OTA_OK;
}

static SocMpsOtaResult_t ota_publish_chunk(uint32_t offset)
{
  uint8_t payload[sizeof(MPS_OtaChunkHeader_t) + SOC_MPS_OTA_MAX_CHUNK_SIZE];
  MPS_OtaChunkHeader_t *header = (MPS_OtaChunkHeader_t *)payload;
  uint8_t *chunk_data = &payload[sizeof(MPS_OtaChunkHeader_t)];
  uint32_t remaining;
  uint16_t len;

  if ((s_image == NULL) || (offset >= s_image_size)) {
    ota_fail();
    return SOC_MPS_OTA_ERR_BAD_ARG;
  }

  remaining = s_image_size - offset;
  len = (remaining > s_chunk_size) ? s_chunk_size : (uint16_t)remaining;

  (void)memset(payload, 0, sizeof(payload));
  header->offset = offset;
  header->chunk_len = len;
  header->chunk_crc16 = MPS_Crc16Ccitt(&s_image[offset], len);
  (void)memcpy(chunk_data, &s_image[offset], len);

  if (soc_publish("/sys/ota/chunk",
                  payload,
                  sizeof(MPS_OtaChunkHeader_t) + len) != SOC_MPS_PUBSUB_OK) {
    ota_fail();
    return SOC_MPS_OTA_ERR_PUBLISH;
  }

  s_inflight_offset = offset;
  s_inflight_len = len;
  s_stats.ota_chunks_sent++;
  s_stats.ota_bytes_sent += len;
  s_state = SOC_MPS_OTA_STATE_WAIT_CHUNK_STATUS;
  return SOC_MPS_OTA_OK;
}

static SocMpsOtaResult_t ota_publish_finish(void)
{
  MPS_OtaFinishPayload_t payload;

  (void)memset(&payload, 0, sizeof(payload));
  payload.cmd = MPS_OTA_CMD_END;
  payload.total_crc32 = s_image_crc32;

  if (soc_publish("/sys/ota/ctrl",
                  &payload,
                  sizeof(payload)) != SOC_MPS_PUBSUB_OK) {
    ota_fail();
    return SOC_MPS_OTA_ERR_PUBLISH;
  }

  s_state = SOC_MPS_OTA_STATE_WAIT_FINAL_STATUS;
  return SOC_MPS_OTA_OK;
}

static SocMpsOtaResult_t ota_publish_abort(uint16_t reason)
{
  MPS_OtaCtrlPayload_t payload;

  (void)memset(&payload, 0, sizeof(payload));
  payload.cmd = MPS_OTA_CMD_ABORT;
  payload.reason = reason;

  return (soc_publish("/sys/ota/ctrl", &payload, sizeof(payload)) ==
          SOC_MPS_PUBSUB_OK)
             ? SOC_MPS_OTA_OK
             : SOC_MPS_OTA_ERR_PUBLISH;
}

static void ota_status_callback(const char *topic,
                                const void *data,
                                size_t len,
                                void *user)
{
  const MPS_OtaStatusPayload_t *status;
  uint32_t expected_offset;

  (void)topic;
  (void)user;

  if ((data == NULL) || (len < sizeof(MPS_OtaStatusPayload_t))) {
    ota_fail();
    return;
  }

  status = (const MPS_OtaStatusPayload_t *)data;

  if (s_state == SOC_MPS_OTA_STATE_WAIT_START_STATUS) {
    if ((status->status == MPS_ACK_STATUS_OK) && (status->offset == 0U)) {
      s_state = SOC_MPS_OTA_STATE_SEND_CHUNK;
      (void)ota_publish_chunk(0U);
      return;
    }
    s_stats.ota_offset_mismatch++;
    ota_fail();
    return;
  }

  if (s_state == SOC_MPS_OTA_STATE_WAIT_CHUNK_STATUS) {
    expected_offset = s_inflight_offset + s_inflight_len;
    if (status->status == MPS_ACK_STATUS_CRC_ERROR) {
      s_stats.ota_crc_failures++;
      s_stats.ota_chunk_retries++;
      (void)ota_publish_chunk(s_inflight_offset);
      return;
    }
    if ((status->status != MPS_ACK_STATUS_OK) ||
        (status->offset != expected_offset)) {
      s_stats.ota_offset_mismatch++;
      ota_fail();
      return;
    }

    s_stats.ota_chunks_acked++;
    s_next_offset = expected_offset;
    if (s_next_offset < s_image_size) {
      s_state = SOC_MPS_OTA_STATE_SEND_CHUNK;
      (void)ota_publish_chunk(s_next_offset);
      return;
    }

    s_state = SOC_MPS_OTA_STATE_SEND_FINISH;
    (void)ota_publish_finish();
    return;
  }

  if (s_state == SOC_MPS_OTA_STATE_WAIT_FINAL_STATUS) {
    if ((status->status == MPS_ACK_STATUS_OK) &&
        (status->offset == s_image_size)) {
      s_state = SOC_MPS_OTA_STATE_DONE;
      return;
    }
    s_stats.ota_offset_mismatch++;
    ota_fail();
  }
}

static void ota_fail(void)
{
  s_state = SOC_MPS_OTA_STATE_FAILED;
}
