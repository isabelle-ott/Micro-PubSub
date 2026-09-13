#ifndef SOC_OTA_SEND_APP_H
#define SOC_OTA_SEND_APP_H

#include "soc_mps_ota.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SOC_OTA_SEND_APP_DEFAULT_MAX_IMAGE_SIZE (384U * 1024U)
#define SOC_OTA_SEND_APP_DEFAULT_MAX_STEPS      (200000U)
#define SOC_OTA_SEND_APP_DEFAULT_SPEED_HZ       (100000U)

typedef enum {
  SOC_OTA_SEND_APP_OK = 0,
  SOC_OTA_SEND_APP_ERR_BAD_ARG = -1,
  SOC_OTA_SEND_APP_ERR_FILE = -2,
  SOC_OTA_SEND_APP_ERR_TOO_LARGE = -3,
  SOC_OTA_SEND_APP_ERR_INIT = -4,
  SOC_OTA_SEND_APP_ERR_TRANSPORT = -5,
  SOC_OTA_SEND_APP_ERR_TIMEOUT = -6,
  SOC_OTA_SEND_APP_ERR_OTA_FAILED = -7,
  SOC_OTA_SEND_APP_ERR_NO_MEMORY = -8
} SocOtaSendAppResult_t;

typedef enum {
  SOC_OTA_SEND_APP_TRANSPORT_LOOPBACK = 0,
  SOC_OTA_SEND_APP_TRANSPORT_SPI_GPIO
} SocOtaSendAppTransport_t;

typedef struct {
  const char *image_path;
  SocOtaSendAppTransport_t transport;
  uint16_t chunk_size;
  uint32_t image_version;
  uint32_t max_image_size;
  uint32_t max_steps;
  const char *spi_device;
  uint32_t spi_speed_hz;
  uint8_t spi_mode;
  int verbose;
} SocOtaSendAppConfig_t;

typedef struct {
  uint32_t image_size;
  uint32_t image_crc32;
  uint32_t loopback_frames_to_mcu;
  uint32_t status_frames_from_mcu;
  uint32_t wire_frames_encoded;
  uint32_t wire_frames_decoded;
  SocMpsOtaStats_t ota_stats;
} SocOtaSendAppReport_t;

void soc_ota_send_app_config_defaults(SocOtaSendAppConfig_t *config);
SocOtaSendAppResult_t soc_ota_send_app_run(
    const SocOtaSendAppConfig_t *config,
    SocOtaSendAppReport_t *report);
const char *soc_ota_send_app_result_string(SocOtaSendAppResult_t result);

#ifdef __cplusplus
}
#endif

#endif /* SOC_OTA_SEND_APP_H */
