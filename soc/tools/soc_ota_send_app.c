#define _DEFAULT_SOURCE

#include "soc_ota_send_app.h"

#include "mem_pool.h"
#include "mps_api_platform.h"
#include "mps_ota_receiver.h"
#include "mps_ota_storage.h"
#include "mps_ota_topic_adapter.h"
#include "mps_protocol.h"
#include "mps_topic.h"
#include "mps_tx_queue.h"
#include "soc_mps_pubsub.h"

#include <errno.h>
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef SOC_OTA_SEND_APP_ENABLE_SPI_GPIO
#define SOC_OTA_SEND_APP_ENABLE_SPI_GPIO 0
#endif

#if SOC_OTA_SEND_APP_ENABLE_SPI_GPIO != 0
#include "soc_mps_link_linux.h"
#endif

typedef struct {
  SocOtaSendAppReport_t *report;
  uint8_t initialized;
} LoopbackPlatform_t;

static MemPool_t s_tx_pool;
static LoopbackPlatform_t s_loopback_platform;

static SocOtaSendAppResult_t load_image(const SocOtaSendAppConfig_t *config,
                                        uint8_t **image,
                                        uint32_t *image_size,
                                        uint32_t *image_crc32);
static SocOtaSendAppResult_t init_runtime(
    const SocOtaSendAppConfig_t *config,
    SocOtaSendAppReport_t *report);
static SocOtaSendAppResult_t run_loopback_transport(
    const SocOtaSendAppConfig_t *config,
    SocOtaSendAppReport_t *report);
static SocOtaSendAppResult_t run_spi_gpio_transport(
    const SocOtaSendAppConfig_t *config,
    SocOtaSendAppReport_t *report);
static SocOtaSendAppResult_t build_frame_from_soc_item(
    const MPS_TxQueueItem_t *item,
    MPS_Frame_t *frame);
static SocOtaSendAppResult_t encode_decode_for_loopback(
    const MPS_Frame_t *tx_frame,
    MPS_Frame_t *rx_frame,
    SocOtaSendAppReport_t *report);
#ifndef SOC_OTA_SEND_APP_NO_MAIN
static void print_report(const SocOtaSendAppReport_t *report);
static void print_usage(const char *program);
#endif

int MPS_ApiPlatformPublish(const MPS_ApiTopicRoute_t *route,
                           const void *data,
                           size_t len)
{
  SocMpsPubSubStatus_t status;

  if ((s_loopback_platform.initialized == 0U) || (route == NULL) ||
      ((data == NULL) && (len != 0U))) {
    return MPS_API_ERR_BAD_ARG;
  }

  if ((route->topic_id != MPS_TOPIC_OTA_STATUS) ||
      (route->frame_type != MPS_FRAME_TYPE_TOPIC_NORMAL) ||
      (len != sizeof(MPS_OtaStatusPayload_t))) {
    return MPS_API_ERR_BACKEND;
  }

  status = soc_dispatch_rx(route->topic_id, route->frame_type, data, len);
  if (status != SOC_MPS_PUBSUB_OK) {
    return MPS_API_ERR_BACKEND;
  }

  if (s_loopback_platform.report != NULL) {
    s_loopback_platform.report->status_frames_from_mcu++;
  }

  return MPS_API_OK;
}

int MPS_ApiPlatformSubscribe(const MPS_ApiTopicRoute_t *route,
                             MPS_SubscribeCallback_t callback,
                             void *user)
{
  (void)route;
  (void)callback;
  (void)user;
  return MPS_API_ERR_BACKEND;
}

void soc_ota_send_app_config_defaults(SocOtaSendAppConfig_t *config)
{
  if (config == NULL) {
    return;
  }

  (void)memset(config, 0, sizeof(*config));
  config->transport = SOC_OTA_SEND_APP_TRANSPORT_SPI_GPIO;
  config->chunk_size = SOC_MPS_OTA_DEFAULT_CHUNK_SIZE;
  config->image_version = 1U;
  config->max_image_size = SOC_OTA_SEND_APP_DEFAULT_MAX_IMAGE_SIZE;
  config->max_steps = SOC_OTA_SEND_APP_DEFAULT_MAX_STEPS;
  config->spi_device = "/dev/spidev2.0";
  config->spi_speed_hz = SOC_OTA_SEND_APP_DEFAULT_SPEED_HZ;
  config->spi_mode = 0U;
}

SocOtaSendAppResult_t soc_ota_send_app_run(
    const SocOtaSendAppConfig_t *config,
    SocOtaSendAppReport_t *report)
{
  SocOtaSendAppResult_t result;
  uint8_t *image = NULL;
  uint32_t image_size = 0U;
  uint32_t image_crc32 = 0U;

  if ((config == NULL) || (report == NULL) || (config->image_path == NULL) ||
      (config->image_path[0] == '\0') || (config->chunk_size == 0U) ||
      (config->max_image_size == 0U) || (config->max_steps == 0U)) {
    return SOC_OTA_SEND_APP_ERR_BAD_ARG;
  }

  (void)memset(report, 0, sizeof(*report));

  result = load_image(config, &image, &image_size, &image_crc32);
  if (result != SOC_OTA_SEND_APP_OK) {
    free(image);
    return result;
  }

  report->image_size = image_size;
  report->image_crc32 = image_crc32;

  result = init_runtime(config, report);
  if (result == SOC_OTA_SEND_APP_OK) {
    if (soc_mps_ota_start(image,
                          image_size,
                          config->chunk_size,
                          config->image_version) != SOC_MPS_OTA_OK) {
      result = SOC_OTA_SEND_APP_ERR_INIT;
    }
  }

  if (result == SOC_OTA_SEND_APP_OK) {
    if (config->transport == SOC_OTA_SEND_APP_TRANSPORT_LOOPBACK) {
      result = run_loopback_transport(config, report);
    } else {
      result = run_spi_gpio_transport(config, report);
    }
  }

  if (result == SOC_OTA_SEND_APP_OK) {
    const SocMpsOtaStats_t *stats = soc_mps_ota_stats();
    if (stats != NULL) {
      report->ota_stats = *stats;
    }
  }

  free(image);
  return result;
}

const char *soc_ota_send_app_result_string(SocOtaSendAppResult_t result)
{
  switch (result) {
  case SOC_OTA_SEND_APP_OK:
    return "OK";
  case SOC_OTA_SEND_APP_ERR_BAD_ARG:
    return "bad argument";
  case SOC_OTA_SEND_APP_ERR_FILE:
    return "file error";
  case SOC_OTA_SEND_APP_ERR_TOO_LARGE:
    return "image too large";
  case SOC_OTA_SEND_APP_ERR_INIT:
    return "initialization failed";
  case SOC_OTA_SEND_APP_ERR_TRANSPORT:
    return "transport failed";
  case SOC_OTA_SEND_APP_ERR_TIMEOUT:
    return "transfer timeout";
  case SOC_OTA_SEND_APP_ERR_OTA_FAILED:
    return "OTA state failed";
  case SOC_OTA_SEND_APP_ERR_NO_MEMORY:
    return "out of memory";
  default:
    return "unknown error";
  }
}

static SocOtaSendAppResult_t load_image(const SocOtaSendAppConfig_t *config,
                                        uint8_t **image,
                                        uint32_t *image_size,
                                        uint32_t *image_crc32)
{
  SocMpsOtaResult_t load_result;

  if ((config == NULL) || (image == NULL) || (image_size == NULL) ||
      (image_crc32 == NULL)) {
    return SOC_OTA_SEND_APP_ERR_BAD_ARG;
  }

  *image = (uint8_t *)malloc(config->max_image_size);
  if (*image == NULL) {
    return SOC_OTA_SEND_APP_ERR_NO_MEMORY;
  }

  load_result = soc_mps_ota_load_file(config->image_path,
                                      *image,
                                      config->max_image_size,
                                      image_size,
                                      image_crc32);
  if (load_result == SOC_MPS_OTA_ERR_TOO_LARGE) {
    return SOC_OTA_SEND_APP_ERR_TOO_LARGE;
  }
  if (load_result != SOC_MPS_OTA_OK) {
    return SOC_OTA_SEND_APP_ERR_FILE;
  }
  if (*image_size == 0U) {
    return SOC_OTA_SEND_APP_ERR_FILE;
  }

  return SOC_OTA_SEND_APP_OK;
}

static SocOtaSendAppResult_t init_runtime(
    const SocOtaSendAppConfig_t *config,
    SocOtaSendAppReport_t *report)
{
  (void)config;

  mps_init(&s_tx_pool);
  if (soc_mps_pubsub_init(&s_tx_pool) != SOC_MPS_PUBSUB_OK) {
    return SOC_OTA_SEND_APP_ERR_INIT;
  }
  if (soc_mps_ota_init() != SOC_MPS_OTA_OK) {
    return SOC_OTA_SEND_APP_ERR_INIT;
  }

  s_loopback_platform.report = report;
  s_loopback_platform.initialized = 1U;
  if (config->transport == SOC_OTA_SEND_APP_TRANSPORT_LOOPBACK) {
    MPS_OtaTopicAdapter_Init();
  }

  return SOC_OTA_SEND_APP_OK;
}

static SocOtaSendAppResult_t run_loopback_transport(
    const SocOtaSendAppConfig_t *config,
    SocOtaSendAppReport_t *report)
{
  uint32_t step;

  for (step = 0U; step < config->max_steps; step++) {
    MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
    MPS_Frame_t tx_frame;
    MPS_Frame_t rx_frame;
    MPS_OtaTopicAdapterResult_t adapter_result;
    SocOtaSendAppResult_t result;

    if (soc_mps_ota_state() == SOC_MPS_OTA_STATE_DONE) {
      const SocMpsOtaStats_t *stats = soc_mps_ota_stats();
      if (stats != NULL) {
        report->ota_stats = *stats;
      }
      return SOC_OTA_SEND_APP_OK;
    }
    if (soc_mps_ota_state() == SOC_MPS_OTA_STATE_FAILED) {
      return SOC_OTA_SEND_APP_ERR_OTA_FAILED;
    }

    if (soc_tx_dequeue_next(&item) != SOC_MPS_PUBSUB_OK) {
      return SOC_OTA_SEND_APP_ERR_TIMEOUT;
    }

    result = build_frame_from_soc_item(&item, &tx_frame);
    if (result == SOC_OTA_SEND_APP_OK) {
      result = encode_decode_for_loopback(&tx_frame, &rx_frame, report);
    }
    if (soc_tx_release_item(&item) != SOC_MPS_PUBSUB_OK) {
      return SOC_OTA_SEND_APP_ERR_TRANSPORT;
    }
    if (result != SOC_OTA_SEND_APP_OK) {
      return result;
    }

    adapter_result = MPS_OtaTopicAdapter_HandleFrame(&rx_frame);
    if ((adapter_result != MPS_OTA_TOPIC_ADAPTER_OK) &&
        (adapter_result != MPS_OTA_TOPIC_ADAPTER_ERR_RECEIVER)) {
      return SOC_OTA_SEND_APP_ERR_TRANSPORT;
    }

    report->loopback_frames_to_mcu++;
  }

  return SOC_OTA_SEND_APP_ERR_TIMEOUT;
}

static SocOtaSendAppResult_t run_spi_gpio_transport(
    const SocOtaSendAppConfig_t *config,
    SocOtaSendAppReport_t *report)
{
#if SOC_OTA_SEND_APP_ENABLE_SPI_GPIO != 0
  SocMpsLinkLinux link;
  SocMpsLinkLinuxConfig link_config;
  SocOtaSendAppResult_t result = SOC_OTA_SEND_APP_ERR_TIMEOUT;
  uint32_t step;

  (void)memset(&link_config, 0, sizeof(link_config));
  link_config.device = config->spi_device;
  link_config.spi_mode = config->spi_mode;
  link_config.speed_hz = config->spi_speed_hz;
  link_config.verbose = config->verbose;

  if (soc_mps_link_linux_open(&link, &link_config) != 0) {
    return SOC_OTA_SEND_APP_ERR_TRANSPORT;
  }

  for (step = 0U; step < config->max_steps; step++) {
    MPS_Frame_t rx_frame;
    uint16_t rx_seq = 0U;
    int service_result;

    if (soc_mps_ota_state() == SOC_MPS_OTA_STATE_DONE) {
      result = SOC_OTA_SEND_APP_OK;
      break;
    }
    if (soc_mps_ota_state() == SOC_MPS_OTA_STATE_FAILED) {
      result = SOC_OTA_SEND_APP_ERR_OTA_FAILED;
      break;
    }

    if (soc_mps_link_linux_can_accept_tx(&link) != 0) {
      MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
      if (soc_tx_dequeue_next(&item) == SOC_MPS_PUBSUB_OK) {
        MPS_Frame_t tx_frame;
        SocOtaSendAppResult_t build_result =
            build_frame_from_soc_item(&item, &tx_frame);

        if (build_result == SOC_OTA_SEND_APP_OK) {
          if (soc_mps_link_linux_submit_tx(&link, &tx_frame) != 0) {
            build_result = SOC_OTA_SEND_APP_ERR_TRANSPORT;
          }
        }
        if (soc_tx_release_item(&item) != SOC_MPS_PUBSUB_OK) {
          build_result = SOC_OTA_SEND_APP_ERR_TRANSPORT;
        }
        if (build_result != SOC_OTA_SEND_APP_OK) {
          result = build_result;
          break;
        }
      }
    }

    service_result =
        soc_mps_link_linux_service_once(&link, &rx_frame, &rx_seq);
    if (service_result < 0) {
      result = SOC_OTA_SEND_APP_ERR_TRANSPORT;
      break;
    }
    if (service_result > 0) {
      if ((rx_frame.topic_id == MPS_TOPIC_OTA_STATUS) &&
          (rx_frame.frame_type == MPS_FRAME_TYPE_TOPIC_NORMAL)) {
        if (soc_dispatch_rx(rx_frame.topic_id,
                            rx_frame.frame_type,
                            rx_frame.payload,
                            rx_frame.payload_len) != SOC_MPS_PUBSUB_OK) {
          result = SOC_OTA_SEND_APP_ERR_TRANSPORT;
          break;
        }
        report->status_frames_from_mcu++;
      }
    }
  }

  soc_mps_link_linux_close(&link);
  if (result == SOC_OTA_SEND_APP_OK) {
    const SocMpsOtaStats_t *stats = soc_mps_ota_stats();
    if (stats != NULL) {
      report->ota_stats = *stats;
    }
  }
  return result;
#else
  (void)config;
  (void)report;
  fprintf(stderr,
          "SPI/GPIO transport was not built in this target; use --loopback "
          "or build soc_ota_send_app with SOC_OTA_SEND_APP_ENABLE_SPI_GPIO=1\n");
  return SOC_OTA_SEND_APP_ERR_TRANSPORT;
#endif
}

static SocOtaSendAppResult_t build_frame_from_soc_item(
    const MPS_TxQueueItem_t *item,
    MPS_Frame_t *frame)
{
  if ((item == NULL) || (frame == NULL) || (item->payload.ptr == NULL) ||
      (item->payload_len > MPS_FRAME_PAYLOAD_SIZE)) {
    return SOC_OTA_SEND_APP_ERR_BAD_ARG;
  }

  (void)memset(frame, 0, sizeof(*frame));
  frame->magic_word = MPS_MAGIC_WORD;
  frame->version = MPS_PROTOCOL_VERSION;
  frame->topic_id = item->topic_id;
  frame->frame_type = item->frame_type;
  frame->payload_len = item->payload_len;
  if (item->payload_len != 0U) {
    (void)memcpy(frame->payload, item->payload.ptr, item->payload_len);
  }

  return SOC_OTA_SEND_APP_OK;
}

static SocOtaSendAppResult_t encode_decode_for_loopback(
    const MPS_Frame_t *tx_frame,
    MPS_Frame_t *rx_frame,
    SocOtaSendAppReport_t *report)
{
  uint8_t wire[MPS_FRAME_MAX_WIRE_SIZE];
  uint16_t wire_len = 0U;

  if ((tx_frame == NULL) || (rx_frame == NULL) || (report == NULL)) {
    return SOC_OTA_SEND_APP_ERR_BAD_ARG;
  }

  if (MPS_Frame_Encode(tx_frame, wire, sizeof(wire), &wire_len) == 0U) {
    return SOC_OTA_SEND_APP_ERR_TRANSPORT;
  }
  report->wire_frames_encoded++;

  if (MPS_Frame_Decode(wire, wire_len, rx_frame) == 0U) {
    return SOC_OTA_SEND_APP_ERR_TRANSPORT;
  }
  report->wire_frames_decoded++;

  return SOC_OTA_SEND_APP_OK;
}

#ifndef SOC_OTA_SEND_APP_NO_MAIN
static void print_report(const SocOtaSendAppReport_t *report)
{
  if (report == NULL) {
    return;
  }

  printf("image_size=%lu image_crc32=0x%08lX\n",
         (unsigned long)report->image_size,
         (unsigned long)report->image_crc32);
  printf("ota_bytes_sent=%lu ota_chunks_sent=%lu ota_chunks_acked=%lu "
         "ota_chunk_retries=%lu ota_crc_failures=%lu ota_offset_mismatch=%lu\n",
         (unsigned long)report->ota_stats.ota_bytes_sent,
         (unsigned long)report->ota_stats.ota_chunks_sent,
         (unsigned long)report->ota_stats.ota_chunks_acked,
         (unsigned long)report->ota_stats.ota_chunk_retries,
         (unsigned long)report->ota_stats.ota_crc_failures,
         (unsigned long)report->ota_stats.ota_offset_mismatch);
  if ((report->loopback_frames_to_mcu != 0U) ||
      (report->wire_frames_encoded != 0U)) {
    printf("loopback_frames_to_mcu=%lu status_frames_from_mcu=%lu "
           "wire_encoded=%lu wire_decoded=%lu\n",
           (unsigned long)report->loopback_frames_to_mcu,
           (unsigned long)report->status_frames_from_mcu,
           (unsigned long)report->wire_frames_encoded,
           (unsigned long)report->wire_frames_decoded);
  }
}

static int parse_u32(const char *text,
                     uint32_t min_value,
                     uint32_t max_value,
                     const char *name,
                     uint32_t *out)
{
  char *end = NULL;
  unsigned long value;

  if ((text == NULL) || (name == NULL) || (out == NULL)) {
    return -1;
  }

  errno = 0;
  value = strtoul(text, &end, 0);
  if ((errno != 0) || (end == text) || (*end != '\0') ||
      (value < (unsigned long)min_value) ||
      (value > (unsigned long)max_value)) {
    fprintf(stderr, "%s must be an integer in [%lu, %lu]\n",
            name,
            (unsigned long)min_value,
            (unsigned long)max_value);
    return -1;
  }

  *out = (uint32_t)value;
  return 0;
}

static void print_usage(const char *program)
{
  fprintf(stderr,
          "Usage: %s [--loopback] [--device /dev/spidev2.0] "
          "[--speed hz] [--chunk bytes] [--version n] app_b.bin\n",
          program != NULL ? program : "soc_ota_send_app");
}

int main(int argc, char **argv)
{
  SocOtaSendAppConfig_t config;
  SocOtaSendAppReport_t report;
  SocOtaSendAppResult_t result;
  uint32_t parsed;
  int opt;
  int option_index = 0;
  static const struct option long_options[] = {
      {"loopback", no_argument, NULL, 'l'},
      {"device", required_argument, NULL, 'd'},
      {"speed", required_argument, NULL, 's'},
      {"chunk", required_argument, NULL, 'c'},
      {"version", required_argument, NULL, 'v'},
      {"max-image", required_argument, NULL, 'm'},
      {"max-steps", required_argument, NULL, 'n'},
      {"verbose", no_argument, NULL, 'V'},
      {"help", no_argument, NULL, 'h'},
      {NULL, 0, NULL, 0}};

  soc_ota_send_app_config_defaults(&config);

  while ((opt = getopt_long(argc,
                            argv,
                            "ld:s:c:v:m:n:Vh",
                            long_options,
                            &option_index)) != -1) {
    switch (opt) {
    case 'l':
      config.transport = SOC_OTA_SEND_APP_TRANSPORT_LOOPBACK;
      break;
    case 'd':
      config.spi_device = optarg;
      config.transport = SOC_OTA_SEND_APP_TRANSPORT_SPI_GPIO;
      break;
    case 's':
      if (parse_u32(optarg, 1U, 50000000U, "speed", &parsed) != 0) {
        return 2;
      }
      config.spi_speed_hz = parsed;
      break;
    case 'c':
      if (parse_u32(optarg, 1U, 48U, "chunk", &parsed) != 0) {
        return 2;
      }
      config.chunk_size = (uint16_t)parsed;
      break;
    case 'v':
      if (parse_u32(optarg, 0U, UINT32_MAX, "version", &parsed) != 0) {
        return 2;
      }
      config.image_version = parsed;
      break;
    case 'm':
      if (parse_u32(optarg, 1U, UINT32_MAX, "max-image", &parsed) != 0) {
        return 2;
      }
      config.max_image_size = parsed;
      break;
    case 'n':
      if (parse_u32(optarg, 1U, UINT32_MAX, "max-steps", &parsed) != 0) {
        return 2;
      }
      config.max_steps = parsed;
      break;
    case 'V':
      config.verbose = 1;
      break;
    case 'h':
      print_usage(argv[0]);
      return 0;
    default:
      print_usage(argv[0]);
      return 2;
    }
  }

  if (optind != (argc - 1)) {
    print_usage(argv[0]);
    return 2;
  }
  config.image_path = argv[optind];

  result = soc_ota_send_app_run(&config, &report);
  if (result != SOC_OTA_SEND_APP_OK) {
    fprintf(stderr, "soc_ota_send_app failed: %s\n",
            soc_ota_send_app_result_string(result));
    return 1;
  }

  print_report(&report);
  printf("PASS soc_ota_send_app\n");
  return 0;
}
#endif
