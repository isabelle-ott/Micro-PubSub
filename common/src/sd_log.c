#include "sd_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "fatfs.h"
#include "usart_log.h"

FATFS SDFatFs;
static FIL s_log_files[3];
static char s_log_paths[3][32];
static uint32_t s_log_sizes[3];
static sd_log_state_t s_current_state = SD_LOG_STATE_CONNECTING;
static bool s_is_initialized = false;

static const char *sd_log_path(sd_log_file_t file) {
  
  switch (file) {
    case SD_LOG_TYPE_CONNECTING:
      return SD_LOG_FILE_CONNECTING;
    case SD_LOG_TYPE_ERROR:
      return SD_LOG_FILE_ERROR;
    case SD_LOG_TYPE_DISCONNECT:
      return SD_LOG_FILE_DISCONNECT;
    default:
      return SD_LOG_FILE_CONNECTING;
  }
}

static const char *sd_log_state_name(sd_log_state_t state) {
  switch (state) {
    case SD_LOG_STATE_CONNECTING:
      return "CONNECTING";
    case SD_LOG_STATE_ERROR:
      return "ERROR";
    case SD_LOG_STATE_DISCONNECT:
      return "DISCONNECT";
    default:
      return "UNKNOWN";
  }
}

static sd_log_file_t sd_log_file_from_state(sd_log_state_t state) {
  switch (state) {
    case SD_LOG_STATE_ERROR:
      return SD_LOG_TYPE_ERROR;
    case SD_LOG_STATE_DISCONNECT:
      return SD_LOG_TYPE_DISCONNECT;
    case SD_LOG_STATE_CONNECTING:
    default:
      return SD_LOG_TYPE_CONNECTING;
  }
}

static FRESULT sd_log_reopen_file(sd_log_file_t file) {
  FRESULT res;
  FILINFO info;
  const char *path = s_log_paths[file][0] ? s_log_paths[file] : sd_log_path(file);

  res = f_stat(path, &info);
  if (res == FR_OK && info.fsize >= SD_LOG_FILE_MAX_SIZE) {
    f_unlink(path);
  }

  res = f_open(&s_log_files[file], path, FA_OPEN_ALWAYS | FA_WRITE);
  if (res != FR_OK) {
    return res;
  }

  if (s_log_files[file].obj.objsize > SD_LOG_FILE_MAX_SIZE) {
    f_close(&s_log_files[file]);
    f_unlink(path);
    res = f_open(&s_log_files[file], path, FA_CREATE_ALWAYS | FA_WRITE);
    if (res != FR_OK) {
      return res;
    }
  }

  //作用：定位到文件末尾，为追加写日志做准备
  res = f_lseek(&s_log_files[file], f_size(&s_log_files[file]));
  if (res != FR_OK) {
    f_close(&s_log_files[file]);
    return res;
  }
  

  s_log_sizes[file] = (uint32_t)f_size(&s_log_files[file]);
  return FR_OK;
}

static FRESULT sd_log_ensure_open(sd_log_file_t file) {
  if (!s_is_initialized) {
    return FR_NOT_ENABLED;
  }
  if (s_log_files[file].obj.fs != NULL) {
    return FR_OK;
  }
  return sd_log_reopen_file(file);
}

static FRESULT sd_log_append(sd_log_file_t file, const uint8_t *data, size_t len) {
  FRESULT res;
  UINT written = 0;
  if (len == 0) {
    return FR_OK;
  }

  res = sd_log_ensure_open(file);
  if (res != FR_OK) {
    return res;
  }

  if ((uint32_t)len > (SD_LOG_FILE_MAX_SIZE - s_log_sizes[file])) {
    f_close(&s_log_files[file]);
    f_unlink(sd_log_path(file));
    s_log_sizes[file] = 0;
    res = sd_log_reopen_file(file);
    if (res != FR_OK) {
      return res;
    }
  }

  res = f_write(&s_log_files[file], data, len, &written);
  if (res != FR_OK || written != len) {
    return (res != FR_OK) ? res : FR_DISK_ERR;
  }

  s_log_sizes[file] += written;
  return FR_OK;
}

FRESULT sd_log_init(void) {
  FRESULT res = f_mount(&SDFatFs, (TCHAR const *)SDPath, 1);
  if (res == FR_OK) {
    xxx_print_log_f("SD Card Mount Success!\r\n");
    s_is_initialized = true;
    snprintf(s_log_paths[SD_LOG_TYPE_CONNECTING], sizeof(s_log_paths[SD_LOG_TYPE_CONNECTING]), "%s", SD_LOG_FILE_CONNECTING);
    snprintf(s_log_paths[SD_LOG_TYPE_ERROR], sizeof(s_log_paths[SD_LOG_TYPE_ERROR]), "%s", SD_LOG_FILE_ERROR);
    snprintf(s_log_paths[SD_LOG_TYPE_DISCONNECT], sizeof(s_log_paths[SD_LOG_TYPE_DISCONNECT]), "%s", SD_LOG_FILE_DISCONNECT);
    for (int i = 0; i < 3; ++i) {
      s_log_files[i].obj.fs = NULL;
      s_log_sizes[i] = 0;
      (void)sd_log_reopen_file((sd_log_file_t)i);
    }
  } else {
    xxx_print_log_f("SD Card Mount Failed! Error code: %d\r\n", res);
  }
  return res;
}

FRESULT sd_log_write(sd_log_file_t file, const char *fmt, ...) {
  char buffer[SD_LOG_BUFFER_SIZE];
  va_list args;
  int written;
  FRESULT res;

  va_start(args, fmt);
  written = vsnprintf(buffer, sizeof(buffer), fmt, args);
  va_end(args);

  if (written < 0) {
    return FR_INT_ERR;
  }

  if ((size_t)written >= sizeof(buffer)) {
    written = (int)(sizeof(buffer) - 1U);
    buffer[sizeof(buffer) - 1U] = '\0';
  }

  res = sd_log_append(file, (const uint8_t *)buffer, (size_t)written);
  if (res != FR_OK) {
    return res;
  }

  if (file != SD_LOG_TYPE_CONNECTING) {
    return f_sync(&s_log_files[file]);
  }

  return FR_OK;
}

FRESULT sd_log_write_buffer(sd_log_file_t file, const uint8_t *data, size_t len) {
  FRESULT res = sd_log_append(file, data, len);
  if (res != FR_OK) {
    return res;
  }
  if (file != SD_LOG_TYPE_CONNECTING) {
    return f_sync(&s_log_files[file]);
  }
  return FR_OK;
}

FRESULT sd_log_force_flush(void) {
  FRESULT res = FR_OK;
  for (int i = 0; i < 3; ++i) {
    if (s_log_files[i].obj.fs != NULL) {
      FRESULT tmp = f_sync(&s_log_files[i]);
      if (tmp != FR_OK && res == FR_OK) {
        res = tmp;
      }
    }
  }
  return res;
}

FRESULT sd_log_set_state(sd_log_state_t state) {
  s_current_state = state;
  xxx_print_log_f("SD log state -> %s\r\n", sd_log_state_name(state));
  return sd_log_write(sd_log_file_from_state(state), "[%s] state changed\r\n", sd_log_state_name(state));
}

sd_log_state_t sd_log_get_state(void) {
  return s_current_state;
}
