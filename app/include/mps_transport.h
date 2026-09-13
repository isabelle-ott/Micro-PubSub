#ifndef __MPS_TRANSPORT_H__
#define __MPS_TRANSPORT_H__

#include "FreeRTOS.h"
#include "mps_protocol.h"
#include "queue.h"
#include "semphr.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * ACK/CLAIM owns one complete header/payload transaction while asserted.
 * Timeouts are deliberately longer than the old 4-byte header path because
 * Linux userspace may be descheduled between GPIO and spidev operations.
 */
#define MPS_TRANSPORT_ACK_TIMEOUT_MS         (1000U)
#define MPS_TRANSPORT_SPI_DMA_TX_TIMEOUT_MS  (300U)
#define MPS_TRANSPORT_HEADER_EXCH_TIMEOUT_MS (2000U)
#define MPS_TRANSPORT_REQ_PHASE_GAP_MS       (20U)
#define MPS_TRANSPORT_RETRY_INTERVAL_MS      (20U)
#define MPS_TRANSPORT_RX_QUEUE_DEPTH         (4U)

typedef enum {
  MPS_TRANSPORT_IDLE = 0,
  MPS_TRANSPORT_HEADER_EXCH,
  MPS_TRANSPORT_WAIT_ACK,
  MPS_TRANSPORT_PAYLOAD_EXCH,
  MPS_TRANSPORT_ERROR_RECOVERY,
} MPS_TransportState_t;

typedef enum {
  MPS_TRANSPORT_OK = 0,
  MPS_TRANSPORT_BUSY,
  MPS_TRANSPORT_RETRY_PENDING,
  MPS_TRANSPORT_RX_BUSY,
  MPS_TRANSPORT_TIMEOUT,
  MPS_TRANSPORT_DMA_ERROR,
  MPS_TRANSPORT_BAD_ARG,
  MPS_TRANSPORT_BAD_HEADER,
  MPS_TRANSPORT_BAD_FRAME_CRC,
  MPS_TRANSPORT_PAYLOAD_TOO_LARGE,
  MPS_TRANSPORT_SEQUENCE_ERROR,
} MPS_TransportResult_t;

typedef struct {
  uint32_t header_exchanges;
  uint32_t payload_exchanges;
  uint32_t tx_retries;
  uint32_t tx_acked;
  uint32_t rx_committed;
  uint32_t rx_duplicates;
  uint32_t rx_sequence_errors;
  uint32_t header_crc_errors;
  uint32_t payload_crc_errors;
  uint32_t timeout_errors;
  uint32_t header_timeout_errors;
  uint32_t ack_assert_timeout_errors;
  uint32_t ack_release_timeout_errors;
  uint32_t payload_timeout_errors;
  uint32_t dma_errors;
  uint32_t bus_recoveries;
} MPS_TransportStats_t;

typedef struct {
  uint32_t rx_queue_storage_bytes;
  uint32_t rx_queue_item_bytes;
  uint32_t rx_queue_depth;
  uint32_t rx_frame_bytes;
  uint32_t dma_header_buffer_bytes;
  uint32_t dma_payload_buffer_bytes;
  uint32_t dma_pending_buffer_bytes;
  uint32_t dma_total_bytes;
} MPS_TransportMemoryStats_t;

typedef struct {
  MPS_TransportState_t state;
  MPS_TransportResult_t last_error;
  const char *last_error_event;
  uint32_t last_error_tick;
  uint16_t last_local_tx_seq;
  uint16_t pending_tx_seq;
  uint16_t last_peer_tx_seq;
  uint16_t last_peer_ack_seq;
  uint16_t last_committed_peer_seq;
  uint16_t next_tx_seq;
  uint32_t rx_queue_current;
  uint32_t rx_queue_high_water;
  uint32_t rx_queue_depth;
  uint32_t retry_count;
  uint32_t recovery_count;
  uint8_t pending_tx_valid;
  uint8_t pending_tx_transmitted;
  uint8_t ack_dirty;
} MPS_TransportDebugStats_t;

extern volatile uint8_t g_transport_rx_ready;
extern MPS_Frame_t g_transport_rx_frame;

MPS_TransportResult_t MPS_Transport_Init(void);
MPS_TransportResult_t MPS_Transport_Service(uint32_t timeout_ms);
MPS_TransportResult_t MPS_Transport_SendFrameBlocking(
    const MPS_Frame_t *frame, uint32_t timeout_ms);
MPS_TransportResult_t MPS_Transport_SendOtaChunkBlocking(
    const MPS_Frame_t *frame, uint32_t timeout_ms);
MPS_TransportResult_t MPS_Transport_TrySendTopic(const MPS_Frame_t *frame);

uint8_t MPS_Transport_HasPendingTx(void);
const MPS_TransportStats_t *MPS_Transport_GetStats(void);
void MPS_Transport_GetDebugStats(MPS_TransportDebugStats_t *stats);
void MPS_Transport_SetLogEnabled(uint8_t enabled);
void MPS_Transport_ToggleLog(void);
uint8_t MPS_Transport_IsLogEnabled(void);
void MPS_Transport_DumpPins(const char *tag);
void MPS_Transport_DumpStats(void);
void MPS_Transport_GetMemoryStats(MPS_TransportMemoryStats_t *stats);

uint8_t MPS_Transport_IsIntAsserted(void);
void MPS_Transport_NotifyInt(void);
void MPS_Transport_NotifyNss(void);
uint8_t MPS_Transport_ConsumeIntFlag(void);
uint8_t MPS_Transport_ConsumeNssFlag(void);
MPS_TransportResult_t MPS_Transport_ProcessInt(uint32_t timeout_ms);
uint8_t MPS_Transport_ReceiveFrame(MPS_Frame_t *frame, uint32_t timeout_ms);

/* Kept for existing task code; the migrated DMA path uses internal flags. */
SemaphoreHandle_t MPS_Transport_GetDmaSemaphore(void);
void MPS_Transport_CreateDmaSemaphore(void);

#ifdef __cplusplus
}
#endif

#endif /* __MPS_TRANSPORT_H__ */
