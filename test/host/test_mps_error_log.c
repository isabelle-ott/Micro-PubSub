#include "mps_error_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define TEST_ASSERT(expr)                                                     \
  do {                                                                        \
    if (!(expr)) {                                                            \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);                 \
      return 1;                                                               \
    }                                                                         \
  } while (0)

static unsigned int s_sd_write_count;
static char s_last_sd_line[128];

void sd_log_task_write_error(const char *fmt, ...)
{
  va_list args;

  s_sd_write_count++;
  va_start(args, fmt);
  (void)vsnprintf(s_last_sd_line, sizeof(s_last_sd_line), fmt, args);
  va_end(args);
}

static void ResetCapture(void)
{
  s_sd_write_count = 0U;
  s_last_sd_line[0] = '\0';
  MPS_ErrorLog_Reset();
}

static int TestFourthSameErrorWritesOnce(void)
{
  ResetCapture();

  MPS_ErrorLog_Record("payload_crc", -3, 10U);
  MPS_ErrorLog_Record("payload_crc", -3, 20U);
  MPS_ErrorLog_Record("payload_crc", -3, 30U);
  TEST_ASSERT(s_sd_write_count == 0U);

  MPS_ErrorLog_Record("payload_crc", -3, 40U);
  TEST_ASSERT(s_sd_write_count == 1U);
  TEST_ASSERT(strcmp(s_last_sd_line, "E 40 pcrc -3 4\r\n") == 0);
  TEST_ASSERT(strlen(s_last_sd_line) < 32U);

  MPS_ErrorLog_Record("payload_crc", -3, 50U);
  MPS_ErrorLog_Record("payload_crc", -3, 60U);
  MPS_ErrorLog_Record("payload_crc", -3, 70U);
  TEST_ASSERT(s_sd_write_count == 1U);

  MPS_ErrorLog_Record("payload_crc", -3, 80U);
  TEST_ASSERT(s_sd_write_count == 2U);
  TEST_ASSERT(strcmp(s_last_sd_line, "E 80 pcrc -3 8\r\n") == 0);

  return 0;
}

static int TestDifferentErrorsUseIndependentCounters(void)
{
  ResetCapture();

  MPS_ErrorLog_Record("bad_header", -2, 1U);
  MPS_ErrorLog_Record("payload_crc", -3, 2U);
  MPS_ErrorLog_Record("bad_header", -2, 3U);
  MPS_ErrorLog_Record("payload_crc", -3, 4U);
  MPS_ErrorLog_Record("bad_header", -2, 5U);
  MPS_ErrorLog_Record("payload_crc", -3, 6U);
  TEST_ASSERT(s_sd_write_count == 0U);

  MPS_ErrorLog_Record("bad_header", -2, 7U);
  TEST_ASSERT(s_sd_write_count == 1U);
  TEST_ASSERT(strcmp(s_last_sd_line, "E 7 bhdr -2 4\r\n") == 0);

  MPS_ErrorLog_Record("payload_crc", -3, 8U);
  TEST_ASSERT(s_sd_write_count == 2U);
  TEST_ASSERT(strcmp(s_last_sd_line, "E 8 pcrc -3 4\r\n") == 0);

  return 0;
}

static int TestResetClearsCounters(void)
{
  ResetCapture();

  MPS_ErrorLog_Record("rx_queue_full", -4, 1U);
  MPS_ErrorLog_Record("rx_queue_full", -4, 2U);
  MPS_ErrorLog_Record("rx_queue_full", -4, 3U);
  MPS_ErrorLog_Reset();
  MPS_ErrorLog_Record("rx_queue_full", -4, 4U);

  TEST_ASSERT(s_sd_write_count == 0U);

  return 0;
}

int main(void)
{
  if (TestFourthSameErrorWritesOnce() != 0) {
    return 1;
  }
  if (TestDifferentErrorsUseIndependentCounters() != 0) {
    return 1;
  }
  if (TestResetClearsCounters() != 0) {
    return 1;
  }

  printf("PASS test_mps_error_log\n");
  return 0;
}
