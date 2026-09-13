#include "mps_protocol.h"
#include <stddef.h>
#include <string.h>

#define MPS_CRC16_INIT       (0xFFFFU)
#define MPS_CRC16_POLYNOMIAL (0x1021U)
#define MPS_FRAME_CRC_OFFSET(payload_len) \
  ((uint16_t)(MPS_FRAME_FIXED_HEADER_SIZE + (payload_len)))

static void PutLe16(uint8_t *destination, uint16_t value)
{
  destination[0] = (uint8_t)(value & 0xFFU);
  destination[1] = (uint8_t)((value >> 8) & 0xFFU);
}

static uint16_t GetLe16(const uint8_t *source)
{
  return (uint16_t)((uint16_t)source[0] | ((uint16_t)source[1] << 8));
}

uint16_t MPS_Crc16Ccitt(const uint8_t *data, uint16_t len)
{
  uint16_t crc = MPS_CRC16_INIT;
  uint16_t index;
  uint8_t bit;

  if ((data == NULL) && (len != 0U)) {
    return 0U;
  }

  for (index = 0U; index < len; index++) {
    crc ^= (uint16_t)((uint16_t)data[index] << 8);
    for (bit = 0U; bit < 8U; bit++) {
      if ((crc & 0x8000U) != 0U) {
        crc = (uint16_t)((crc << 1) ^ MPS_CRC16_POLYNOMIAL);
      } else {
        crc = (uint16_t)(crc << 1);
      }
    }
  }

  return crc;
}

uint16_t MPS_Frame_GetWireLen(uint16_t payload_len)
{
  uint16_t raw_len;

  if (MPS_Frame_IsPayloadLenValid(payload_len) == 0U) {
    return 0U;
  }

  raw_len = (uint16_t)(MPS_FRAME_FIXED_HEADER_SIZE + payload_len +
                       MPS_FRAME_CRC_SIZE);
  return (uint16_t)((raw_len + 3U) & (uint16_t)~3U);
}

uint8_t MPS_Frame_Encode(const MPS_Frame_t *frame,
                         uint8_t *wire,
                         uint16_t wire_capacity,
                         uint16_t *wire_len)
{
  uint16_t encoded_len;
  uint16_t crc_offset;
  uint16_t crc16;

  if ((frame == NULL) || (wire == NULL) || (wire_len == NULL)) {
    return 0U;
  }
  if ((frame->magic_word != MPS_MAGIC_WORD) ||
      (frame->version != MPS_PROTOCOL_VERSION) ||
      (MPS_Frame_IsFrameTypeValid(frame->frame_type) == 0U) ||
      (MPS_Frame_IsPayloadLenValid(frame->payload_len) == 0U)) {
    return 0U;
  }

  encoded_len = MPS_Frame_GetWireLen(frame->payload_len);
  if ((encoded_len == 0U) || (wire_capacity < encoded_len)) {
    return 0U;
  }

  memset(wire, 0, encoded_len);
  PutLe16(&wire[0], frame->magic_word);
  wire[2] = frame->version;
  wire[3] = frame->frame_type;
  PutLe16(&wire[4], frame->topic_id);
  PutLe16(&wire[6], frame->payload_len);
  if (frame->payload_len != 0U) {
    memcpy(&wire[MPS_FRAME_FIXED_HEADER_SIZE],
           frame->payload,
           frame->payload_len);
  }

  crc_offset = MPS_FRAME_CRC_OFFSET(frame->payload_len);
  crc16 = MPS_Crc16Ccitt(wire, crc_offset);
  PutLe16(&wire[crc_offset], crc16);
  *wire_len = encoded_len;

  return 1U;
}

uint8_t MPS_Frame_Decode(const uint8_t *wire,
                         uint16_t wire_len,
                         MPS_Frame_t *frame)
{
  uint16_t payload_len;
  uint16_t expected_wire_len;
  uint16_t crc_offset;
  uint16_t expected_crc;

  if ((wire == NULL) || (frame == NULL) ||
      (wire_len < MPS_Frame_GetWireLen(0U)) ||
      (wire_len > MPS_FRAME_MAX_WIRE_SIZE)) {
    return 0U;
  }

  payload_len = GetLe16(&wire[6]);
  expected_wire_len = MPS_Frame_GetWireLen(payload_len);
  if ((expected_wire_len == 0U) || (expected_wire_len != wire_len) ||
      (GetLe16(&wire[0]) != MPS_MAGIC_WORD) ||
      (wire[2] != MPS_PROTOCOL_VERSION) ||
      (MPS_Frame_IsFrameTypeValid(wire[3]) == 0U)) {
    return 0U;
  }

  crc_offset = MPS_FRAME_CRC_OFFSET(payload_len);
  expected_crc = MPS_Crc16Ccitt(wire, crc_offset);
  if (GetLe16(&wire[crc_offset]) != expected_crc) {
    return 0U;
  }

  memset(frame, 0, sizeof(*frame));
  frame->magic_word = MPS_MAGIC_WORD;
  frame->version = MPS_PROTOCOL_VERSION;
  frame->frame_type = wire[3];
  frame->topic_id = GetLe16(&wire[4]);
  frame->payload_len = payload_len;
  if (payload_len != 0U) {
    memcpy(frame->payload, &wire[MPS_FRAME_FIXED_HEADER_SIZE], payload_len);
  }
  frame->crc16 = expected_crc;

  return 1U;
}

uint8_t MPS_LinkHeader_Encode(const MPS_LinkHeader_t *header,
                              uint8_t wire[MPS_LINK_HEADER_WIRE_SIZE])
{
  uint16_t crc16;

  if ((header == NULL) || (wire == NULL) ||
      (header->magic != MPS_LINK_HEADER_MAGIC) ||
      (header->version != MPS_PROTOCOL_VERSION)) {
    return 0U;
  }

  PutLe16(&wire[0], header->magic);
  wire[2] = header->version;
  wire[3] = header->flags;
  PutLe16(&wire[4], header->tx_wire_len);
  PutLe16(&wire[6], header->tx_payload_len);
  PutLe16(&wire[8], header->tx_seq);
  PutLe16(&wire[10], header->rx_ack_seq);
  PutLe16(&wire[12], header->credit);
  crc16 = MPS_Crc16Ccitt(wire, 14U);
  PutLe16(&wire[14], crc16);

  return 1U;
}

uint8_t MPS_LinkHeader_Decode(const uint8_t wire[MPS_LINK_HEADER_WIRE_SIZE],
                              MPS_LinkHeader_t *header)
{
  uint16_t crc16;

  if ((wire == NULL) || (header == NULL)) {
    return 0U;
  }

  crc16 = MPS_Crc16Ccitt(wire, 14U);
  if (GetLe16(&wire[14]) != crc16) {
    return 0U;
  }

  header->magic = GetLe16(&wire[0]);
  header->version = wire[2];
  header->flags = wire[3];
  header->tx_wire_len = GetLe16(&wire[4]);
  header->tx_payload_len = GetLe16(&wire[6]);
  header->tx_seq = GetLe16(&wire[8]);
  header->rx_ack_seq = GetLe16(&wire[10]);
  header->credit = GetLe16(&wire[12]);
  header->hdr_crc16 = crc16;

  if ((header->magic != MPS_LINK_HEADER_MAGIC) ||
      (header->version != MPS_PROTOCOL_VERSION)) {
    return 0U;
  }

  return 1U;
}

uint8_t MPS_LinkHeader_IsValidOffer(const MPS_LinkHeader_t *header)
{
  uint16_t expected_wire_len;

  if (header == NULL) {
    return 0U;
  }
  if ((header->magic != MPS_LINK_HEADER_MAGIC) ||
      (header->version != MPS_PROTOCOL_VERSION) ||
      ((header->flags & (uint8_t)~MPS_LINK_FLAGS_SUPPORTED) != 0U)) {
    return 0U;
  }

  if ((header->flags & MPS_LINK_FLAG_HAS_TX) == 0U) {
    return ((header->tx_wire_len == 0U) &&
            (header->tx_payload_len == 0U) &&
            (header->tx_seq == 0U) &&
            ((header->flags & MPS_LINK_FLAG_RETRY) == 0U))
               ? 1U
               : 0U;
  }

  expected_wire_len = MPS_Frame_GetWireLen(header->tx_payload_len);
  if ((header->tx_seq == 0U) ||
      (expected_wire_len == 0U) ||
      (header->tx_wire_len != expected_wire_len) ||
      (header->tx_wire_len > MPS_FRAME_MAX_WIRE_SIZE)) {
    return 0U;
  }

  return 1U;
}

uint8_t MPS_LinkHeader_RetryWasAcknowledged(const MPS_LinkHeader_t *header,
                                            uint16_t peer_ack_seq)
{
  if (header == NULL) {
    return 0U;
  }

  return (((header->flags & (MPS_LINK_FLAG_HAS_TX | MPS_LINK_FLAG_RETRY)) ==
           (MPS_LINK_FLAG_HAS_TX | MPS_LINK_FLAG_RETRY)) &&
          (peer_ack_seq != 0U) &&
          (peer_ack_seq == header->tx_seq))
             ? 1U
             : 0U;
}

uint16_t MPS_LinkSeq_Next(uint16_t current)
{
  current++;
  return (current == 0U) ? MPS_LINK_SEQ_INITIAL : current;
}

uint8_t MPS_LinkSeq_IsDuplicate(uint8_t have_last,
                                uint16_t last_seq,
                                uint16_t peer_seq)
{
  return ((have_last != 0U) &&
          (peer_seq != 0U) &&
          (peer_seq == last_seq))
             ? 1U
             : 0U;
}

uint8_t MPS_LinkSeq_IsExpected(uint8_t have_last,
                               uint16_t last_seq,
                               uint16_t peer_seq)
{
  if (peer_seq == 0U) {
    return 0U;
  }
  if (have_last == 0U) {
    return 1U;
  }

  return (peer_seq == MPS_LinkSeq_Next(last_seq)) ? 1U : 0U;
}
