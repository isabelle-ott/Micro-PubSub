#include "mps_protocol.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEST_ASSERT(expr)                                                     \
  do {                                                                        \
    if (!(expr)) {                                                            \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);                 \
      return 1;                                                               \
    }                                                                         \
  } while (0)

static uint16_t ReadLe16(const uint8_t *source)
{
  return (uint16_t)((uint16_t)source[0] | ((uint16_t)source[1] << 8));
}

static void FillFrame(MPS_Frame_t *frame, uint16_t payload_len)
{
  uint16_t i;

  memset(frame, 0, sizeof(*frame));
  frame->magic_word = MPS_MAGIC_WORD;
  frame->version = MPS_PROTOCOL_VERSION;
  frame->frame_type = MPS_FRAME_TYPE_TOPIC_NORMAL;
  frame->topic_id = 0x1234U;
  frame->payload_len = payload_len;

  for (i = 0U; i < payload_len; i++) {
    frame->payload[i] = (uint8_t)(i ^ 0x5AU);
  }
}

static int TestWireLengthBoundaries(void)
{
  TEST_ASSERT(MPS_Frame_GetWireLen(0U) == 12U);
  TEST_ASSERT(MPS_Frame_GetWireLen(1U) == 12U);
  TEST_ASSERT(MPS_Frame_GetWireLen(2U) == 12U);
  TEST_ASSERT(MPS_Frame_GetWireLen(3U) == 16U);
  TEST_ASSERT(MPS_Frame_GetWireLen(MPS_FRAME_PAYLOAD_SIZE) ==
              MPS_FRAME_MAX_WIRE_SIZE);
  TEST_ASSERT(MPS_Frame_GetWireLen((uint16_t)(MPS_FRAME_PAYLOAD_SIZE + 1U)) ==
              0U);

  return 0;
}

static int TestFrameEncodeDecodeRoundTrip(uint16_t payload_len)
{
  MPS_Frame_t tx_frame;
  MPS_Frame_t rx_frame;
  uint8_t wire[MPS_FRAME_MAX_WIRE_SIZE];
  uint16_t wire_len = 0U;
  uint16_t crc_offset;

  FillFrame(&tx_frame, payload_len);
  memset(wire, 0xA5, sizeof(wire));
  memset(&rx_frame, 0, sizeof(rx_frame));

  TEST_ASSERT(MPS_Frame_Encode(&tx_frame, wire, sizeof(wire), &wire_len) == 1U);
  TEST_ASSERT(wire_len == MPS_Frame_GetWireLen(payload_len));
  TEST_ASSERT(ReadLe16(&wire[0]) == MPS_MAGIC_WORD);
  TEST_ASSERT(wire[2] == MPS_PROTOCOL_VERSION);
  TEST_ASSERT(wire[3] == MPS_FRAME_TYPE_TOPIC_NORMAL);
  TEST_ASSERT(ReadLe16(&wire[4]) == tx_frame.topic_id);
  TEST_ASSERT(ReadLe16(&wire[6]) == payload_len);

  if (payload_len != 0U) {
    TEST_ASSERT(memcmp(&wire[MPS_FRAME_FIXED_HEADER_SIZE],
                       tx_frame.payload,
                       payload_len) == 0);
  }

  crc_offset = (uint16_t)(MPS_FRAME_FIXED_HEADER_SIZE + payload_len);
  TEST_ASSERT(ReadLe16(&wire[crc_offset]) ==
              MPS_Crc16Ccitt(wire, crc_offset));

  TEST_ASSERT(MPS_Frame_Decode(wire, wire_len, &rx_frame) == 1U);
  TEST_ASSERT(rx_frame.magic_word == tx_frame.magic_word);
  TEST_ASSERT(rx_frame.version == tx_frame.version);
  TEST_ASSERT(rx_frame.frame_type == tx_frame.frame_type);
  TEST_ASSERT(rx_frame.topic_id == tx_frame.topic_id);
  TEST_ASSERT(rx_frame.payload_len == tx_frame.payload_len);
  TEST_ASSERT(rx_frame.crc16 == ReadLe16(&wire[crc_offset]));
  TEST_ASSERT(memcmp(rx_frame.payload, tx_frame.payload, payload_len) == 0);

  return 0;
}

static int TestFrameDecodeRejectsCorruption(void)
{
  MPS_Frame_t frame;
  MPS_Frame_t decoded;
  uint8_t wire[MPS_FRAME_MAX_WIRE_SIZE];
  uint16_t wire_len = 0U;
  uint16_t crc_offset;

  FillFrame(&frame, 17U);
  TEST_ASSERT(MPS_Frame_Encode(&frame, wire, sizeof(wire), &wire_len) == 1U);

  wire[0] ^= 0x01U;
  TEST_ASSERT(MPS_Frame_Decode(wire, wire_len, &decoded) == 0U);
  wire[0] ^= 0x01U;

  wire[2] ^= 0x01U;
  TEST_ASSERT(MPS_Frame_Decode(wire, wire_len, &decoded) == 0U);
  wire[2] ^= 0x01U;

  wire[3] = 0xFFU;
  TEST_ASSERT(MPS_Frame_Decode(wire, wire_len, &decoded) == 0U);
  wire[3] = MPS_FRAME_TYPE_TOPIC_NORMAL;

  wire[6] = 0xFFU;
  wire[7] = 0x7FU;
  TEST_ASSERT(MPS_Frame_Decode(wire, wire_len, &decoded) == 0U);
  FillFrame(&frame, 17U);
  TEST_ASSERT(MPS_Frame_Encode(&frame, wire, sizeof(wire), &wire_len) == 1U);

  crc_offset = (uint16_t)(MPS_FRAME_FIXED_HEADER_SIZE + frame.payload_len);
  wire[crc_offset] ^= 0x01U;
  TEST_ASSERT(MPS_Frame_Decode(wire, wire_len, &decoded) == 0U);

  return 0;
}

static int TestFrameEncodeRejectsInvalidInput(void)
{
  MPS_Frame_t frame;
  uint8_t wire[MPS_FRAME_MAX_WIRE_SIZE];
  uint16_t wire_len = 0U;

  FillFrame(&frame, 3U);

  TEST_ASSERT(MPS_Frame_Encode(NULL, wire, sizeof(wire), &wire_len) == 0U);
  TEST_ASSERT(MPS_Frame_Encode(&frame, NULL, sizeof(wire), &wire_len) == 0U);
  TEST_ASSERT(MPS_Frame_Encode(&frame, wire, sizeof(wire), NULL) == 0U);
  TEST_ASSERT(MPS_Frame_Encode(&frame, wire, 1U, &wire_len) == 0U);

  frame.magic_word = 0U;
  TEST_ASSERT(MPS_Frame_Encode(&frame, wire, sizeof(wire), &wire_len) == 0U);
  FillFrame(&frame, 3U);

  frame.version = 0U;
  TEST_ASSERT(MPS_Frame_Encode(&frame, wire, sizeof(wire), &wire_len) == 0U);
  FillFrame(&frame, 3U);

  frame.frame_type = 0xFFU;
  TEST_ASSERT(MPS_Frame_Encode(&frame, wire, sizeof(wire), &wire_len) == 0U);
  FillFrame(&frame, 3U);

  frame.payload_len = (uint16_t)(MPS_FRAME_PAYLOAD_SIZE + 1U);
  TEST_ASSERT(MPS_Frame_Encode(&frame, wire, sizeof(wire), &wire_len) == 0U);

  return 0;
}

static int TestLinkHeaderEncodeDecodeRoundTrip(void)
{
  MPS_LinkHeader_t tx_header;
  MPS_LinkHeader_t rx_header;
  uint8_t wire[MPS_LINK_HEADER_WIRE_SIZE];

  memset(&tx_header, 0, sizeof(tx_header));
  memset(&rx_header, 0, sizeof(rx_header));
  memset(wire, 0, sizeof(wire));

  tx_header.magic = MPS_LINK_HEADER_MAGIC;
  tx_header.version = MPS_PROTOCOL_VERSION;
  tx_header.flags = MPS_LINK_FLAG_HAS_TX | MPS_LINK_FLAG_RETRY;
  tx_header.tx_wire_len = 44U;
  tx_header.tx_payload_len = 33U;
  tx_header.tx_seq = 12U;
  tx_header.rx_ack_seq = 11U;
  tx_header.credit = 7U;

  TEST_ASSERT(MPS_LinkHeader_Encode(&tx_header, wire) == 1U);
  TEST_ASSERT(ReadLe16(&wire[0]) == MPS_LINK_HEADER_MAGIC);
  TEST_ASSERT(wire[2] == MPS_PROTOCOL_VERSION);
  TEST_ASSERT(wire[3] == tx_header.flags);
  TEST_ASSERT(ReadLe16(&wire[4]) == tx_header.tx_wire_len);
  TEST_ASSERT(ReadLe16(&wire[6]) == tx_header.tx_payload_len);
  TEST_ASSERT(ReadLe16(&wire[8]) == tx_header.tx_seq);
  TEST_ASSERT(ReadLe16(&wire[10]) == tx_header.rx_ack_seq);
  TEST_ASSERT(ReadLe16(&wire[12]) == tx_header.credit);
  TEST_ASSERT(ReadLe16(&wire[14]) == MPS_Crc16Ccitt(wire, 14U));

  TEST_ASSERT(MPS_LinkHeader_Decode(wire, &rx_header) == 1U);
  TEST_ASSERT(rx_header.magic == tx_header.magic);
  TEST_ASSERT(rx_header.version == tx_header.version);
  TEST_ASSERT(rx_header.flags == tx_header.flags);
  TEST_ASSERT(rx_header.tx_wire_len == tx_header.tx_wire_len);
  TEST_ASSERT(rx_header.tx_payload_len == tx_header.tx_payload_len);
  TEST_ASSERT(rx_header.tx_seq == tx_header.tx_seq);
  TEST_ASSERT(rx_header.rx_ack_seq == tx_header.rx_ack_seq);
  TEST_ASSERT(rx_header.credit == tx_header.credit);
  TEST_ASSERT(rx_header.hdr_crc16 == ReadLe16(&wire[14]));

  wire[14] ^= 0x01U;
  TEST_ASSERT(MPS_LinkHeader_Decode(wire, &rx_header) == 0U);

  return 0;
}

static int TestLinkHeaderRejectsInvalidInput(void)
{
  MPS_LinkHeader_t header;
  uint8_t wire[MPS_LINK_HEADER_WIRE_SIZE];

  memset(&header, 0, sizeof(header));
  header.magic = MPS_LINK_HEADER_MAGIC;
  header.version = MPS_PROTOCOL_VERSION;

  TEST_ASSERT(MPS_LinkHeader_Encode(NULL, wire) == 0U);
  TEST_ASSERT(MPS_LinkHeader_Encode(&header, NULL) == 0U);
  TEST_ASSERT(MPS_LinkHeader_Decode(NULL, &header) == 0U);
  TEST_ASSERT(MPS_LinkHeader_Decode(wire, NULL) == 0U);

  header.magic = 0U;
  TEST_ASSERT(MPS_LinkHeader_Encode(&header, wire) == 0U);

  header.magic = MPS_LINK_HEADER_MAGIC;
  header.version = 0U;
  TEST_ASSERT(MPS_LinkHeader_Encode(&header, wire) == 0U);

  return 0;
}

static int TestLinkSequenceHelpers(void)
{
  TEST_ASSERT(MPS_LinkSeq_Next(0U) == MPS_LINK_SEQ_INITIAL);
  TEST_ASSERT(MPS_LinkSeq_Next(1U) == 2U);
  TEST_ASSERT(MPS_LinkSeq_Next(0xFFFFU) == MPS_LINK_SEQ_INITIAL);

  TEST_ASSERT(MPS_LinkSeq_IsDuplicate(0U, 0U, 1U) == 0U);
  TEST_ASSERT(MPS_LinkSeq_IsDuplicate(1U, 7U, 7U) == 1U);
  TEST_ASSERT(MPS_LinkSeq_IsDuplicate(1U, 7U, 8U) == 0U);

  TEST_ASSERT(MPS_LinkSeq_IsExpected(0U, 0U, 1U) == 1U);
  TEST_ASSERT(MPS_LinkSeq_IsExpected(0U, 0U, 0U) == 0U);
  TEST_ASSERT(MPS_LinkSeq_IsExpected(1U, 7U, 8U) == 1U);
  TEST_ASSERT(MPS_LinkSeq_IsExpected(1U, 7U, 7U) == 0U);
  TEST_ASSERT(MPS_LinkSeq_IsExpected(1U, 7U, 9U) == 0U);

  return 0;
}

static int TestLinkHeaderSemanticValidation(void)
{
  MPS_LinkHeader_t header;

  memset(&header, 0, sizeof(header));
  header.magic = MPS_LINK_HEADER_MAGIC;
  header.version = MPS_PROTOCOL_VERSION;
  TEST_ASSERT(MPS_LinkHeader_IsValidOffer(&header) == 1U);

  header.flags = MPS_LINK_FLAG_RETRY;
  TEST_ASSERT(MPS_LinkHeader_IsValidOffer(&header) == 0U);

  memset(&header, 0, sizeof(header));
  header.magic = MPS_LINK_HEADER_MAGIC;
  header.version = MPS_PROTOCOL_VERSION;
  header.flags = MPS_LINK_FLAG_HAS_TX;
  header.tx_seq = 4U;
  header.tx_payload_len = 16U;
  header.tx_wire_len = MPS_Frame_GetWireLen(header.tx_payload_len);
  TEST_ASSERT(MPS_LinkHeader_IsValidOffer(&header) == 1U);

  header.tx_seq = 0U;
  TEST_ASSERT(MPS_LinkHeader_IsValidOffer(&header) == 0U);
  header.tx_seq = 4U;

  header.tx_wire_len++;
  TEST_ASSERT(MPS_LinkHeader_IsValidOffer(&header) == 0U);
  header.tx_wire_len = MPS_Frame_GetWireLen(header.tx_payload_len);

  header.tx_payload_len = (uint16_t)(MPS_FRAME_PAYLOAD_SIZE + 1U);
  header.tx_wire_len = MPS_FRAME_MAX_WIRE_SIZE;
  TEST_ASSERT(MPS_LinkHeader_IsValidOffer(&header) == 0U);

  return 0;
}

static int TestLinkRetryAckHelper(void)
{
  MPS_LinkHeader_t header;

  memset(&header, 0, sizeof(header));
  header.magic = MPS_LINK_HEADER_MAGIC;
  header.version = MPS_PROTOCOL_VERSION;
  header.flags = MPS_LINK_FLAG_HAS_TX | MPS_LINK_FLAG_RETRY;
  header.tx_seq = 9U;

  TEST_ASSERT(MPS_LinkHeader_RetryWasAcknowledged(&header, 0U) == 0U);
  TEST_ASSERT(MPS_LinkHeader_RetryWasAcknowledged(&header, 8U) == 0U);
  TEST_ASSERT(MPS_LinkHeader_RetryWasAcknowledged(&header, 9U) == 1U);

  header.flags = MPS_LINK_FLAG_HAS_TX;
  TEST_ASSERT(MPS_LinkHeader_RetryWasAcknowledged(&header, 9U) == 0U);

  header.flags = MPS_LINK_FLAG_RETRY;
  TEST_ASSERT(MPS_LinkHeader_RetryWasAcknowledged(&header, 9U) == 0U);

  return 0;
}

static int TestFrameNinetyNineWireRegression(void)
{
  MPS_Frame_t frame;
  MPS_Frame_t decoded_frame;
  MPS_LinkHeader_t header;
  MPS_LinkHeader_t decoded_header;
  uint8_t frame_wire[MPS_FRAME_MAX_WIRE_SIZE];
  uint8_t header_wire[MPS_LINK_HEADER_WIRE_SIZE];
  uint16_t frame_wire_len = 0U;

  FillFrame(&frame, 22U);
  TEST_ASSERT(MPS_Frame_Encode(&frame,
                               frame_wire,
                               sizeof(frame_wire),
                               &frame_wire_len) == 1U);
  TEST_ASSERT(frame_wire_len == 32U);
  TEST_ASSERT(MPS_Frame_Decode(frame_wire,
                               frame_wire_len,
                               &decoded_frame) == 1U);
  TEST_ASSERT(decoded_frame.payload_len == 22U);

  memset(&header, 0, sizeof(header));
  header.magic = MPS_LINK_HEADER_MAGIC;
  header.version = MPS_PROTOCOL_VERSION;
  header.flags = MPS_LINK_FLAG_HAS_TX;
  header.tx_wire_len = frame_wire_len;
  header.tx_payload_len = frame.payload_len;
  header.tx_seq = 99U;
  header.rx_ack_seq = 98U;
  header.credit = 4U;

  TEST_ASSERT(MPS_LinkHeader_Encode(&header, header_wire) == 1U);
  TEST_ASSERT(MPS_LinkHeader_Decode(header_wire, &decoded_header) == 1U);
  TEST_ASSERT(MPS_LinkHeader_IsValidOffer(&decoded_header) == 1U);
  TEST_ASSERT(decoded_header.tx_seq == 99U);
  TEST_ASSERT(decoded_header.rx_ack_seq == 98U);
  TEST_ASSERT(MPS_LinkSeq_IsExpected(1U, 98U, decoded_header.tx_seq) == 1U);
  TEST_ASSERT(MPS_LinkSeq_Next(decoded_header.tx_seq) == 100U);

  return 0;
}

int main(void)
{
  TEST_ASSERT(TestWireLengthBoundaries() == 0);
  TEST_ASSERT(TestFrameEncodeDecodeRoundTrip(0U) == 0);
  TEST_ASSERT(TestFrameEncodeDecodeRoundTrip(1U) == 0);
  TEST_ASSERT(TestFrameEncodeDecodeRoundTrip(17U) == 0);
  TEST_ASSERT(TestFrameEncodeDecodeRoundTrip(MPS_FRAME_PAYLOAD_SIZE) == 0);
  TEST_ASSERT(TestFrameDecodeRejectsCorruption() == 0);
  TEST_ASSERT(TestFrameEncodeRejectsInvalidInput() == 0);
  TEST_ASSERT(TestLinkHeaderEncodeDecodeRoundTrip() == 0);
  TEST_ASSERT(TestLinkHeaderRejectsInvalidInput() == 0);
  TEST_ASSERT(TestLinkSequenceHelpers() == 0);
  TEST_ASSERT(TestLinkHeaderSemanticValidation() == 0);
  TEST_ASSERT(TestLinkRetryAckHelper() == 0);
  TEST_ASSERT(TestFrameNinetyNineWireRegression() == 0);

  printf("PASS test_mps_protocol\n");
  return 0;
}
