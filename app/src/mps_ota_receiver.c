#include "mps_ota_receiver.h"

#if defined(MPS_OTA_ENABLE_BOOT_FLAG_COMMIT) &&                              \
    (MPS_OTA_ENABLE_BOOT_FLAG_COMMIT != 0U)
#include "mps_boot_flag_storage.h"
#endif
#if !defined(TEST) && defined(MPS_OTA_ENABLE_STM32_FLASH_STORAGE) &&          \
    (MPS_OTA_ENABLE_STM32_FLASH_STORAGE != 0U)
#include "mps_ota_flash_storage.h"
#endif
#include "mps_ota_storage.h"

#include <string.h>

#define MPS_OTA_RECEIVER_CRC32_INIT (0xFFFFFFFFUL)
#define MPS_OTA_RECEIVER_CRC32_POLY (0xEDB88320UL)

#ifndef MPS_OTA_TARGET_APP_BASE_ADDR
#define MPS_OTA_TARGET_APP_BASE_ADDR (0x08080000UL)
#endif

#ifndef MPS_OTA_TARGET_APP_MAX_ADDR
#define MPS_OTA_TARGET_APP_MAX_ADDR (0x080E0000UL)
#endif

#ifndef MPS_OTA_SRAM_BASE_ADDR
#define MPS_OTA_SRAM_BASE_ADDR (0x20000000UL)
#endif

#ifndef MPS_OTA_SRAM_END_ADDR
#define MPS_OTA_SRAM_END_ADDR (0x20020000UL)
#endif

static MPS_OtaReceiverStatus_t s_status;

static void set_status(uint16_t ack_status, uint16_t error)
{
  s_status.status = ack_status;
  s_status.error = error;
}

#if defined(MPS_OTA_ENABLE_BOOT_FLAG_COMMIT) &&                              \
    (MPS_OTA_ENABLE_BOOT_FLAG_COMMIT != 0U)
static uint32_t read_le32(const uint8_t *data)
{
  return ((uint32_t)data[0]) |
         ((uint32_t)data[1] << 8U) |
         ((uint32_t)data[2] << 16U) |
         ((uint32_t)data[3] << 24U);
}

static uint8_t ota_target_image_is_valid(void)
{
  uint8_t vector[8U];
  uint32_t initial_sp;
  uint32_t reset_handler;
  uint32_t reset_addr;
  uint32_t image_end = MPS_OTA_TARGET_APP_BASE_ADDR + s_status.expected_size;

  if ((s_status.expected_size < sizeof(vector)) ||
      (s_status.expected_size >
       (MPS_OTA_TARGET_APP_MAX_ADDR - MPS_OTA_TARGET_APP_BASE_ADDR))) {
    return 0U;
  }
  if (MPS_OtaStorage_Read(0U, vector, sizeof(vector)) !=
      MPS_OTA_STORAGE_OK) {
    return 0U;
  }

  initial_sp = read_le32(vector);
  reset_handler = read_le32(&vector[4]);
  reset_addr = reset_handler & ~0x1UL;

  if (((initial_sp & 0x3UL) != 0UL) ||
      (initial_sp < MPS_OTA_SRAM_BASE_ADDR) ||
      (initial_sp > MPS_OTA_SRAM_END_ADDR)) {
    return 0U;
  }
  if (((reset_handler & 0x1UL) == 0UL) ||
      (reset_addr < MPS_OTA_TARGET_APP_BASE_ADDR) ||
      (reset_addr >= MPS_OTA_TARGET_APP_MAX_ADDR) ||
      (reset_addr >= image_end)) {
    return 0U;
  }

  return 1U;
}

static MPS_OtaReceiverResult_t commit_boot_flag_to_app_b(void)
{
  MPS_BootFlagStorageResult_t result;

  if (ota_target_image_is_valid() == 0U) {
    s_status.state = MPS_OTA_RECEIVER_STATE_FAILED;
    set_status(MPS_ACK_STATUS_FLASH_ERROR, MPS_ACK_ERROR_FLASH_VERIFY);
    return MPS_OTA_RECEIVER_ERR_CRC;
  }

  result = MPS_BootFlagStorage_WriteActiveSlot(MPS_BOOT_SLOT_B);
  if (result == MPS_BOOT_FLAG_STORAGE_OK) {
    return MPS_OTA_RECEIVER_OK;
  }

  s_status.state = MPS_OTA_RECEIVER_STATE_FAILED;
  if ((result == MPS_BOOT_FLAG_STORAGE_ERR_VERIFY) ||
      (result == MPS_BOOT_FLAG_STORAGE_ERR_READ)) {
    set_status(MPS_ACK_STATUS_FLASH_ERROR, MPS_ACK_ERROR_FLASH_VERIFY);
  } else {
    set_status(MPS_ACK_STATUS_FLASH_ERROR, MPS_ACK_ERROR_FLASH_WRITE);
  }

  return MPS_OTA_RECEIVER_ERR_BAD_STATE;
}
#endif

uint32_t MPS_OtaReceiver_Crc32(const uint8_t *data, uint32_t len)
{
  uint32_t crc = MPS_OTA_RECEIVER_CRC32_INIT;
  uint32_t i;
  uint8_t bit;

  if ((data == NULL) && (len != 0U)) {
    return 0U;
  }

  for (i = 0U; i < len; i++) {
    crc ^= data[i];
    for (bit = 0U; bit < 8U; bit++) {
      if ((crc & 1UL) != 0UL) {
        crc = (crc >> 1) ^ MPS_OTA_RECEIVER_CRC32_POLY;
      } else {
        crc >>= 1;
      }
    }
  }

  return ~crc;
}

void MPS_OtaReceiver_Init(void)
{
  MPS_OtaStorage_ResetBackend();
#if !defined(TEST) && defined(MPS_OTA_ENABLE_STM32_FLASH_STORAGE) &&          \
    (MPS_OTA_ENABLE_STM32_FLASH_STORAGE != 0U)
  (void)MPS_OtaFlashStorage_SelectBackend();
#endif
  (void)memset(&s_status, 0, sizeof(s_status));
  s_status.state = MPS_OTA_RECEIVER_STATE_IDLE;
  set_status(MPS_ACK_STATUS_OK, MPS_ACK_ERROR_NONE);
}

MPS_OtaReceiverResult_t MPS_OtaReceiver_OnCtrl(const void *payload,
                                               size_t len)
{
  const uint8_t *cmd;

  if ((payload == NULL) || (len == 0U)) {
    set_status(MPS_ACK_STATUS_BAD_LENGTH, MPS_ACK_ERROR_BAD_PAYLOAD_LEN);
    return MPS_OTA_RECEIVER_ERR_BAD_ARG;
  }

  cmd = (const uint8_t *)payload;
  if (*cmd == MPS_OTA_CMD_BEGIN) {
    const MPS_OtaStartPayload_t *start;

    if (len < sizeof(MPS_OtaStartPayload_t)) {
      set_status(MPS_ACK_STATUS_BAD_LENGTH, MPS_ACK_ERROR_BAD_PAYLOAD_LEN);
      return MPS_OTA_RECEIVER_ERR_BAD_ARG;
    }

    start = (const MPS_OtaStartPayload_t *)payload;
    if ((start->image_size == 0U) ||
        (start->image_size > MPS_OtaStorage_GetCapacity()) ||
        (start->chunk_size == 0U) ||
        (start->chunk_size > MPS_Frame_GetOtaChunkMaxDataLen())) {
      s_status.state = MPS_OTA_RECEIVER_STATE_FAILED;
      set_status(MPS_ACK_STATUS_BAD_LENGTH, MPS_ACK_ERROR_BAD_PAYLOAD_LEN);
      return MPS_OTA_RECEIVER_ERR_TOO_LARGE;
    }
    if (MPS_OtaStorage_Prepare(start->image_size) != MPS_OTA_STORAGE_OK) {
      s_status.state = MPS_OTA_RECEIVER_STATE_FAILED;
      set_status(MPS_ACK_STATUS_FLASH_ERROR, MPS_ACK_ERROR_FLASH_WRITE);
      return MPS_OTA_RECEIVER_ERR_BAD_STATE;
    }

    s_status.state = MPS_OTA_RECEIVER_STATE_RECEIVING;
    s_status.expected_size = start->image_size;
    s_status.next_offset = 0U;
    s_status.expected_crc32 = start->image_crc32;
    s_status.computed_crc32 = 0U;
    s_status.chunk_size = start->chunk_size;
    set_status(MPS_ACK_STATUS_OK, MPS_ACK_ERROR_NONE);
    return MPS_OTA_RECEIVER_OK;
  }

  if (*cmd == MPS_OTA_CMD_END) {
    const MPS_OtaFinishPayload_t *finish;

    if (len < sizeof(MPS_OtaFinishPayload_t)) {
      set_status(MPS_ACK_STATUS_BAD_LENGTH, MPS_ACK_ERROR_BAD_PAYLOAD_LEN);
      return MPS_OTA_RECEIVER_ERR_BAD_ARG;
    }
    if ((s_status.state != MPS_OTA_RECEIVER_STATE_RECEIVING) ||
        (s_status.next_offset != s_status.expected_size)) {
      set_status(MPS_ACK_STATUS_BUSY, MPS_ACK_ERROR_OTA_NOT_ACTIVE);
      return MPS_OTA_RECEIVER_ERR_BAD_STATE;
    }

    finish = (const MPS_OtaFinishPayload_t *)payload;
    if (MPS_OtaStorage_Crc32(0U,
                             s_status.expected_size,
                             &s_status.computed_crc32) != MPS_OTA_STORAGE_OK) {
      s_status.state = MPS_OTA_RECEIVER_STATE_FAILED;
      set_status(MPS_ACK_STATUS_FLASH_ERROR, MPS_ACK_ERROR_FLASH_VERIFY);
      return MPS_OTA_RECEIVER_ERR_CRC;
    }
    if ((finish->total_crc32 != s_status.expected_crc32) ||
        (s_status.computed_crc32 != s_status.expected_crc32)) {
      s_status.state = MPS_OTA_RECEIVER_STATE_FAILED;
      set_status(MPS_ACK_STATUS_CRC_ERROR, MPS_ACK_ERROR_FLASH_VERIFY);
      return MPS_OTA_RECEIVER_ERR_CRC;
    }

#if defined(MPS_OTA_ENABLE_BOOT_FLAG_COMMIT) &&                              \
    (MPS_OTA_ENABLE_BOOT_FLAG_COMMIT != 0U)
    if (commit_boot_flag_to_app_b() != MPS_OTA_RECEIVER_OK) {
      return MPS_OTA_RECEIVER_ERR_BAD_STATE;
    }
#endif
    s_status.state = MPS_OTA_RECEIVER_STATE_DONE;
    set_status(MPS_ACK_STATUS_OK, MPS_ACK_ERROR_NONE);
    return MPS_OTA_RECEIVER_OK;
  }

  if (*cmd == MPS_OTA_CMD_ABORT) {
    s_status.state = MPS_OTA_RECEIVER_STATE_ABORTED;
    set_status(MPS_ACK_STATUS_OK, MPS_ACK_ERROR_NONE);
    return MPS_OTA_RECEIVER_OK;
  }

  set_status(MPS_ACK_STATUS_BAD_TYPE, MPS_ACK_ERROR_BAD_SEQUENCE);
  return MPS_OTA_RECEIVER_ERR_BAD_ARG;
}

MPS_OtaReceiverResult_t MPS_OtaReceiver_OnChunk(const void *payload,
                                                size_t len)
{
  const MPS_OtaChunkHeader_t *header;
  const uint8_t *chunk_data;
  uint16_t expected_crc;

  if ((payload == NULL) || (len < sizeof(MPS_OtaChunkHeader_t))) {
    set_status(MPS_ACK_STATUS_BAD_LENGTH, MPS_ACK_ERROR_BAD_PAYLOAD_LEN);
    return MPS_OTA_RECEIVER_ERR_BAD_ARG;
  }
  if (s_status.state != MPS_OTA_RECEIVER_STATE_RECEIVING) {
    set_status(MPS_ACK_STATUS_BUSY, MPS_ACK_ERROR_OTA_NOT_ACTIVE);
    return MPS_OTA_RECEIVER_ERR_BAD_STATE;
  }

  header = (const MPS_OtaChunkHeader_t *)payload;
  chunk_data = &((const uint8_t *)payload)[sizeof(MPS_OtaChunkHeader_t)];

  if ((header->chunk_len == 0U) ||
      (header->chunk_len > s_status.chunk_size) ||
      (len != (sizeof(MPS_OtaChunkHeader_t) + header->chunk_len)) ||
      ((header->offset + header->chunk_len) > s_status.expected_size)) {
    set_status(MPS_ACK_STATUS_BAD_LENGTH, MPS_ACK_ERROR_BAD_PAYLOAD_LEN);
    return MPS_OTA_RECEIVER_ERR_BAD_ARG;
  }

  if (header->offset != s_status.next_offset) {
    set_status(MPS_ACK_STATUS_BAD_LENGTH, MPS_ACK_ERROR_BAD_SEQUENCE);
    return MPS_OTA_RECEIVER_ERR_OFFSET;
  }

  expected_crc = MPS_Crc16Ccitt(chunk_data, header->chunk_len);
  if (header->chunk_crc16 != expected_crc) {
    set_status(MPS_ACK_STATUS_CRC_ERROR, MPS_ACK_ERROR_BAD_CRC);
    return MPS_OTA_RECEIVER_ERR_CRC;
  }

  if (MPS_OtaStorage_Write(header->offset,
                           chunk_data,
                           header->chunk_len) != MPS_OTA_STORAGE_OK) {
    set_status(MPS_ACK_STATUS_FLASH_ERROR, MPS_ACK_ERROR_FLASH_WRITE);
    return MPS_OTA_RECEIVER_ERR_BAD_STATE;
  }

  s_status.next_offset += header->chunk_len;
  set_status(MPS_ACK_STATUS_OK, MPS_ACK_ERROR_NONE);
  return MPS_OTA_RECEIVER_OK;
}

MPS_OtaReceiverStatus_t MPS_OtaReceiver_GetStatus(void)
{
  return s_status;
}

const uint8_t *MPS_OtaReceiver_GetStorage(void)
{
  return MPS_OtaStorage_DirectPtr();
}
