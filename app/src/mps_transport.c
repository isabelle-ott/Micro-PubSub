#include "mps_transport.h"
#include "main.h"
#include "mps_error_log.h"
#include "spi.h"
#include "task.h"
#include "usart_log.h"
#include <limits.h>
#include <string.h>

#define MPS_TRANSPORT_DMA_ALIGN_BYTES (4U)
#define MPS_DMA_BUFFER \
  __attribute__((section(".dma_buffer"), aligned(MPS_TRANSPORT_DMA_ALIGN_BYTES)))
#ifndef MPS_TRANSPORT_LOG_DEFAULT_ENABLED
#define MPS_TRANSPORT_LOG_DEFAULT_ENABLED (0U)
#endif
static volatile uint8_t s_dma_done;
static volatile uint8_t s_dma_error;
static volatile uint8_t s_int_flagged;
static volatile uint8_t s_nss_flagged;
static volatile MPS_TransportState_t s_state;

static uint8_t s_header_tx_wire[MPS_LINK_HEADER_WIRE_SIZE] MPS_DMA_BUFFER;
static uint8_t s_header_rx_wire[MPS_LINK_HEADER_WIRE_SIZE] MPS_DMA_BUFFER;
static uint8_t s_payload_tx_wire[MPS_FRAME_MAX_WIRE_SIZE] MPS_DMA_BUFFER;
static uint8_t s_payload_rx_wire[MPS_FRAME_MAX_WIRE_SIZE] MPS_DMA_BUFFER;
static uint8_t s_pending_tx_wire[MPS_FRAME_MAX_WIRE_SIZE] MPS_DMA_BUFFER;

static SemaphoreHandle_t s_dma_sem = NULL;
static StaticSemaphore_t s_dma_sem_buf;
static QueueHandle_t s_rx_queue = NULL;
static StaticQueue_t s_rx_queue_buf;
static uint8_t s_rx_queue_storage[MPS_TRANSPORT_RX_QUEUE_DEPTH *
                                  sizeof(MPS_Frame_t)]
    __attribute__((aligned(MPS_TRANSPORT_DMA_ALIGN_BYTES)));

static MPS_LinkHeader_t s_local_header;
static MPS_LinkHeader_t s_peer_header;
static MPS_TransportStats_t s_stats;
static const char *s_last_error_event;
static MPS_TransportResult_t s_last_error_result;
static uint16_t s_pending_tx_wire_len;
static uint16_t s_pending_tx_payload_len;
static uint16_t s_pending_tx_seq;
static uint16_t s_next_tx_seq;
static uint16_t s_last_local_tx_seq;
static uint16_t s_last_committed_peer_seq;
static uint32_t s_last_exchange_tick;
static uint32_t s_last_error_tick;
static uint32_t s_rx_queue_high_water;
static uint8_t s_pending_tx_valid;
static uint8_t s_pending_tx_transmitted;
static uint8_t s_have_committed_peer_seq;
static uint8_t s_ack_dirty;
static uint8_t s_recovery_backoff;
static uint8_t s_session_reset_pending;
static volatile uint8_t s_log_enabled = MPS_TRANSPORT_LOG_DEFAULT_ENABLED;

volatile uint8_t g_transport_rx_ready;
MPS_Frame_t g_transport_rx_frame __attribute__((aligned(MPS_TRANSPORT_DMA_ALIGN_BYTES)));

static void ReqAssert(void);
static void ReqRelease(void);
static uint8_t IsAckAsserted(void);
static uint8_t IsReqAsserted(void);
static uint8_t WaitAckAsserted(uint32_t timeout_ms);
static uint8_t WaitAckReleased(uint32_t timeout_ms);
static uint8_t WaitSpiNotBusy(uint32_t timeout_ms);
static void WaitPollDelay(void);
static uint8_t WaitDmaDone(uint32_t timeout_ms);
static void ResetDmaFlags(void);
static void RecoverBus(void);
static void ReleasePendingTx(void);
static void ApplyPeerSessionReset(const MPS_LinkHeader_t *header);
static uint8_t QueuePendingTx(const MPS_Frame_t *frame);
static void CreateRxQueue(void);
static uint16_t GetRxQueueCredit(void);
static uint8_t BuildLocalHeader(uint8_t offer_pending);
static MPS_TransportResult_t CommitPeerPayload(const MPS_LinkHeader_t *header);
static void UpdateRxQueueHighWater(void);
static MPS_TransportResult_t ExchangeOnce(uint32_t timeout_ms,
                                          uint8_t offer_pending);
static uint8_t DmaExchangeStart(const uint8_t *tx_wire,
                                uint8_t *rx_wire,
                                uint16_t wire_len);
static void NotifyDmaDoneFromIsr(uint8_t is_error);
static void DmaRxCpltCallback(DMA_HandleTypeDef *hdma);
static void DmaErrorCallback(DMA_HandleTypeDef *hdma);
static void TransportLogError(const char *event,
                              MPS_TransportResult_t result);

MPS_TransportResult_t MPS_Transport_Init(void)
{
  MPS_Transport_CreateDmaSemaphore();
  CreateRxQueue();

  memset(&s_local_header, 0, sizeof(s_local_header));
  memset(&s_peer_header, 0, sizeof(s_peer_header));
  memset(&s_stats, 0, sizeof(s_stats));
  memset(&g_transport_rx_frame, 0, sizeof(g_transport_rx_frame));
  ResetDmaFlags();

  s_state = MPS_TRANSPORT_IDLE;
  s_int_flagged = 0U;
  s_nss_flagged = 0U;
  s_pending_tx_wire_len = 0U;
  s_pending_tx_payload_len = 0U;
  s_pending_tx_seq = 0U;
  s_next_tx_seq = MPS_LINK_SEQ_INITIAL;
  s_last_local_tx_seq = 0U;
  s_last_committed_peer_seq = 0U;
  s_last_exchange_tick = HAL_GetTick();
  s_last_error_event = NULL;
  s_last_error_result = MPS_TRANSPORT_OK;
  s_last_error_tick = 0U;
  s_rx_queue_high_water = 0U;
  s_pending_tx_valid = 0U;
  s_pending_tx_transmitted = 0U;
  s_have_committed_peer_seq = 0U;
  s_ack_dirty = 0U;
  s_recovery_backoff = 0U;
  s_session_reset_pending = 1U;
  MPS_ErrorLog_Reset();
  g_transport_rx_ready = 0U;
  if (s_rx_queue != NULL) {
    xQueueReset(s_rx_queue);
  }
  ReqRelease();

  if ((IsAckAsserted() != 0U) &&
      (WaitAckReleased(MPS_TRANSPORT_ACK_TIMEOUT_MS) == 0U)) {
    return MPS_TRANSPORT_BUSY;
  }

  return MPS_TRANSPORT_OK;
}

MPS_TransportResult_t MPS_Transport_Service(uint32_t timeout_ms)
{
  uint32_t now;
  uint8_t offer_pending;

  if (timeout_ms == 0U) {
    return MPS_TRANSPORT_BAD_ARG;
  }
  if (s_state != MPS_TRANSPORT_IDLE) {
    return MPS_TRANSPORT_BUSY;
  }

  now = HAL_GetTick();
  if (s_recovery_backoff != 0U) {
    if ((now - s_last_exchange_tick) < MPS_TRANSPORT_RETRY_INTERVAL_MS) {
      return MPS_TRANSPORT_OK;
    }
    s_recovery_backoff = 0U;
  }

  if ((MPS_Transport_IsIntAsserted() != 0U) ||
      (s_int_flagged != 0U) ||
      (s_ack_dirty != 0U)) {
    s_int_flagged = 0U;
    offer_pending = ((s_pending_tx_valid != 0U) &&
                     (s_pending_tx_transmitted == 0U))
                        ? 1U
                        : 0U;
    return ExchangeOnce(timeout_ms, offer_pending);
  }

  if ((s_pending_tx_valid != 0U) &&
      ((now - s_last_exchange_tick) >= MPS_TRANSPORT_RETRY_INTERVAL_MS)) {
    return ExchangeOnce(timeout_ms, 1U);
  }

  return MPS_TRANSPORT_OK;
}

MPS_TransportResult_t MPS_Transport_SendFrameBlocking(
    const MPS_Frame_t *frame, uint32_t timeout_ms)
{
  if ((frame == NULL) || (timeout_ms == 0U)) {
    return MPS_TRANSPORT_BAD_ARG;
  }
  if (s_state != MPS_TRANSPORT_IDLE) {
    return MPS_TRANSPORT_BUSY;
  }
  if (s_pending_tx_valid != 0U) {
    return MPS_TRANSPORT_RETRY_PENDING;
  }
  if (QueuePendingTx(frame) == 0U) {
    return MPS_TRANSPORT_BAD_ARG;
  }

  return ExchangeOnce(timeout_ms, 1U);
}

MPS_TransportResult_t MPS_Transport_SendOtaChunkBlocking(
    const MPS_Frame_t *frame, uint32_t timeout_ms)
{
  return MPS_Transport_SendFrameBlocking(frame, timeout_ms);
}

MPS_TransportResult_t MPS_Transport_TrySendTopic(const MPS_Frame_t *frame)
{
  return MPS_Transport_SendFrameBlocking(frame,
                                         MPS_TRANSPORT_SPI_DMA_TX_TIMEOUT_MS);
}

uint8_t MPS_Transport_HasPendingTx(void)
{
  return s_pending_tx_valid;
}

const MPS_TransportStats_t *MPS_Transport_GetStats(void)
{
  return &s_stats;
}

void MPS_Transport_GetDebugStats(MPS_TransportDebugStats_t *stats)
{
  uint32_t rx_queue_current = 0U;

  if (stats == NULL) {
    return;
  }

  if (s_rx_queue != NULL) {
    rx_queue_current = (uint32_t)uxQueueMessagesWaiting(s_rx_queue);
  }

  memset(stats, 0, sizeof(*stats));
  stats->state = s_state;
  stats->last_error = s_last_error_event != NULL
                          ? (MPS_TransportResult_t)s_last_error_result
                          : MPS_TRANSPORT_OK;
  stats->last_error_event = s_last_error_event;
  stats->last_error_tick = s_last_error_tick;
  stats->last_local_tx_seq = s_last_local_tx_seq;
  stats->pending_tx_seq = (s_pending_tx_valid != 0U) ? s_pending_tx_seq : 0U;
  stats->last_peer_tx_seq = s_peer_header.tx_seq;
  stats->last_peer_ack_seq = s_peer_header.rx_ack_seq;
  stats->last_committed_peer_seq = s_last_committed_peer_seq;
  stats->next_tx_seq = s_next_tx_seq;
  stats->rx_queue_current = rx_queue_current;
  stats->rx_queue_high_water = s_rx_queue_high_water;
  stats->rx_queue_depth = MPS_TRANSPORT_RX_QUEUE_DEPTH;
  stats->retry_count = s_stats.tx_retries;
  stats->recovery_count = s_stats.bus_recoveries;
  stats->pending_tx_valid = s_pending_tx_valid;
  stats->pending_tx_transmitted = s_pending_tx_transmitted;
  stats->ack_dirty = s_ack_dirty;
}

void MPS_Transport_SetLogEnabled(uint8_t enabled)
{
  s_log_enabled = (enabled != 0U) ? 1U : 0U;
}

void MPS_Transport_ToggleLog(void)
{
  s_log_enabled = (s_log_enabled == 0U) ? 1U : 0U;
}

uint8_t MPS_Transport_IsLogEnabled(void)
{
  return s_log_enabled;
}

void MPS_Transport_DumpPins(const char *tag)
{
  if (s_log_enabled == 0U) {
    return;
  }

  xxx_print_log_f("[SPI][PIN] %s ack=%u int=%u req=%u ptx=%u ackdirty=%u\r\n",
                  (tag != NULL) ? tag : "-",
                  (unsigned int)IsAckAsserted(),
                  (unsigned int)MPS_Transport_IsIntAsserted(),
                  (unsigned int)IsReqAsserted(),
                  (unsigned int)s_pending_tx_valid,
                  (unsigned int)s_ack_dirty);
}

void MPS_Transport_DumpStats(void)
{
  MPS_TransportDebugStats_t debug_stats;

  if (s_log_enabled == 0U) {
    return;
  }

  MPS_Transport_GetDebugStats(&debug_stats);
  xxx_print_log_f("[SPI][STAT] hdr=%lu payload=%lu tx_ack=%lu rx=%lu retry=%lu\r\n",
                  (unsigned long)s_stats.header_exchanges,
                  (unsigned long)s_stats.payload_exchanges,
                  (unsigned long)s_stats.tx_acked,
                  (unsigned long)s_stats.rx_committed,
                  (unsigned long)s_stats.tx_retries);
  xxx_print_log_f("[SPI][STAT] hcrc=%lu pcrc=%lu timeout=%lu dma=%lu recover=%lu\r\n",
                  (unsigned long)s_stats.header_crc_errors,
                  (unsigned long)s_stats.payload_crc_errors,
                  (unsigned long)s_stats.timeout_errors,
                  (unsigned long)s_stats.dma_errors,
                  (unsigned long)s_stats.bus_recoveries);
  xxx_print_log_f("[SPI][STAT] err=%d:%s tx_seq=%u pending=%u peer_seq=%u peer_ack=%u rxq=%lu/%lu hw=%lu st=%u\r\n",
                  (int)debug_stats.last_error,
                  (debug_stats.last_error_event != NULL)
                      ? debug_stats.last_error_event
                      : "none",
                  (unsigned int)debug_stats.last_local_tx_seq,
                  (unsigned int)debug_stats.pending_tx_seq,
                  (unsigned int)debug_stats.last_peer_tx_seq,
                  (unsigned int)debug_stats.last_peer_ack_seq,
                  (unsigned long)debug_stats.rx_queue_current,
                  (unsigned long)debug_stats.rx_queue_depth,
                  (unsigned long)debug_stats.rx_queue_high_water,
                  (unsigned int)debug_stats.state);
}

void MPS_Transport_GetMemoryStats(MPS_TransportMemoryStats_t *stats)
{
  if (stats == NULL) {
    return;
  }

  memset(stats, 0, sizeof(*stats));
  stats->rx_queue_storage_bytes = (uint32_t)sizeof(s_rx_queue_storage);
  stats->rx_queue_item_bytes = (uint32_t)sizeof(MPS_Frame_t);
  stats->rx_queue_depth = MPS_TRANSPORT_RX_QUEUE_DEPTH;
  stats->rx_frame_bytes = (uint32_t)sizeof(g_transport_rx_frame);
  stats->dma_header_buffer_bytes =
      (uint32_t)(sizeof(s_header_tx_wire) + sizeof(s_header_rx_wire));
  stats->dma_payload_buffer_bytes =
      (uint32_t)(sizeof(s_payload_tx_wire) + sizeof(s_payload_rx_wire));
  stats->dma_pending_buffer_bytes = (uint32_t)sizeof(s_pending_tx_wire);
  stats->dma_total_bytes = stats->dma_header_buffer_bytes +
                           stats->dma_payload_buffer_bytes +
                           stats->dma_pending_buffer_bytes;
}

uint8_t MPS_Transport_IsIntAsserted(void)
{
  return (HAL_GPIO_ReadPin(SPI1_INT_GPIO_Port, SPI1_INT_Pin) == GPIO_PIN_SET)
             ? 1U
             : 0U;
}

void MPS_Transport_NotifyInt(void)
{
  s_int_flagged = 1U;
}

void MPS_Transport_NotifyNss(void)
{
  s_nss_flagged = 1U;
}

uint8_t MPS_Transport_ConsumeIntFlag(void)
{
  uint8_t was_set;

  taskENTER_CRITICAL();
  was_set = s_int_flagged;
  s_int_flagged = 0U;
  taskEXIT_CRITICAL();

  return was_set;
}

uint8_t MPS_Transport_ConsumeNssFlag(void)
{
  uint8_t was_set;

  taskENTER_CRITICAL();
  was_set = s_nss_flagged;
  s_nss_flagged = 0U;
  taskEXIT_CRITICAL();

  return was_set;
}

MPS_TransportResult_t MPS_Transport_ProcessInt(uint32_t timeout_ms)
{
  return MPS_Transport_Service(timeout_ms);
}

uint8_t MPS_Transport_ReceiveFrame(MPS_Frame_t *frame, uint32_t timeout_ms)
{
  TickType_t wait_ticks;

  if ((frame == NULL) || (s_rx_queue == NULL)) {
    return 0U;
  }

  wait_ticks = pdMS_TO_TICKS(timeout_ms);
  if ((timeout_ms != 0U) && (wait_ticks == 0U)) {
    wait_ticks = 1U;
  }

  if (xQueueReceive(s_rx_queue, frame, wait_ticks) != pdTRUE) {
    g_transport_rx_ready = (uxQueueMessagesWaiting(s_rx_queue) != 0U) ? 1U : 0U;
    return 0U;
  }

  if (frame != &g_transport_rx_frame) {
    memcpy(&g_transport_rx_frame, frame, sizeof(g_transport_rx_frame));
  }
  g_transport_rx_ready = 1U;
  return 1U;
}

SemaphoreHandle_t MPS_Transport_GetDmaSemaphore(void)
{
  return s_dma_sem;
}

void MPS_Transport_CreateDmaSemaphore(void)
{
  if (s_dma_sem != NULL) {
    return;
  }

  s_dma_sem = xSemaphoreCreateBinaryStatic(&s_dma_sem_buf);
  configASSERT(s_dma_sem != NULL);
}

static uint8_t QueuePendingTx(const MPS_Frame_t *frame)
{
  uint16_t wire_len = 0U;

  memset(s_pending_tx_wire, 0, sizeof(s_pending_tx_wire));
  if (MPS_Frame_Encode(frame,
                       s_pending_tx_wire,
                       (uint16_t)sizeof(s_pending_tx_wire),
                       &wire_len) == 0U) {
    return 0U;
  }

  s_pending_tx_wire_len = wire_len;
  s_pending_tx_payload_len = frame->payload_len;
  s_pending_tx_seq = s_next_tx_seq;
  s_last_local_tx_seq = s_pending_tx_seq;
  s_next_tx_seq = MPS_LinkSeq_Next(s_next_tx_seq);
  s_pending_tx_valid = 1U;
  s_pending_tx_transmitted = 0U;

  if (s_log_enabled != 0U) {
    xxx_print_log_f("[SPI][TX] seq=%u topic=%u type=%u payload=%u wire=%u\r\n",
                    (unsigned int)s_pending_tx_seq,
                    (unsigned int)frame->topic_id,
                    (unsigned int)frame->frame_type,
                    (unsigned int)frame->payload_len,
                    (unsigned int)s_pending_tx_wire_len);
  }
  return 1U;
}

static void ReleasePendingTx(void)
{
  uint16_t acked_seq = s_pending_tx_seq;

  s_pending_tx_valid = 0U;
  s_pending_tx_transmitted = 0U;
  s_pending_tx_wire_len = 0U;
  s_pending_tx_payload_len = 0U;
  s_session_reset_pending = 0U;
  s_stats.tx_acked++;

  if (s_log_enabled != 0U) {
    xxx_print_log_f("[SPI][ACK] tx_seq=%u\r\n", (unsigned int)acked_seq);
  }
}

static void CreateRxQueue(void)
{
  if (s_rx_queue != NULL) {
    return;
  }

  s_rx_queue = xQueueCreateStatic(MPS_TRANSPORT_RX_QUEUE_DEPTH,
                                  sizeof(MPS_Frame_t),
                                  s_rx_queue_storage,
                                  &s_rx_queue_buf);
  configASSERT(s_rx_queue != NULL);
}

static uint16_t GetRxQueueCredit(void)
{
  if (s_rx_queue == NULL) {
    return 0U;
  }

  return (uint16_t)uxQueueSpacesAvailable(s_rx_queue);
}

static uint8_t BuildLocalHeader(uint8_t offer_pending)
{
  memset(&s_local_header, 0, sizeof(s_local_header));
  s_local_header.magic = MPS_LINK_HEADER_MAGIC;
  s_local_header.version = MPS_PROTOCOL_VERSION;

  if ((offer_pending != 0U) && (s_pending_tx_valid != 0U)) {
    s_local_header.flags |= MPS_LINK_FLAG_HAS_TX;
    if (s_session_reset_pending != 0U) {
      s_local_header.flags |= MPS_LINK_FLAG_SESSION_RESET;
    }
    if (s_pending_tx_transmitted != 0U) {
      s_local_header.flags |= MPS_LINK_FLAG_RETRY;
      s_stats.tx_retries++;
    }
    s_local_header.tx_wire_len = s_pending_tx_wire_len;
    s_local_header.tx_payload_len = s_pending_tx_payload_len;
    s_local_header.tx_seq = s_pending_tx_seq;
  }

  if (s_have_committed_peer_seq != 0U) {
    s_local_header.rx_ack_seq = s_last_committed_peer_seq;
  }

  s_local_header.credit = GetRxQueueCredit();
  return MPS_LinkHeader_Encode(&s_local_header, s_header_tx_wire);
}

static void ApplyPeerSessionReset(const MPS_LinkHeader_t *header)
{
  if ((header->flags & MPS_LINK_FLAG_SESSION_RESET) == 0U) {
    return;
  }

  if (((header->flags & MPS_LINK_FLAG_HAS_TX) != 0U) &&
      ((header->flags & MPS_LINK_FLAG_RETRY) == 0U)) {
    s_last_committed_peer_seq = 0U;
    s_have_committed_peer_seq = 0U;
    s_ack_dirty = 0U;
  }
}

static MPS_TransportResult_t CommitPeerPayload(const MPS_LinkHeader_t *header)
{
  MPS_Frame_t peer_frame;

  if ((header == NULL) ||
      ((header->flags & MPS_LINK_FLAG_HAS_TX) == 0U)) {
    return MPS_TRANSPORT_OK;
  }

  if ((MPS_Frame_Decode(s_payload_rx_wire,
                        header->tx_wire_len,
                        &peer_frame) == 0U) ||
      (peer_frame.payload_len != header->tx_payload_len)) {
    s_stats.payload_crc_errors++;
    TransportLogError("payload_crc", MPS_TRANSPORT_BAD_FRAME_CRC);
    return MPS_TRANSPORT_BAD_FRAME_CRC;
  }

  if (MPS_LinkSeq_IsDuplicate(s_have_committed_peer_seq,
                              s_last_committed_peer_seq,
                              header->tx_seq) != 0U) {
    s_stats.rx_duplicates++;
    s_ack_dirty = 1U;
    if (s_log_enabled != 0U) {
      xxx_print_log_f("[SPI][RX] duplicate seq=%u\r\n",
                      (unsigned int)header->tx_seq);
    }
    return MPS_TRANSPORT_OK;
  }
  if (MPS_LinkSeq_IsExpected(s_have_committed_peer_seq,
                             s_last_committed_peer_seq,
                             header->tx_seq) == 0U) {
    s_stats.rx_sequence_errors++;
    s_ack_dirty = 1U;
    TransportLogError("seq_error", MPS_TRANSPORT_SEQUENCE_ERROR);
    return MPS_TRANSPORT_OK;
  }

  if ((s_rx_queue == NULL) ||
      (xQueueSend(s_rx_queue, &peer_frame, 0U) != pdTRUE)) {
    TransportLogError("rx_queue_full", MPS_TRANSPORT_RX_BUSY);
    return MPS_TRANSPORT_RX_BUSY;
  }
  UpdateRxQueueHighWater();

  memcpy(&g_transport_rx_frame, &peer_frame, sizeof(g_transport_rx_frame));
  g_transport_rx_ready = 1U;
  s_last_committed_peer_seq = header->tx_seq;
  s_have_committed_peer_seq = 1U;
  s_ack_dirty = 1U;
  s_stats.rx_committed++;

  if (s_log_enabled != 0U) {
    xxx_print_log_f("[SPI][RX] seq=%u topic=%u type=%u payload=%u\r\n",
                    (unsigned int)header->tx_seq,
                    (unsigned int)peer_frame.topic_id,
                    (unsigned int)peer_frame.frame_type,
                    (unsigned int)peer_frame.payload_len);
  }

  return MPS_TRANSPORT_OK;
}

static void UpdateRxQueueHighWater(void)
{
  uint32_t queued_count;

  if (s_rx_queue == NULL) {
    return;
  }

  queued_count = (uint32_t)uxQueueMessagesWaiting(s_rx_queue);
  if (queued_count > s_rx_queue_high_water) {
    s_rx_queue_high_water = queued_count;
  }
}

static MPS_TransportResult_t ExchangeOnce(uint32_t timeout_ms,
                                          uint8_t offer_pending)
{
  MPS_TransportResult_t result = MPS_TRANSPORT_OK;
  uint32_t payload_timeout_ms;
  uint16_t local_wire_len;
  uint16_t peer_wire_len;
  uint16_t total_wire_len;
  uint8_t local_has_tx;
  uint8_t peer_has_tx;
  uint8_t advertised_ack;
  uint8_t local_retry_acked;
  uint8_t peer_retry_acked;

  if (s_state != MPS_TRANSPORT_IDLE) {
    return MPS_TRANSPORT_BUSY;
  }
  if ((IsAckAsserted() != 0U) &&
      (WaitAckReleased(MPS_TRANSPORT_ACK_TIMEOUT_MS) == 0U)) {
    s_stats.timeout_errors++;
    s_stats.ack_release_timeout_errors++;
    TransportLogError("ack_release_before_header", MPS_TRANSPORT_TIMEOUT);
    RecoverBus();
    return MPS_TRANSPORT_TIMEOUT;
  }

  local_has_tx = ((offer_pending != 0U) && (s_pending_tx_valid != 0U))
                     ? 1U
                     : 0U;
  local_wire_len = (local_has_tx != 0U) ? s_pending_tx_wire_len : 0U;
  advertised_ack = s_ack_dirty;
  payload_timeout_ms =
      (timeout_ms > (UINT32_MAX - MPS_TRANSPORT_ACK_TIMEOUT_MS))
          ? UINT32_MAX
          : (timeout_ms + MPS_TRANSPORT_ACK_TIMEOUT_MS);

  memset(s_payload_tx_wire, 0, sizeof(s_payload_tx_wire));
  if (local_has_tx != 0U) {
    memcpy(s_payload_tx_wire, s_pending_tx_wire, local_wire_len);
  }
  if (BuildLocalHeader(offer_pending) == 0U) {
    return MPS_TRANSPORT_BAD_ARG;
  }

  ResetDmaFlags();
  s_state = MPS_TRANSPORT_HEADER_EXCH;
  if (DmaExchangeStart(s_header_tx_wire,
                       s_header_rx_wire,
                       MPS_LINK_HEADER_WIRE_SIZE) == 0U) {
    s_stats.dma_errors++;
    TransportLogError("header_dma_start", MPS_TRANSPORT_DMA_ERROR);
    RecoverBus();
    return MPS_TRANSPORT_DMA_ERROR;
  }
  ReqAssert();

  if (WaitDmaDone(MPS_TRANSPORT_HEADER_EXCH_TIMEOUT_MS) == 0U) {
    if (s_dma_error != 0U) {
      s_stats.dma_errors++;
      result = MPS_TRANSPORT_DMA_ERROR;
    } else {
      s_stats.timeout_errors++;
      s_stats.header_timeout_errors++;
      result = MPS_TRANSPORT_TIMEOUT;
    }
    TransportLogError("header_exchange", result);
    RecoverBus();
    return result;
  }

  if (IsAckAsserted() == 0U) {
    s_stats.timeout_errors++;
    s_stats.ack_assert_timeout_errors++;
    TransportLogError("ack_missing_after_header", MPS_TRANSPORT_TIMEOUT);
    RecoverBus();
    return MPS_TRANSPORT_TIMEOUT;
  }

  ReqRelease();
  s_stats.header_exchanges++;
  s_last_exchange_tick = HAL_GetTick();
  s_recovery_backoff = 0U;
  if (advertised_ack != 0U) {
    s_ack_dirty = 0U;
  }

  if ((MPS_LinkHeader_Decode(s_header_rx_wire, &s_peer_header) == 0U) ||
      (MPS_LinkHeader_IsValidOffer(&s_peer_header) == 0U)) {
    s_stats.header_crc_errors++;
    TransportLogError("bad_header", MPS_TRANSPORT_BAD_HEADER);
    RecoverBus();
    return MPS_TRANSPORT_BAD_HEADER;
  }
  ApplyPeerSessionReset(&s_peer_header);
  local_retry_acked = MPS_LinkHeader_RetryWasAcknowledged(
      &s_local_header, s_peer_header.rx_ack_seq);
  peer_retry_acked = MPS_LinkHeader_RetryWasAcknowledged(
      &s_peer_header, s_local_header.rx_ack_seq);

  if ((s_pending_tx_valid != 0U) &&
      (s_pending_tx_transmitted != 0U) &&
      (s_peer_header.rx_ack_seq != 0U) &&
      (s_peer_header.rx_ack_seq == s_pending_tx_seq)) {
    ReleasePendingTx();
  }

  if (local_retry_acked != 0U) {
    local_wire_len = 0U;
    memset(s_payload_tx_wire, 0, sizeof(s_payload_tx_wire));
  }

  peer_has_tx = (((s_peer_header.flags & MPS_LINK_FLAG_HAS_TX) != 0U) &&
                 (peer_retry_acked == 0U))
                    ? 1U
                    : 0U;
  peer_wire_len = (peer_has_tx != 0U) ? s_peer_header.tx_wire_len : 0U;
  total_wire_len = (local_wire_len > peer_wire_len)
                       ? local_wire_len
                       : peer_wire_len;

  if (total_wire_len == 0U) {
    if (WaitAckReleased(MPS_TRANSPORT_ACK_TIMEOUT_MS) == 0U) {
      s_stats.timeout_errors++;
      s_stats.ack_release_timeout_errors++;
      TransportLogError("ack_release_no_payload", MPS_TRANSPORT_TIMEOUT);
      RecoverBus();
      return MPS_TRANSPORT_TIMEOUT;
    }
    ResetDmaFlags();
    s_state = MPS_TRANSPORT_IDLE;
    return MPS_TRANSPORT_OK;
  }

  vTaskDelay(pdMS_TO_TICKS(MPS_TRANSPORT_REQ_PHASE_GAP_MS));

  if (IsAckAsserted() == 0U) {
    s_stats.timeout_errors++;
    s_stats.ack_assert_timeout_errors++;
    TransportLogError("ack_dropped_before_payload", MPS_TRANSPORT_TIMEOUT);
    RecoverBus();
    return MPS_TRANSPORT_TIMEOUT;
  }

  ResetDmaFlags();
  s_state = MPS_TRANSPORT_PAYLOAD_EXCH;
  if (DmaExchangeStart(s_payload_tx_wire,
                       s_payload_rx_wire,
                       total_wire_len) == 0U) {
    s_stats.dma_errors++;
    TransportLogError("payload_dma_start", MPS_TRANSPORT_DMA_ERROR);
    RecoverBus();
    return MPS_TRANSPORT_DMA_ERROR;
  }

  if ((local_has_tx != 0U) &&
      (local_retry_acked == 0U) &&
      (s_pending_tx_valid != 0U)) {
    s_pending_tx_transmitted = 1U;
  }
  ReqAssert();

  s_state = MPS_TRANSPORT_WAIT_ACK;
  if (WaitAckAsserted(MPS_TRANSPORT_ACK_TIMEOUT_MS) == 0U) {
    s_stats.timeout_errors++;
    s_stats.ack_assert_timeout_errors++;
    TransportLogError("ack_missing_payload", MPS_TRANSPORT_TIMEOUT);
    RecoverBus();
    return MPS_TRANSPORT_TIMEOUT;
  }

  s_state = MPS_TRANSPORT_PAYLOAD_EXCH;
  if (WaitDmaDone(payload_timeout_ms) == 0U) {
    if (s_dma_error != 0U) {
      s_stats.dma_errors++;
      result = MPS_TRANSPORT_DMA_ERROR;
    } else {
      s_stats.timeout_errors++;
      s_stats.payload_timeout_errors++;
      result = MPS_TRANSPORT_TIMEOUT;
    }
    TransportLogError("payload_exchange", result);
    RecoverBus();
    return result;
  }
  if (WaitSpiNotBusy(MPS_TRANSPORT_ACK_TIMEOUT_MS) == 0U) {
    s_stats.timeout_errors++;
    s_stats.payload_timeout_errors++;
    TransportLogError("spi_busy_after_payload", MPS_TRANSPORT_TIMEOUT);
    RecoverBus();
    return MPS_TRANSPORT_TIMEOUT;
  }
  ReqRelease();
  s_stats.payload_exchanges++;

  if (peer_retry_acked == 0U) {
    result = CommitPeerPayload(&s_peer_header);
  }

  if (WaitAckReleased(MPS_TRANSPORT_ACK_TIMEOUT_MS) == 0U) {
    s_stats.timeout_errors++;
    s_stats.ack_release_timeout_errors++;
    TransportLogError("ack_release_after_payload", MPS_TRANSPORT_TIMEOUT);
    RecoverBus();
    return MPS_TRANSPORT_TIMEOUT;
  }

  ResetDmaFlags();
  s_state = MPS_TRANSPORT_IDLE;
  return result;
}

static void TransportLogError(const char *event,
                              MPS_TransportResult_t result)
{
  uint32_t now;

  if (event == NULL) {
    return;
  }

  now = HAL_GetTick();
  s_last_error_event = event;
  s_last_error_result = result;
  s_last_error_tick = now;
  MPS_ErrorLog_Record(event, (int)result, now);
}

static uint8_t DmaExchangeStart(const uint8_t *tx_wire,
                                uint8_t *rx_wire,
                                uint16_t wire_len)
{
  if ((tx_wire == NULL) || (rx_wire == NULL) || (wire_len < 2U)) {
    return 0U;
  }

  while (__HAL_SPI_GET_FLAG(&hspi1, SPI_FLAG_RXNE)) {
    volatile uint32_t dummy = hspi1.Instance->DR;
    (void)dummy;
  }
  __HAL_SPI_CLEAR_OVRFLAG(&hspi1);

  if ((hspi1.Instance->CR1 & SPI_CR1_SPE) != SPI_CR1_SPE) {
    __HAL_SPI_ENABLE(&hspi1);
  }

  hspi1.ErrorCode = HAL_SPI_ERROR_NONE;
  hspi1.State = HAL_SPI_STATE_BUSY_TX_RX;
  hspi1.hdmarx->XferHalfCpltCallback = NULL;
  hspi1.hdmarx->XferCpltCallback = DmaRxCpltCallback;
  hspi1.hdmarx->XferErrorCallback = DmaErrorCallback;
  hspi1.hdmarx->XferAbortCallback = NULL;
  hspi1.hdmatx->XferHalfCpltCallback = NULL;
  hspi1.hdmatx->XferCpltCallback = NULL;
  hspi1.hdmatx->XferErrorCallback = DmaErrorCallback;
  hspi1.hdmatx->XferAbortCallback = NULL;

  if (HAL_DMA_Start_IT(hspi1.hdmarx,
                       (uint32_t)&hspi1.Instance->DR,
                       (uint32_t)rx_wire,
                       wire_len) != HAL_OK) {
    hspi1.State = HAL_SPI_STATE_READY;
    return 0U;
  }
  SET_BIT(hspi1.Instance->CR2, SPI_CR2_RXDMAEN);

  *(__IO uint8_t *)&hspi1.Instance->DR = tx_wire[0];
  if (HAL_DMA_Start_IT(hspi1.hdmatx,
                       (uint32_t)&tx_wire[1],
                       (uint32_t)&hspi1.Instance->DR,
                       (uint32_t)(wire_len - 1U)) != HAL_OK) {
    CLEAR_BIT(hspi1.Instance->CR2, SPI_CR2_RXDMAEN);
    (void)HAL_DMA_Abort(hspi1.hdmarx);
    hspi1.State = HAL_SPI_STATE_READY;
    return 0U;
  }
  SET_BIT(hspi1.Instance->CR2, SPI_CR2_TXDMAEN);

  __HAL_SPI_ENABLE_IT(&hspi1, SPI_IT_ERR);
  return 1U;
}

static uint8_t WaitAckAsserted(uint32_t timeout_ms)
{
  uint32_t start = HAL_GetTick();

  while (IsAckAsserted() == 0U) {
    if ((HAL_GetTick() - start) >= timeout_ms) {
      return 0U;
    }
    WaitPollDelay();
  }

  return 1U;
}

static uint8_t WaitAckReleased(uint32_t timeout_ms)
{
  uint32_t start = HAL_GetTick();

  while (IsAckAsserted() != 0U) {
    if ((HAL_GetTick() - start) >= timeout_ms) {
      return 0U;
    }
    WaitPollDelay();
  }

  return 1U;
}

static uint8_t WaitSpiNotBusy(uint32_t timeout_ms)
{
  uint32_t start = HAL_GetTick();

  while (__HAL_SPI_GET_FLAG(&hspi1, SPI_FLAG_BSY)) {
    if ((HAL_GetTick() - start) >= timeout_ms) {
      return 0U;
    }
    WaitPollDelay();
  }

  return 1U;
}

static void WaitPollDelay(void)
{
  if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
    vTaskDelay(1U);
  } else {
    HAL_Delay(1U);
  }
}

static uint8_t WaitDmaDone(uint32_t timeout_ms)
{
  TickType_t wait_ticks;

  if (s_dma_sem == NULL) {
    return 0U;
  }

  wait_ticks = pdMS_TO_TICKS(timeout_ms);
  if (wait_ticks == 0U) {
    wait_ticks = 1U;
  }

  if (xSemaphoreTake(s_dma_sem, wait_ticks) != pdTRUE) {
    return 0U;
  }
  return ((s_dma_done != 0U) && (s_dma_error == 0U)) ? 1U : 0U;
}

static void ResetDmaFlags(void)
{
  s_dma_done = 0U;
  s_dma_error = 0U;
  if (s_dma_sem != NULL) {
    while (xSemaphoreTake(s_dma_sem, 0U) == pdTRUE) {
    }
  }
}

static void RecoverBus(void)
{
  s_state = MPS_TRANSPORT_ERROR_RECOVERY;
  ReqRelease();
  (void)HAL_SPI_Abort(&hspi1);
  __HAL_SPI_CLEAR_OVRFLAG(&hspi1);
  (void)WaitAckReleased(MPS_TRANSPORT_ACK_TIMEOUT_MS);
  ResetDmaFlags();
  s_last_exchange_tick = HAL_GetTick();
  s_recovery_backoff = 1U;
  s_stats.bus_recoveries++;
  s_state = MPS_TRANSPORT_IDLE;
}

static void ReqAssert(void)
{
  HAL_GPIO_WritePin(SPI1_REQ_GPIO_Port, SPI1_REQ_Pin, GPIO_PIN_SET);
}

static void ReqRelease(void)
{
  HAL_GPIO_WritePin(SPI1_REQ_GPIO_Port, SPI1_REQ_Pin, GPIO_PIN_RESET);
}

static uint8_t IsAckAsserted(void)
{
  return (HAL_GPIO_ReadPin(SPI1_ACK_GPIO_Port, SPI1_ACK_Pin) == GPIO_PIN_SET)
             ? 1U
             : 0U;
}

static uint8_t IsReqAsserted(void)
{
  return (HAL_GPIO_ReadPin(SPI1_REQ_GPIO_Port, SPI1_REQ_Pin) == GPIO_PIN_SET)
             ? 1U
             : 0U;
}

void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *hspi)
{
  if ((hspi != NULL) && (hspi->Instance == SPI1)) {
    NotifyDmaDoneFromIsr(0U);
  }
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi)
{
  if ((hspi != NULL) && (hspi->Instance == SPI1)) {
    NotifyDmaDoneFromIsr(1U);
  }
}

static void NotifyDmaDoneFromIsr(uint8_t is_error)
{
  BaseType_t higher_priority_task_woken = pdFALSE;

  if (is_error != 0U) {
    s_dma_error = 1U;
  } else {
    s_dma_done = 1U;
  }

  if (s_dma_sem != NULL) {
    xSemaphoreGiveFromISR(s_dma_sem, &higher_priority_task_woken);
    portYIELD_FROM_ISR(higher_priority_task_woken);
  }
}

static void DmaRxCpltCallback(DMA_HandleTypeDef *hdma)
{
  (void)hdma;
  CLEAR_BIT(hspi1.Instance->CR2, SPI_CR2_TXDMAEN | SPI_CR2_RXDMAEN);
  hspi1.RxXferCount = 0U;
  hspi1.TxXferCount = 0U;
  hspi1.State = HAL_SPI_STATE_READY;
  NotifyDmaDoneFromIsr(0U);
}

static void DmaErrorCallback(DMA_HandleTypeDef *hdma)
{
  (void)hdma;
  CLEAR_BIT(hspi1.Instance->CR2, SPI_CR2_TXDMAEN | SPI_CR2_RXDMAEN);
  hspi1.State = HAL_SPI_STATE_READY;
  SET_BIT(hspi1.ErrorCode, HAL_SPI_ERROR_DMA);
  NotifyDmaDoneFromIsr(1U);
}
