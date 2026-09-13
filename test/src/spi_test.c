#include "spi_test.h"
#include "mps_api_platform.h"
#include "mps_transport.h"
#include "mps_protocol.h"
#include "mps_ota_flash_storage.h"
#include "mps_ota_receiver.h"
#include "mps_ota_storage.h"
#include "mps_ota_topic_adapter.h"
#include "mps_topic.h"
#include "usart_log.h"
#include "usart.h"
#include <string.h>
#include <stdarg.h>
#include <stdio.h>
#include "main.h"
#include "spi.h"

/* ================================================================
 * Helpers
 * ================================================================ */

static MPS_Frame_t BuildTestFrame(uint16_t topic_id, uint16_t payload_len)
{
    MPS_Frame_t f;
    memset(&f, 0, sizeof(f));
    f.magic_word = MPS_MAGIC_WORD;
    f.version = MPS_PROTOCOL_VERSION;
    f.frame_type = MPS_FRAME_TYPE_TOPIC_NORMAL;
    f.topic_id = topic_id;
    f.payload_len = payload_len;
    for (uint16_t i = 0U; i < payload_len; i++) {
        f.payload[i] = (uint8_t)(i & 0xFFU);
    }
    f.crc16 = 0x0000U;
    f.reserved_pad = 0x0000U;
    return f;
}

static void FillFrame(MPS_Frame_t *frame, uint16_t seq)
{
    if (frame == NULL) return;
    memset(frame, 0, sizeof(*frame));
    frame->magic_word = MPS_MAGIC_WORD;
    frame->version = MPS_PROTOCOL_VERSION;
    frame->frame_type = MPS_FRAME_TYPE_TOPIC_NORMAL;
    frame->topic_id = 0x0001U;
    frame->payload_len = MPS_FRAME_PAYLOAD_SIZE;
    for (uint16_t i = 0U; i < MPS_FRAME_PAYLOAD_SIZE; i++) {
        frame->payload[i] = (uint8_t)(i ^ seq ^ 0xA5U);
    }
    frame->crc16 = 0x0000U;
    frame->reserved_pad = 0x0000U;
}

static void SmokePrintBlocking(const char *format, ...)
{
    char buffer[96];
    va_list args;
    int len;

    if (format == NULL) {
        return;
    }

    va_start(args, format);
    len = vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    if (len <= 0) {
        return;
    }
    if (len >= (int)sizeof(buffer)) {
        len = (int)sizeof(buffer) - 1;
    }

    (void)HAL_UART_Transmit(&huart1,
                            (uint8_t *)buffer,
                            (uint16_t)len,
                            1000U);
}

#define MPS_TEST_OTA_IMAGE_SIZE (4096U)
#define MPS_TEST_OTA_CHUNK_SIZE (32U)

static uint8_t s_ota_topic_flash_image[MPS_TEST_OTA_IMAGE_SIZE];
static uint8_t s_ota_topic_flash_readback[MPS_TEST_OTA_IMAGE_SIZE];

static void OtaTopicFlashFillImage(void)
{
    for (uint32_t i = 0U; i < MPS_TEST_OTA_IMAGE_SIZE; i++) {
        s_ota_topic_flash_image[i] = (uint8_t)((i * 19U + 5U) & 0xFFU);
    }
}

static void OtaTopicFlashBuildFrame(MPS_Frame_t *frame,
                                    uint16_t topic_id,
                                    uint8_t frame_type,
                                    const void *payload,
                                    uint16_t payload_len)
{
    if (frame == NULL) {
        return;
    }

    memset(frame, 0, sizeof(*frame));
    frame->magic_word = MPS_MAGIC_WORD;
    frame->version = MPS_PROTOCOL_VERSION;
    frame->topic_id = topic_id;
    frame->frame_type = frame_type;
    frame->payload_len = payload_len;
    if ((payload != NULL) && (payload_len != 0U)) {
        memcpy(frame->payload, payload, payload_len);
    }
}

static int OtaTopicFlashCheckStatus(uint32_t expected_offset,
                                    uint16_t expected_status,
                                    uint16_t expected_error)
{
    MPS_OtaReceiverStatus_t status = MPS_OtaReceiver_GetStatus();

    if ((status.next_offset != expected_offset) ||
        (status.status != expected_status) ||
        (status.error != expected_error)) {
        SmokePrintBlocking("[MPS][OTA][TOPIC] status mismatch off=%lu/%lu st=%u/%u err=%u/%u\r\n",
                           (unsigned long)status.next_offset,
                           (unsigned long)expected_offset,
                           (unsigned int)status.status,
                           (unsigned int)expected_status,
                           (unsigned int)status.error,
                           (unsigned int)expected_error);
        return -1;
    }

    return 0;
}

static int OtaTopicFlashSendFrame(MPS_Frame_t *frame,
                                  MPS_OtaTopicAdapterResult_t expected_result,
                                  uint32_t expected_offset)
{
    MPS_OtaTopicAdapterResult_t result;

    result = MPS_OtaTopicAdapter_HandleFrame(frame);
    if (result != expected_result) {
        SmokePrintBlocking("[MPS][OTA][TOPIC] adapter result=%d expected=%d\r\n",
                           (int)result,
                           (int)expected_result);
        return -1;
    }

    return OtaTopicFlashCheckStatus(expected_offset,
                                    MPS_ACK_STATUS_OK,
                                    MPS_ACK_ERROR_NONE);
}

static int OtaTopicFlashVerifyStorage(uint32_t expected_crc32)
{
    uint32_t crc32 = 0U;

    if (MPS_OtaStorage_Read(0U,
                            s_ota_topic_flash_readback,
                            sizeof(s_ota_topic_flash_readback)) !=
        MPS_OTA_STORAGE_OK) {
        SmokePrintBlocking("[MPS][OTA][TOPIC] readback failed\r\n");
        return -1;
    }

    if (memcmp(s_ota_topic_flash_readback,
               s_ota_topic_flash_image,
               sizeof(s_ota_topic_flash_image)) != 0) {
        SmokePrintBlocking("[MPS][OTA][TOPIC] readback mismatch\r\n");
        return -1;
    }

    if (MPS_OtaStorage_Crc32(0U, MPS_TEST_OTA_IMAGE_SIZE, &crc32) !=
        MPS_OTA_STORAGE_OK) {
        SmokePrintBlocking("[MPS][OTA][TOPIC] storage crc read failed\r\n");
        return -1;
    }

    if (crc32 != expected_crc32) {
        SmokePrintBlocking("[MPS][OTA][TOPIC] crc mismatch got=0x%08lX exp=0x%08lX\r\n",
                           (unsigned long)crc32,
                           (unsigned long)expected_crc32);
        return -1;
    }

    return 0;
}

static int OtaTopicFlashRun4KB(void)
{
    MPS_Frame_t frame;
    MPS_OtaStartPayload_t start;
    MPS_OtaFinishPayload_t finish;
    uint8_t chunk_payload[sizeof(MPS_OtaChunkHeader_t) +
                          MPS_TEST_OTA_CHUNK_SIZE];
    uint32_t image_crc32;
    uint32_t offset;

    MPS_ApiPlatform_Init();
    MPS_OtaTopicAdapter_Init();
    OtaTopicFlashFillImage();
    image_crc32 = MPS_OtaReceiver_Crc32(s_ota_topic_flash_image,
                                        MPS_TEST_OTA_IMAGE_SIZE);

    memset(&start, 0, sizeof(start));
    start.cmd = MPS_OTA_CMD_BEGIN;
    start.chunk_size = MPS_TEST_OTA_CHUNK_SIZE;
    start.image_size = MPS_TEST_OTA_IMAGE_SIZE;
    start.image_crc32 = image_crc32;
    start.image_version = 1U;

    OtaTopicFlashBuildFrame(&frame,
                            MPS_TOPIC_OTA_CTRL,
                            MPS_FRAME_TYPE_OTA_CTRL,
                            &start,
                            sizeof(start));
    if (OtaTopicFlashSendFrame(&frame,
                               MPS_OTA_TOPIC_ADAPTER_OK,
                               0U) != 0) {
        return -1;
    }

    for (offset = 0U; offset < MPS_TEST_OTA_IMAGE_SIZE;
         offset += MPS_TEST_OTA_CHUNK_SIZE) {
        MPS_OtaChunkHeader_t *header =
            (MPS_OtaChunkHeader_t *)chunk_payload;
        uint8_t *data = &chunk_payload[sizeof(MPS_OtaChunkHeader_t)];

        memset(chunk_payload, 0, sizeof(chunk_payload));
        header->offset = offset;
        header->chunk_len = MPS_TEST_OTA_CHUNK_SIZE;
        memcpy(data,
               &s_ota_topic_flash_image[offset],
               MPS_TEST_OTA_CHUNK_SIZE);
        header->chunk_crc16 = MPS_Crc16Ccitt(data, MPS_TEST_OTA_CHUNK_SIZE);

        OtaTopicFlashBuildFrame(&frame,
                                MPS_TOPIC_OTA_CHUNK,
                                MPS_FRAME_TYPE_OTA_CHUNK,
                                chunk_payload,
                                (uint16_t)sizeof(chunk_payload));
        if (OtaTopicFlashSendFrame(&frame,
                                   MPS_OTA_TOPIC_ADAPTER_OK,
                                   offset + MPS_TEST_OTA_CHUNK_SIZE) != 0) {
            return -1;
        }
    }

    memset(&finish, 0, sizeof(finish));
    finish.cmd = MPS_OTA_CMD_END;
    finish.total_crc32 = image_crc32;
    OtaTopicFlashBuildFrame(&frame,
                            MPS_TOPIC_OTA_CTRL,
                            MPS_FRAME_TYPE_OTA_CTRL,
                            &finish,
                            sizeof(finish));
    if (OtaTopicFlashSendFrame(&frame,
                               MPS_OTA_TOPIC_ADAPTER_OK,
                               MPS_TEST_OTA_IMAGE_SIZE) != 0) {
        return -1;
    }

    return OtaTopicFlashVerifyStorage(image_crc32);
}

/* ================================================================
 * MPS_Test_GPIOWiggle — verify handshake pin connectivity
 *
 * Scope setup:
 *   CH1 -> NSS  (PA4)  SoC-driven frame boundary (input to MCU)
 *   CH2 → REQ  (PC4)  MCU transmit request, active high
 *   CH3 → ACK  (PC5)  SoC ready (input, externally pulled)
 *   CH4 → INT  (PB1)  SoC transmit request (input)
 *
 * Toggles REQ at 1 Hz. Reads ACK/INT/NSS and lights
 * BUG_LED (PF9) if any input is high.
 * NOTE: PA4 is now SPI1 hardware NSS input, driven by SoC Master.
 * ================================================================ */
void MPS_Test_GPIOWiggle(void)
{
    while (1) {
        /* REQ pulse: high 500ms, low 500ms */
        HAL_GPIO_WritePin(SPI1_REQ_GPIO_Port, SPI1_REQ_Pin, GPIO_PIN_SET);
        HAL_Delay(500);
        HAL_GPIO_WritePin(SPI1_REQ_GPIO_Port, SPI1_REQ_Pin, GPIO_PIN_RESET);
        HAL_Delay(500);

        /* Sample inputs, light LED if peer is signalling */
        GPIO_PinState ack  = HAL_GPIO_ReadPin(SPI1_ACK_GPIO_Port, SPI1_ACK_Pin);
        GPIO_PinState int_ = HAL_GPIO_ReadPin(SPI1_INT_GPIO_Port, SPI1_INT_Pin);
        GPIO_PinState nss  = HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_4);
        HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin,
            (ack == GPIO_PIN_SET || int_ == GPIO_PIN_SET || nss == GPIO_PIN_RESET)
                ? GPIO_PIN_SET : GPIO_PIN_RESET);
    }
}

/* ================================================================
 * MPS_Test_SPIPattern — MASTER-ONLY: MCU generates SCK to send
 * patterns. Does NOT work in SPI Slave mode (MCU cannot provide
 * SCK). Use only with SPI_MODE_MASTER configuration.
 *
 * Scope setup:
 *   CH1 → SCK  (PA5)  SPI clock (MCU-driven in Master mode)
 *   CH2 → MOSI (PA7)  data from MCU
 *   CH3 -> NSS  (PA4)  SPI1 hardware frame boundary
 *
 * Patterns: 0x55, 0xAA, 0x00, 0xFF, 0xF0, 0x0F
 * ================================================================ */
void MPS_Test_SPIPattern(void)
{
    /* Burst buffer: 256 bytes of 0x55 = alternating 0/1 bits, easy to spot */
    static uint8_t tx_buf[256];
    static uint8_t rx_buf[256];
    static uint8_t initialized;
    HAL_StatusTypeDef st;

    /* NOTE: This test uses HAL_SPI_TransmitReceive which requires MCU
     * to be SPI Master (generates SCK). In Slave mode, SoC must provide
     * SCK — use MPS_Test_TransportHandshake instead. */
    if (initialized == 0U) {
        memset(tx_buf, 0x55, sizeof(tx_buf));
        initialized = 1U;
    }

    while (1) {
        /* LED on during transfer; PA4 NSS is driven by the SoC in slave mode. */
        HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_RESET);
        HAL_Delay(5);

        st = HAL_SPI_TransmitReceive(&hspi1, tx_buf, rx_buf,
                                     sizeof(tx_buf), 500U);

        HAL_Delay(5);

        /* LED off after transfer. Blink 3x fast if error. */
        if (st != HAL_OK) {
            for (uint8_t b = 0U; b < 3U; b++) {
                HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_RESET);
                HAL_Delay(100);
                HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_SET);
                HAL_Delay(100);
            }
        } else {
            HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_SET);
        }

        HAL_Delay(1000);
    }
}

/* ================================================================
 * MPS_Test_TransportHandshake — single-shot transport send
 *
 * Scope setup (single-shot / normal trigger):
 *   CH1 -> NSS  (PA4)  trigger on falling edge
 *   CH2 → REQ  (PC4)
 *   CH3 → SCK  (PA5)
 *   CH4 → MOSI (PA7)
 *
 * Calls MPS_Transport_SendFrameBlocking once every 2 seconds.
 * Without a peer, the handshake will time out after ACK wait,
 * but the initial sequence (NSS↓, REQ↑, 4-byte header exchange)
 * is clearly visible on the scope.
 *
 * With a peer connected, the transport should complete normally.
 * LED gives result feedback: quick flash = OK, long flash = error.
 * ================================================================ */
void MPS_Test_TransportHandshake(void)
{
    MPS_TransportResult_t r;
    MPS_Frame_t frame = BuildTestFrame(0x0042U, 64U);

    r = MPS_Transport_Init();
    if (r != MPS_TRANSPORT_OK) { Error_Handler(); }

    while (1) {
        HAL_Delay(2000);

        r = MPS_Transport_SendFrameBlocking(&frame, 100U);

        if (r == MPS_TRANSPORT_OK) {
            /* Quick pulse: success */
            HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_SET);
            HAL_Delay(50);
            HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_RESET);
        } else {
            /* Long pulse: error / timeout */
            HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_SET);
            HAL_Delay(500);
            HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_RESET);
        }
    }
}

/* ================================================================
 * MPS_Test_TransportLoop — continuous transport send loop
 *
 * Scope setup (auto / roll mode):
 *   Same channel assignments as TransportHandshake.
 *
 * Repeatedly sends frames via MPS_Transport_SendFrameBlocking
 * using full-size payload. Error handling with backoff prevents
 * lockup on persistent failures.
 * ================================================================ */

#define MPS_TEST_MAX_CONSECUTIVE_ERRORS 3U
#define MPS_TEST_ERROR_BACKOFF_MS       2000U
#define MPS_TEST_FRAME_PERIOD_MS        2000U

void MPS_Test_TransportLoop(void)
{
    static MPS_Frame_t tx_frame __attribute__((aligned(4)));
    MPS_TransportResult_t result;
    uint16_t seq = 0U;
    uint8_t consecutive_errors = 0U;

    result = MPS_Transport_Init();
    if (result != MPS_TRANSPORT_OK) { Error_Handler(); }

    while (1) {
        FillFrame(&tx_frame, seq);

        result = MPS_Transport_SendFrameBlocking(&tx_frame,
                                                  MPS_TRANSPORT_SPI_DMA_TX_TIMEOUT_MS);
        if (result == MPS_TRANSPORT_OK) {
            consecutive_errors = 0U;
            seq++;
            /* BUG_LED active-low: RESET = on, 20ms pulse */
            HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_RESET);
            HAL_Delay(20);
            HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_SET);
            HAL_Delay(MPS_TEST_FRAME_PERIOD_MS);
        } else {
            consecutive_errors++;
            /* Blink 3x on error */
            for (uint8_t i = 0U; i < 3U; i++) {
                HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_RESET);
                HAL_Delay(100);
                HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_SET);
                HAL_Delay(100);
            }
            if (consecutive_errors >= MPS_TEST_MAX_CONSECUTIVE_ERRORS) {
                consecutive_errors = 0U;
            }
            HAL_Delay(MPS_TEST_ERROR_BACKOFF_MS);
        }
    }
}

void MPS_Test_OtaFlashStorageSmoke(void)
{
    MPS_OtaStorageResult_t result;

    SmokePrintBlocking("[MPS][OTA][FLASH] smoke start\r\n");
    result = MPS_OtaFlashStorage_SmokeTest();
    if (result == MPS_OTA_STORAGE_OK) {
        SmokePrintBlocking("[MPS][OTA][FLASH] smoke PASS\r\n");
        while (1) {
            HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_RESET);
            HAL_Delay(50);
            HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_SET);
            HAL_Delay(950);
        }
    }

    SmokePrintBlocking("[MPS][OTA][FLASH] smoke FAIL result=%d\r\n", (int)result);
    while (1) {
        HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_RESET);
        HAL_Delay(100);
        HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_SET);
        HAL_Delay(100);
    }
}

void MPS_Test_OtaTopicFlash4KB(void)
{
    int result;

    SmokePrintBlocking("[MPS][OTA][TOPIC] 4KB flash start\r\n");
    result = OtaTopicFlashRun4KB();
    if (result == 0) {
        SmokePrintBlocking("[MPS][OTA][TOPIC] 4KB flash PASS\r\n");
        while (1) {
            HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_RESET);
            HAL_Delay(50);
            HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_SET);
            HAL_Delay(950);
        }
    }

    SmokePrintBlocking("[MPS][OTA][TOPIC] 4KB flash FAIL\r\n");
    while (1) {
        HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_RESET);
        HAL_Delay(100);
        HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_SET);
        HAL_Delay(100);
    }
}
