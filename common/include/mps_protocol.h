#ifndef __MPS_PROTOCOL_H__
#define __MPS_PROTOCOL_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MPS_OTA_CHUNK_DATA_SIZE                                                \
  (MPS_FRAME_PAYLOAD_SIZE - (uint16_t)sizeof(MPS_OtaChunkHeader_t))

#define MPS_MAGIC_WORD                 (0x4D50U)
#define MPS_PROTOCOL_VERSION           (0x01U)
#define MPS_FRAME_PAYLOAD_SIZE         (256U)
#define MPS_FRAME_FIXED_HEADER_SIZE    (8U)
#define MPS_FRAME_CRC_SIZE             (2U)
#define MPS_FRAME_MAX_WIRE_SIZE        (268U)
#define MPS_FRAME_WIRE_SIZE            MPS_FRAME_MAX_WIRE_SIZE

#define MPS_LINK_HEADER_MAGIC          MPS_MAGIC_WORD
#define MPS_LINK_HEADER_WIRE_SIZE      (16U)
#define MPS_LINK_SEQ_INITIAL           (1U)

#define MPS_LINK_FLAG_HAS_TX           (0x01U)
#define MPS_LINK_FLAG_RETRY            (0x02U)
#define MPS_LINK_FLAG_MORE             (0x04U)
#define MPS_LINK_FLAG_ERROR            (0x08U)
#define MPS_LINK_FLAG_SESSION_RESET    (0x10U)
#define MPS_LINK_FLAGS_SUPPORTED       (0x1FU)

typedef enum {
  MPS_OTA_CMD_BEGIN = 0x01U,
  MPS_OTA_CMD_END = 0x02U,
  MPS_OTA_CMD_ABORT = 0x03U,  //用户取消
  MPS_OTA_CMD_QUERY = 0x04U,  //查询OTA状态
  MPS_OTA_CMD_COMMIT = 0x05U,  //确定使用新固件
  MPS_OTA_CMD_RESUME = 0x06U  //发送方可以请求从某个 offset 继续传。接收方通过 ACK 返回
} MPS_OtaCmd_t;

typedef enum {
  MPS_ACK_STATUS_OK = 0x00U,
  MPS_ACK_STATUS_CRC_ERROR = 0x01U,
  MPS_ACK_STATUS_BAD_LENGTH = 0x02U,
  MPS_ACK_STATUS_BAD_TYPE = 0x03U,
  MPS_ACK_STATUS_BUSY = 0x04U,
  MPS_ACK_STATUS_FLASH_ERROR = 0x05U,
  MPS_ACK_STATUS_UNSUPPORTED = 0x06U
} MPS_AckStatus_t;

typedef enum {
  MPS_ACK_ERROR_NONE = 0x0000U,
  MPS_ACK_ERROR_BAD_MAGIC = 0x0001U,
  MPS_ACK_ERROR_BAD_VERSION = 0x0002U,
  MPS_ACK_ERROR_BAD_CRC = 0x0003U,
  MPS_ACK_ERROR_BAD_PAYLOAD_LEN = 0x0004U,
  MPS_ACK_ERROR_BAD_SEQUENCE = 0x0005U,
  MPS_ACK_ERROR_FLASH_WRITE = 0x0006U,
  MPS_ACK_ERROR_FLASH_VERIFY = 0x0007U,
  MPS_ACK_ERROR_OTA_NOT_ACTIVE = 0x0008U
} MPS_AckError_t;

typedef struct __attribute__((packed)) {
  uint8_t cmd;          /* Maps to MPS_OtaCmd_t */
  uint8_t reserved0;    /* Reserved, transmit as 0 */
  uint16_t chunk_size;  /* Expected OTA data bytes per chunk */
  uint32_t image_size;  /* Total firmware image size in bytes */
  uint32_t image_crc32; /* CRC32 of the full firmware image */
  uint32_t image_version;
} MPS_OtaStartPayload_t;

typedef struct __attribute__((packed)) {
  uint8_t cmd;       /* Maps to MPS_OtaCmd_t */
  uint8_t reserved0; /* Reserved, transmit as 0 */
  uint16_t reason;   /* Optional reason or vendor-defined code */
} MPS_OtaCtrlPayload_t;

typedef struct __attribute__((packed)) {
  uint8_t cmd;
  uint8_t reserved0;
  uint16_t reserved1;
  uint32_t total_crc32;
} MPS_OtaFinishPayload_t;

typedef struct __attribute__((packed)) {
  uint32_t offset;    /* Firmware image byte offset for data[0] */
  uint16_t chunk_len; /* Valid firmware bytes after this header */
  uint16_t chunk_crc16; /* CRC16 over valid firmware bytes in this chunk */
} MPS_OtaChunkHeader_t;

typedef struct __attribute__((packed)) {
  uint32_t offset;
  uint16_t status;
  uint16_t error;
} MPS_OtaStatusPayload_t;

typedef struct __attribute__((packed)) {
  uint8_t ack_for_frame_type; /* Maps to MPS_FrameType_t */
  uint8_t status;             /* Maps to MPS_AckStatus_t */
  uint16_t topic_id;
  uint32_t next_expected_offset;
  uint16_t last_seq;
  uint16_t error_code; /* Maps to MPS_AckError_t */
} MPS_SysAckPayload_t;

/*
 * Reliable-link conventions:
 * - valid tx_seq values are never zero; rx_ack_seq == 0 means no ACK yet;
 * - RETRY reuses the prior tx_seq and allows the receiver to suppress replay;
 * - SESSION_RESET marks the first locally transmitted frame until it is ACKed,
 *   so a restarted endpoint can reuse sequence numbers without stale state.
 */

typedef enum {
  MPS_FRAME_TYPE_TOPIC_NORMAL = 0x01U,
  MPS_FRAME_TYPE_OTA_CTRL = 0x02U,
  MPS_FRAME_TYPE_OTA_CHUNK = 0x03U,
  MPS_FRAME_TYPE_SYS_ACK = 0x04U,
  MPS_FRAME_TYPE_FRAGMENT = 0x05U
} MPS_FrameType_t;

/*
 * All multi-byte wire fields use little-endian byte order.
 *
 * Logical frame held by the application. It is encoded into a compact wire
 * image before DMA; crc16 therefore follows valid payload bytes on the wire.
 */
typedef struct {
  uint16_t magic_word;
  uint8_t version;
  uint8_t frame_type;
  uint16_t topic_id;
  uint16_t payload_len;
  uint8_t payload[MPS_FRAME_PAYLOAD_SIZE];
  uint16_t crc16;
  uint16_t reserved_pad;
} MPS_Frame_t;

typedef struct __attribute__((packed, aligned(4))) {
  uint16_t magic;
  uint8_t version;
  uint8_t flags;
  uint16_t tx_wire_len;
  uint16_t tx_payload_len;
  uint16_t tx_seq;
  uint16_t rx_ack_seq;
  uint16_t credit;
  uint16_t hdr_crc16;
} MPS_LinkHeader_t;


static inline uint8_t MPS_Frame_IsPayloadLenValid(uint16_t payload_len)
{
  return (payload_len <= MPS_FRAME_PAYLOAD_SIZE) ? 1U : 0U;
}

static inline uint8_t MPS_Frame_IsFrameTypeValid(uint8_t frame_type)
{
  return ((frame_type >= MPS_FRAME_TYPE_TOPIC_NORMAL) &&
          (frame_type <= MPS_FRAME_TYPE_FRAGMENT)) ? 1U : 0U;
}

static inline uint16_t MPS_Frame_GetOtaChunkMaxDataLen(void)
{
  return (uint16_t)MPS_OTA_CHUNK_DATA_SIZE;
}

uint16_t MPS_Crc16Ccitt(const uint8_t *data, uint16_t len);
uint16_t MPS_Frame_GetWireLen(uint16_t payload_len);
uint8_t MPS_Frame_Encode(const MPS_Frame_t *frame,
                         uint8_t *wire,
                         uint16_t wire_capacity,
                         uint16_t *wire_len);
uint8_t MPS_Frame_Decode(const uint8_t *wire,
                         uint16_t wire_len,
                         MPS_Frame_t *frame);
uint8_t MPS_LinkHeader_Encode(const MPS_LinkHeader_t *header,
                              uint8_t wire[MPS_LINK_HEADER_WIRE_SIZE]);
uint8_t MPS_LinkHeader_Decode(const uint8_t wire[MPS_LINK_HEADER_WIRE_SIZE],
                              MPS_LinkHeader_t *header);
uint8_t MPS_LinkHeader_IsValidOffer(const MPS_LinkHeader_t *header);
uint8_t MPS_LinkHeader_RetryWasAcknowledged(const MPS_LinkHeader_t *header,
                                            uint16_t peer_ack_seq);
uint16_t MPS_LinkSeq_Next(uint16_t current);
uint8_t MPS_LinkSeq_IsDuplicate(uint8_t have_last,
                                uint16_t last_seq,
                                uint16_t peer_seq);
uint8_t MPS_LinkSeq_IsExpected(uint8_t have_last,
                               uint16_t last_seq,
                               uint16_t peer_seq);

_Static_assert(sizeof(MPS_LinkHeader_t) == MPS_LINK_HEADER_WIRE_SIZE,
               "MPS_LinkHeader_t must be exactly 16 bytes");
_Static_assert(sizeof(MPS_OtaStartPayload_t) <= MPS_FRAME_PAYLOAD_SIZE,
               "MPS_OtaStartPayload_t must fit in MPS frame payload");
_Static_assert(sizeof(MPS_OtaCtrlPayload_t) <= MPS_FRAME_PAYLOAD_SIZE,
               "MPS_OtaCtrlPayload_t must fit in MPS frame payload");
_Static_assert(sizeof(MPS_OtaFinishPayload_t) <= MPS_FRAME_PAYLOAD_SIZE,
               "MPS_OtaFinishPayload_t must fit in MPS frame payload");
_Static_assert(sizeof(MPS_OtaChunkHeader_t) <= MPS_FRAME_PAYLOAD_SIZE,
               "MPS_OtaChunkHeader_t must fit in MPS frame payload");
_Static_assert(sizeof(MPS_OtaStatusPayload_t) <= MPS_FRAME_PAYLOAD_SIZE,
               "MPS_OtaStatusPayload_t must fit in MPS frame payload");
_Static_assert(sizeof(MPS_SysAckPayload_t) <= MPS_FRAME_PAYLOAD_SIZE,
               "MPS_SysAckPayload_t must fit in MPS frame payload");

#ifdef __cplusplus
}
#endif

#endif /* __MPS_PROTOCOL_H__ */
