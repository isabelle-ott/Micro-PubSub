#include "soc_ota_send_app.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define TEST_ASSERT(expr)                                                     \
  do {                                                                        \
    if (!(expr)) {                                                            \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);                 \
      return 1;                                                               \
    }                                                                         \
  } while (0)

#define TEST_IMAGE_SIZE 4096U
#define TEST_CHUNK_SIZE 32U

static int WriteTestImage(char *path, size_t path_len)
{
  uint8_t image[TEST_IMAGE_SIZE];
  FILE *file;
  uint32_t i;

  if ((path == NULL) || (path_len < 32U)) {
    return -1;
  }

  (void)snprintf(path, path_len, "/tmp/soc_ota_send_app_%ld.bin",
                 (long)getpid());

  for (i = 0U; i < TEST_IMAGE_SIZE; i++) {
    image[i] = (uint8_t)((i * 31U + 7U) & 0xFFU);
  }

  file = fopen(path, "wb");
  if (file == NULL) {
    return -1;
  }

  if (fwrite(image, 1U, sizeof(image), file) != sizeof(image)) {
    (void)fclose(file);
    return -1;
  }

  return (fclose(file) == 0) ? 0 : -1;
}

static int TestLoopbackSends4KbImage(void)
{
  char path[96];
  SocOtaSendAppConfig_t config;
  SocOtaSendAppReport_t report;

  TEST_ASSERT(WriteTestImage(path, sizeof(path)) == 0);

  soc_ota_send_app_config_defaults(&config);
  config.image_path = path;
  config.transport = SOC_OTA_SEND_APP_TRANSPORT_LOOPBACK;
  config.chunk_size = TEST_CHUNK_SIZE;
  config.max_image_size = TEST_IMAGE_SIZE;
  config.max_steps = 300U;

  TEST_ASSERT(soc_ota_send_app_run(&config, &report) == SOC_OTA_SEND_APP_OK);
  TEST_ASSERT(report.image_size == TEST_IMAGE_SIZE);
  TEST_ASSERT(report.ota_stats.ota_bytes_sent == TEST_IMAGE_SIZE);
  TEST_ASSERT(report.ota_stats.ota_chunks_sent ==
              (TEST_IMAGE_SIZE / TEST_CHUNK_SIZE));
  TEST_ASSERT(report.ota_stats.ota_chunks_acked ==
              (TEST_IMAGE_SIZE / TEST_CHUNK_SIZE));
  TEST_ASSERT(report.ota_stats.ota_chunk_retries == 0U);
  TEST_ASSERT(report.loopback_frames_to_mcu == 130U);
  TEST_ASSERT(report.status_frames_from_mcu == 130U);

  TEST_ASSERT(unlink(path) == 0);
  return 0;
}

static int TestMissingImageFailsBeforeTransport(void)
{
  SocOtaSendAppConfig_t config;
  SocOtaSendAppReport_t report;

  soc_ota_send_app_config_defaults(&config);
  config.image_path = "/tmp/soc_ota_send_app_missing.bin";
  config.transport = SOC_OTA_SEND_APP_TRANSPORT_LOOPBACK;

  TEST_ASSERT(soc_ota_send_app_run(&config, &report) ==
              SOC_OTA_SEND_APP_ERR_FILE);
  return 0;
}

int main(void)
{
  TEST_ASSERT(TestLoopbackSends4KbImage() == 0);
  TEST_ASSERT(TestMissingImageFailsBeforeTransport() == 0);

  printf("PASS test_soc_ota_send_app\n");
  return 0;
}
