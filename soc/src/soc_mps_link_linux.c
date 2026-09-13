#define _DEFAULT_SOURCE

#include "soc_mps_link_linux.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/spi/spidev.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define LINK_LOG_BURST_LIMIT      3U
#define LINK_LOG_REPEAT_INTERVAL  16U

static uint64_t now_ms(void)
{
  struct timespec ts;

  (void)clock_gettime(CLOCK_MONOTONIC, &ts);
  return ((uint64_t)ts.tv_sec * 1000ULL) +
         ((uint64_t)ts.tv_nsec / 1000000ULL);
}

static int write_text_file(const char *path, const char *text)
{
  int fd;
  ssize_t len;
  ssize_t written;
  int saved_errno;

  fd = open(path, O_WRONLY);
  if (fd < 0) {
    return -1;
  }

  len = (ssize_t)strlen(text);
  written = write(fd, text, (size_t)len);
  saved_errno = errno;
  (void)close(fd);
  errno = saved_errno;
  return (written == len) ? 0 : -1;
}

static int read_text_file(const char *path, char *buf, size_t buf_len)
{
  int fd;
  ssize_t n;
  int saved_errno;

  if ((buf == NULL) || (buf_len == 0U)) {
    errno = EINVAL;
    return -1;
  }

  fd = open(path, O_RDONLY);
  if (fd < 0) {
    return -1;
  }

  n = read(fd, buf, buf_len - 1U);
  saved_errno = errno;
  (void)close(fd);
  if (n < 0) {
    errno = saved_errno;
    return -1;
  }

  buf[n] = '\0';
  return 0;
}

static int should_log_repeated(uint32_t event_count)
{
  return (event_count <= LINK_LOG_BURST_LIMIT) ||
         ((event_count % LINK_LOG_REPEAT_INTERVAL) == 0U);
}

static int buffer_is_all_zero(const uint8_t *buf, size_t len)
{
  size_t i;

  for (i = 0U; i < len; i++) {
    if (buf[i] != 0U) {
      return 0;
    }
  }

  return 1;
}

static uint16_t get_le16(const uint8_t *bytes)
{
  return (uint16_t)((uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8U));
}

static int gpio_path(char *buf, size_t buf_len, int gpio, const char *leaf)
{
  int n = snprintf(buf, buf_len, "/sys/class/gpio/gpio%d/%s", gpio, leaf);
  return ((n > 0) && ((size_t)n < buf_len)) ? 0 : -1;
}

static int gpio_export_one(int gpio)
{
  char path[64];
  char num[16];

  if (gpio < 0) {
    fprintf(stderr, "GPIO macro is invalid; update pin definitions first\n");
    errno = EINVAL;
    return -1;
  }

  if ((gpio_path(path, sizeof(path), gpio, "value") == 0) &&
      (access(path, F_OK) == 0)) {
    return 0;
  }

  (void)snprintf(num, sizeof(num), "%d", gpio);
  if ((write_text_file("/sys/class/gpio/export", num) < 0) &&
      (errno != EBUSY)) {
    perror("gpio export");
    return -1;
  }

  return 0;
}

static int gpio_set_direction(int gpio, const char *direction)
{
  char path[64];

  if (gpio_path(path, sizeof(path), gpio, "direction") < 0) {
    return -1;
  }
  if (write_text_file(path, direction) < 0) {
    perror("gpio direction");
    return -1;
  }

  return 0;
}

static int gpio_set_active_low(int gpio, int active_low)
{
  char path[64];

  if (gpio_path(path, sizeof(path), gpio, "active_low") < 0) {
    return -1;
  }
  if (access(path, F_OK) != 0) {
    return 0;
  }
  if (write_text_file(path, active_low ? "1" : "0") < 0) {
    perror("gpio active_low");
    return -1;
  }

  return 0;
}

static int gpio_set_edge(int gpio, const char *edge)
{
  char path[64];

  if (gpio_path(path, sizeof(path), gpio, "edge") < 0) {
    return -1;
  }
  if (write_text_file(path, edge) < 0) {
    perror("gpio edge");
    return -1;
  }

  return 0;
}

static int gpio_open_value_fd(int gpio)
{
  char path[64];

  if (gpio_path(path, sizeof(path), gpio, "value") < 0) {
    return -1;
  }

  return open(path, O_RDONLY | O_NONBLOCK);
}

static int gpio_read_value_fd(int fd)
{
  char buf[8];
  ssize_t n;

  if (lseek(fd, 0, SEEK_SET) < 0) {
    return -1;
  }

  n = read(fd, buf, sizeof(buf) - 1U);
  if (n < 0) {
    return -1;
  }
  if (n == 0) {
    errno = EIO;
    return -1;
  }

  buf[n] = '\0';
  return (buf[0] == '0') ? 0 : 1;
}

static int gpio_write_value(int gpio, int value)
{
  char path[64];

  if (gpio_path(path, sizeof(path), gpio, "value") < 0) {
    return -1;
  }
  if (write_text_file(path, value ? "1" : "0") < 0) {
    perror("gpio write");
    return -1;
  }

  return 0;
}

static int gpio_read_value(int gpio)
{
  char path[64];
  char buf[8];

  if (gpio_path(path, sizeof(path), gpio, "value") < 0) {
    return -1;
  }
  if (read_text_file(path, buf, sizeof(buf)) < 0) {
    perror("gpio read");
    return -1;
  }

  return (buf[0] == '0') ? 0 : 1;
}

static int gpio_expect_value(int gpio, int expected, const char *name)
{
  int value = gpio_read_value(gpio);

  if (value < 0) {
    return -1;
  }
  if (value != expected) {
    fprintf(stderr, "%s readback mismatch: expected=%d got=%d\n",
            (name != NULL) ? name : "gpio",
            expected,
            value);
    errno = EIO;
    return -1;
  }

  return 0;
}

static int spi_nss_assert(SocMpsLinkLinux *link)
{
  if (link->nss_asserted != 0) {
    return 0;
  }
  if (gpio_write_value(SOC_MPS_LINUX_GPIO_SPI_NSS, 0) < 0) {
    return -1;
  }
  usleep(SOC_MPS_LINUX_NSS_SETUP_US);
  if (gpio_expect_value(SOC_MPS_LINUX_GPIO_SPI_NSS, 0, "NSS assert") < 0) {
    return -1;
  }
  link->nss_asserted = 1;
  return 0;
}

static int spi_nss_release(SocMpsLinkLinux *link)
{
  if (gpio_write_value(SOC_MPS_LINUX_GPIO_SPI_NSS, 1) < 0) {
    return -1;
  }
  usleep(SOC_MPS_LINUX_NSS_SETUP_US);
  if (gpio_expect_value(SOC_MPS_LINUX_GPIO_SPI_NSS, 1, "NSS release") < 0) {
    return -1;
  }
  link->nss_asserted = 0;
  return 0;
}

static int gpio_wait_value(SocMpsLinkLinux *link,
                           int gpio,
                           int expected,
                           uint32_t timeout_ms)
{
  int fd = -1;
  int close_fd = 0;
  uint64_t deadline = now_ms() + timeout_ms;

  if ((gpio == SOC_MPS_LINUX_GPIO_MCU_REQ) && (link->req_value_fd >= 0)) {
    fd = link->req_value_fd;
  } else {
    fd = gpio_open_value_fd(gpio);
    if (fd < 0) {
      perror("gpio open value");
      return -1;
    }
    close_fd = 1;
  }

  while (link->stop_requested == 0) {
    uint64_t now;
    int timeout;
    int value = gpio_read_value_fd(fd);

    if (value < 0) {
      if (close_fd != 0) {
        (void)close(fd);
      }
      perror("gpio read");
      return -1;
    }
    if (value == expected) {
      if (close_fd != 0) {
        (void)close(fd);
      }
      return 0;
    }

    now = now_ms();
    if (now >= deadline) {
      if (close_fd != 0) {
        (void)close(fd);
      }
      errno = ETIMEDOUT;
      return -1;
    }

    timeout = (int)(deadline - now);
    if ((gpio == SOC_MPS_LINUX_GPIO_MCU_REQ) && (link->req_value_fd >= 0)) {
      struct pollfd pfd;
      int ret;

      pfd.fd = fd;
      pfd.events = POLLPRI | POLLERR;
      pfd.revents = 0;

      ret = poll(&pfd, 1, timeout);
      if (ret < 0) {
        if (errno == EINTR) {
          continue;
        }
        return -1;
      }
      if (ret == 0) {
        errno = ETIMEDOUT;
        return -1;
      }
    } else {
      usleep(SOC_MPS_LINUX_WAIT_POLL_US);
    }
  }

  if (close_fd != 0) {
    (void)close(fd);
  }
  errno = EINTR;
  return -1;
}

static int gpio_init_all(SocMpsLinkLinux *link)
{
  if ((gpio_export_one(SOC_MPS_LINUX_GPIO_MCU_REQ) < 0) ||
      (gpio_export_one(SOC_MPS_LINUX_GPIO_SOC_ACK) < 0) ||
      (gpio_export_one(SOC_MPS_LINUX_GPIO_SOC_INT) < 0) ||
      (gpio_export_one(SOC_MPS_LINUX_GPIO_SPI_NSS) < 0)) {
    return -1;
  }

  if ((gpio_set_active_low(SOC_MPS_LINUX_GPIO_MCU_REQ, 0) < 0) ||
      (gpio_set_active_low(SOC_MPS_LINUX_GPIO_SOC_ACK, 0) < 0) ||
      (gpio_set_active_low(SOC_MPS_LINUX_GPIO_SOC_INT, 0) < 0) ||
      (gpio_set_active_low(SOC_MPS_LINUX_GPIO_SPI_NSS, 0) < 0)) {
    return -1;
  }

  if ((gpio_set_direction(SOC_MPS_LINUX_GPIO_MCU_REQ, "in") < 0) ||
      (gpio_set_direction(SOC_MPS_LINUX_GPIO_SOC_ACK, "out") < 0) ||
      (gpio_set_direction(SOC_MPS_LINUX_GPIO_SOC_INT, "out") < 0) ||
      (gpio_set_direction(SOC_MPS_LINUX_GPIO_SPI_NSS, "high") < 0)) {
    return -1;
  }

  if (gpio_set_edge(SOC_MPS_LINUX_GPIO_MCU_REQ, "both") < 0) {
    return -1;
  }

  link->req_value_fd = gpio_open_value_fd(SOC_MPS_LINUX_GPIO_MCU_REQ);
  if (link->req_value_fd < 0) {
    perror("gpio open req value");
    return -1;
  }

  (void)gpio_read_value_fd(link->req_value_fd);

  if ((gpio_write_value(SOC_MPS_LINUX_GPIO_SOC_ACK, 0) < 0) ||
      (gpio_write_value(SOC_MPS_LINUX_GPIO_SOC_INT, 0) < 0) ||
      (spi_nss_release(link) < 0)) {
    return -1;
  }
  soc_mps_link_linux_dump_gpio(link, "init");

  return 0;
}

static int spi_open_configured(const char *device,
                               uint8_t mode,
                               uint32_t speed_hz)
{
  int fd;
  uint8_t bits = SOC_MPS_LINUX_SPI_BITS;

  fd = open(device, O_RDWR);
  if (fd < 0) {
    perror("open spidev");
    return -1;
  }

  if ((ioctl(fd, SPI_IOC_WR_MODE, &mode) < 0) ||
      (ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits) < 0) ||
      (ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed_hz) < 0)) {
    perror("configure spidev");
    (void)close(fd);
    return -1;
  }

  return fd;
}

static int spi_xfer(SocMpsLinkLinux *link,
                    const void *tx,
                    void *rx,
                    uint16_t len)
{
  struct spi_ioc_transfer tr;
  int ret;

  (void)memset(&tr, 0, sizeof(tr));
  tr.tx_buf = (uintptr_t)tx;
  tr.rx_buf = (uintptr_t)rx;
  tr.len = len;
  tr.speed_hz = link->spi_speed_hz;
  tr.bits_per_word = SOC_MPS_LINUX_SPI_BITS;

  ret = ioctl(link->spi_fd, SPI_IOC_MESSAGE(1), &tr);
  if (ret < 0) {
    perror("spi transfer");
    return -1;
  }
  if (ret != (int)len) {
    fprintf(stderr, "short spi transfer: %d/%u\n", ret, len);
    errno = EIO;
    return -1;
  }

  return 0;
}

static void payload_error_dump(const SocMpsLinkLinux *link,
                               uint16_t peer_seq,
                               const uint8_t *wire,
                               uint16_t wire_len,
                               uint16_t header_payload_len)
{
  uint16_t raw_magic = 0U;
  uint16_t raw_payload_len = 0U;
  uint16_t raw_wire_len = 0U;
  uint16_t i;

  if (wire_len >= MPS_FRAME_FIXED_HEADER_SIZE) {
    raw_magic = get_le16(&wire[0]);
    raw_payload_len = get_le16(&wire[6]);
    raw_wire_len = MPS_Frame_GetWireLen(raw_payload_len);
    fprintf(stderr,
            "payload prefix: seq=%u magic=0x%04X version=0x%02X "
            "type=0x%02X raw_payload=%u header_payload=%u raw_wire=%u\n",
            peer_seq,
            raw_magic,
            wire[2],
            wire[3],
            raw_payload_len,
            header_payload_len,
            raw_wire_len);
  }

  if ((link == NULL) || (link->verbose == 0)) {
    return;
  }

  fprintf(stderr, "payload raw (%u byte(s)):", wire_len);
  for (i = 0U; i < wire_len; i++) {
    fprintf(stderr, " %02X", wire[i]);
  }
  fprintf(stderr, "\n");
}

static void link_header_error_dump(const SocMpsLinkLinux *link,
                                   const uint8_t *rx)
{
  uint32_t event_count;
  uint16_t i;

  if ((link == NULL) || (rx == NULL)) {
    return;
  }

  event_count = link->stats.header_errors + 1U;
  if (should_log_repeated(event_count) == 0) {
    return;
  }

  if (link->verbose == 0) {
    fprintf(stderr, "link warn: invalid header #%u (%s)\n",
            event_count,
            buffer_is_all_zero(rx, MPS_LINK_HEADER_WIRE_SIZE) ? "all-zero"
                                                              : "bad-data");
    return;
  }

  fprintf(stderr, "invalid peer link header raw:");
  for (i = 0U; i < MPS_LINK_HEADER_WIRE_SIZE; i++) {
    fprintf(stderr, " %02X", rx[i]);
  }
  fprintf(stderr, "\n");
}

static void link_header_build(SocMpsLinkLinux *link,
                              int offer_pending,
                              int retry_offer,
                              MPS_LinkHeader_t *header)
{
  SocMpsLinkLinuxPendingTx *pending = &link->pending;

  (void)memset(header, 0, sizeof(*header));
  header->magic = MPS_LINK_HEADER_MAGIC;
  header->version = MPS_PROTOCOL_VERSION;
  header->rx_ack_seq = link->last_committed_peer_seq;
  header->credit = 1U;

  if ((offer_pending != 0) && (pending->active != 0U)) {
    header->flags |= MPS_LINK_FLAG_HAS_TX;
    if (retry_offer != 0) {
      header->flags |= MPS_LINK_FLAG_RETRY;
    }
    header->tx_wire_len = pending->wire_len;
    header->tx_payload_len = pending->frame.payload_len;
    header->tx_seq = pending->seq;
  }

  if ((link->session_reset_pending != 0U) && (offer_pending != 0) &&
      (pending->active != 0U)) {
    header->flags |= MPS_LINK_FLAG_SESSION_RESET;
  }
}

static int header_exchange(SocMpsLinkLinux *link,
                           MPS_LinkHeader_t *my_header,
                           MPS_LinkHeader_t *peer_header)
{
  uint8_t tx[MPS_LINK_HEADER_WIRE_SIZE];
  uint8_t rx[MPS_LINK_HEADER_WIRE_SIZE] = {0};

  if (MPS_LinkHeader_Encode(my_header, tx) == 0U) {
    errno = EINVAL;
    return -1;
  }
  if (spi_xfer(link, tx, rx, MPS_LINK_HEADER_WIRE_SIZE) < 0) {
    return -1;
  }
  if ((MPS_LinkHeader_Decode(rx, peer_header) == 0U) ||
      (MPS_LinkHeader_IsValidOffer(peer_header) == 0U)) {
    link_header_error_dump(link, rx);
    return -1;
  }

  return 0;
}

static void header_dump(const MPS_LinkHeader_t *my_header,
                        const MPS_LinkHeader_t *peer_header)
{
  printf("header: soc flags=0x%02X wire=%u payload=%u tx_seq=%u ack=%u; "
         "mcu flags=0x%02X wire=%u payload=%u tx_seq=%u ack=%u\n",
         my_header->flags,
         my_header->tx_wire_len,
         my_header->tx_payload_len,
         my_header->tx_seq,
         my_header->rx_ack_seq,
         peer_header->flags,
         peer_header->tx_wire_len,
         peer_header->tx_payload_len,
         peer_header->tx_seq,
         peer_header->rx_ack_seq);
}

static int payload_exchange(SocMpsLinkLinux *link,
                            const uint8_t *tx_wire,
                            uint8_t rx_wire[MPS_FRAME_MAX_WIRE_SIZE],
                            uint16_t wire_len)
{
  static const uint8_t zeros[MPS_FRAME_MAX_WIRE_SIZE] = {0};
  const uint8_t *tx = (tx_wire != NULL) ? tx_wire : zeros;

  if ((wire_len == 0U) || (wire_len > MPS_FRAME_MAX_WIRE_SIZE)) {
    errno = EINVAL;
    return -1;
  }

  (void)memset(rx_wire, 0, MPS_FRAME_MAX_WIRE_SIZE);
  return spi_xfer(link, tx, rx_wire, wire_len);
}

static void recover_bus(SocMpsLinkLinux *link)
{
  uint64_t guard_deadline;

  (void)gpio_write_value(SOC_MPS_LINUX_GPIO_SOC_ACK, 0);
  (void)gpio_write_value(SOC_MPS_LINUX_GPIO_SOC_INT, 0);
  (void)spi_nss_release(link);
  link->stats.recoveries++;

  guard_deadline = now_ms() + SOC_MPS_LINUX_RECOVERY_GUARD_MS;
  while ((link->stop_requested == 0) && (now_ms() < guard_deadline)) {
    int req = gpio_read_value(SOC_MPS_LINUX_GPIO_MCU_REQ);

    if (req < 0) {
      return;
    }
    if (req != 0) {
      (void)gpio_wait_value(link,
                            SOC_MPS_LINUX_GPIO_MCU_REQ,
                            0,
                            SOC_MPS_LINUX_REQ_TIMEOUT_MS);
      return;
    }
    usleep(SOC_MPS_LINUX_WAIT_POLL_US);
  }
}

static void apply_peer_session_reset(SocMpsLinkLinux *link,
                                     const MPS_LinkHeader_t *peer_header)
{
  if ((peer_header->flags & MPS_LINK_FLAG_SESSION_RESET) == 0U) {
    return;
  }

  if (((peer_header->flags & MPS_LINK_FLAG_HAS_TX) != 0U) &&
      ((peer_header->flags & MPS_LINK_FLAG_RETRY) == 0U)) {
    link->last_committed_peer_seq = 0U;
    link->ack_dirty = 0U;
  }
}

static int received_sequence_is_duplicate(
    const SocMpsLinkLinux *link,
    const MPS_LinkHeader_t *peer_header)
{
  return MPS_LinkSeq_IsDuplicate((link->last_committed_peer_seq != 0U) ? 1U
                                                                       : 0U,
                                 link->last_committed_peer_seq,
                                 peer_header->tx_seq) != 0U;
}

static int received_sequence_is_expected(const SocMpsLinkLinux *link,
                                         const MPS_LinkHeader_t *peer_header)
{
  return MPS_LinkSeq_IsExpected((link->last_committed_peer_seq != 0U) ? 1U
                                                                      : 0U,
                                link->last_committed_peer_seq,
                                peer_header->tx_seq) != 0U;
}

static int received_frame_commit(SocMpsLinkLinux *link,
                                 const MPS_LinkHeader_t *peer_header,
                                 const uint8_t *rx_wire,
                                 MPS_Frame_t *rx_frame,
                                 uint16_t *rx_seq)
{
  MPS_Frame_t frame;

  if (MPS_Frame_Decode(rx_wire, peer_header->tx_wire_len, &frame) == 0U) {
    fprintf(stderr, "payload CRC/frame error: peer tx_seq=%u\n",
            peer_header->tx_seq);
    payload_error_dump(link,
                       peer_header->tx_seq,
                       rx_wire,
                       peer_header->tx_wire_len,
                       peer_header->tx_payload_len);
    link->stats.payload_crc_errors++;
    return -1;
  }
  if (frame.payload_len != peer_header->tx_payload_len) {
    fprintf(stderr,
            "invalid peer payload length: peer tx_seq=%u wire=%u payload=%u\n",
            peer_header->tx_seq,
            peer_header->tx_wire_len,
            peer_header->tx_payload_len);
    payload_error_dump(link,
                       peer_header->tx_seq,
                       rx_wire,
                       peer_header->tx_wire_len,
                       peer_header->tx_payload_len);
    link->stats.payload_frame_errors++;
    return -1;
  }

  if (received_sequence_is_duplicate(link, peer_header) != 0) {
    link->stats.rx_duplicates++;
    link->ack_dirty = 1U;
    printf("duplicate RX frame discarded: seq=%u\n", peer_header->tx_seq);
    return 0;
  }
  if (received_sequence_is_expected(link, peer_header) == 0) {
    link->stats.rx_sequence_errors++;
    link->ack_dirty = 1U;
    fprintf(stderr,
            "LINK SEQUENCE ERROR: expected=%u got=%u flags=0x%02X; "
            "frame discarded\n",
            MPS_LinkSeq_Next(link->last_committed_peer_seq),
            peer_header->tx_seq,
            peer_header->flags);
    return 0;
  }

  link->last_committed_peer_seq = peer_header->tx_seq;
  link->ack_dirty = 1U;
  link->stats.rx_committed++;

  if (rx_frame != NULL) {
    *rx_frame = frame;
  }
  if (rx_seq != NULL) {
    *rx_seq = peer_header->tx_seq;
  }

  return 1;
}

static void acknowledge_pending_tx(SocMpsLinkLinux *link,
                                   uint16_t peer_ack_seq)
{
  SocMpsLinkLinuxPendingTx *pending = &link->pending;

  if ((pending->active != 0U) && (pending->payload_sent != 0U) &&
      (peer_ack_seq != 0U) && (peer_ack_seq == pending->seq)) {
    if (link->verbose != 0) {
      printf("TX acknowledged by MCU: seq=%u\n", pending->seq);
    }
    pending->active = 0U;
    link->session_reset_pending = 0U;
    link->stats.tx_acked++;
  }
}

static void transaction_begin(SocMpsLinkLinux *link)
{
  link->in_transaction = 1;
}

static void transaction_end(SocMpsLinkLinux *link)
{
  link->in_transaction = 0;
  if (link->stop_after_transaction != 0) {
    link->stop_requested = 1;
  }
}

static int process_transaction(SocMpsLinkLinux *link,
                               int offer_pending,
                               int retry_offer,
                               int soc_initiated,
                               MPS_Frame_t *rx_frame,
                               uint16_t *rx_seq)
{
  MPS_LinkHeader_t my_header;
  MPS_LinkHeader_t peer_header;
  uint8_t rx_wire[MPS_FRAME_MAX_WIRE_SIZE];
  uint16_t local_wire_len;
  uint16_t peer_wire_len;
  uint16_t total_wire_len;
  const uint8_t *tx_wire = NULL;
  int local_retry_acked;
  int peer_retry_acked;
  int payload_ret;
  int commit_result = 0;

  transaction_begin(link);
  link_header_build(link, offer_pending, retry_offer, &my_header);

  if (gpio_wait_value(link,
                      SOC_MPS_LINUX_GPIO_MCU_REQ,
                      1,
                      SOC_MPS_LINUX_REQ_TIMEOUT_MS) < 0) {
    perror("wait MCU_REQ high for header");
    if (errno == ETIMEDOUT) {
      link->stats.timeouts++;
    }
    goto fail;
  }

  if (gpio_write_value(SOC_MPS_LINUX_GPIO_SOC_ACK, 1) < 0) {
    goto fail;
  }
  usleep(SOC_MPS_LINUX_ACK_HOLD_US);

  if (spi_nss_assert(link) < 0) {
    goto fail;
  }
  if (header_exchange(link, &my_header, &peer_header) < 0) {
    link->stats.header_errors++;
    (void)spi_nss_release(link);
    goto fail;
  }
  if (spi_nss_release(link) < 0) {
    goto fail;
  }
  if (offer_pending != 0) {
    link->pending.attempted = 1U;
  }

  if (gpio_wait_value(link,
                      SOC_MPS_LINUX_GPIO_MCU_REQ,
                      0,
                      SOC_MPS_LINUX_REQ_TIMEOUT_MS) < 0) {
    perror("wait MCU_REQ low after header");
    if (errno == ETIMEDOUT) {
      link->stats.timeouts++;
    }
    goto fail;
  }
  if (soc_initiated != 0) {
    (void)gpio_write_value(SOC_MPS_LINUX_GPIO_SOC_INT, 0);
  }

  apply_peer_session_reset(link, &peer_header);
  if ((peer_header.flags & (MPS_LINK_FLAG_HAS_TX | MPS_LINK_FLAG_RETRY)) ==
      (MPS_LINK_FLAG_HAS_TX | MPS_LINK_FLAG_RETRY)) {
    link->stats.rx_retry_offers++;
  }
  local_retry_acked =
      MPS_LinkHeader_RetryWasAcknowledged(&my_header, peer_header.rx_ack_seq);
  peer_retry_acked =
      MPS_LinkHeader_RetryWasAcknowledged(&peer_header, my_header.rx_ack_seq);
  if ((link->ack_dirty != 0U) && (my_header.rx_ack_seq != 0U)) {
    link->ack_dirty = 0U;
  }
  acknowledge_pending_tx(link, peer_header.rx_ack_seq);

  local_wire_len = (local_retry_acked != 0) ? 0U : my_header.tx_wire_len;
  peer_wire_len = (peer_retry_acked != 0) ? 0U : peer_header.tx_wire_len;
  total_wire_len =
      (local_wire_len > peer_wire_len) ? local_wire_len : peer_wire_len;
  if (total_wire_len == 0U) {
    if (gpio_write_value(SOC_MPS_LINUX_GPIO_SOC_ACK, 0) < 0) {
      goto fail;
    }
    if (link->verbose != 0) {
      header_dump(&my_header, &peer_header);
      printf("payload phase: wire_clock_len=%u\n\n", total_wire_len);
    }
    link->stats.transactions++;
    transaction_end(link);
    return 0;
  }

  if (gpio_wait_value(link,
                      SOC_MPS_LINUX_GPIO_MCU_REQ,
                      1,
                      SOC_MPS_LINUX_REQ_TIMEOUT_MS) < 0) {
    perror("wait MCU_REQ high for payload");
    if (errno == ETIMEDOUT) {
      link->stats.timeouts++;
    }
    goto fail;
  }
  usleep(SOC_MPS_LINUX_REQ_READY_SETTLE_US);

  if ((offer_pending != 0) && (local_retry_acked == 0)) {
    tx_wire = link->pending.wire;
    link->pending.payload_sent = 1U;
  }
  if (spi_nss_assert(link) < 0) {
    goto fail;
  }
  payload_ret = payload_exchange(link, tx_wire, rx_wire, total_wire_len);
  if (spi_nss_release(link) < 0) {
    goto fail;
  }
  if (payload_ret < 0) {
    goto fail;
  }
  if (gpio_wait_value(link,
                      SOC_MPS_LINUX_GPIO_MCU_REQ,
                      0,
                      SOC_MPS_LINUX_REQ_TIMEOUT_MS) < 0) {
    perror("wait MCU_REQ low after payload");
    if (errno == ETIMEDOUT) {
      link->stats.timeouts++;
    }
    goto fail;
  }
  if (gpio_write_value(SOC_MPS_LINUX_GPIO_SOC_ACK, 0) < 0) {
    goto fail;
  }
  if (link->verbose != 0) {
    header_dump(&my_header, &peer_header);
    printf("payload phase: wire_clock_len=%u\n\n", total_wire_len);
  }

  if ((offer_pending != 0) && (local_retry_acked == 0)) {
    link->pending.ack_poll_deadline_ms =
        now_ms() + SOC_MPS_LINUX_TX_ACK_POLL_MS;
    link->pending.retry_deadline_ms = now_ms() + SOC_MPS_LINUX_TX_RETRY_MS;
    link->stats.tx_payload_attempts++;
    if (retry_offer != 0) {
      link->stats.tx_retries++;
    }
  }

  if ((peer_retry_acked == 0) &&
      ((peer_header.flags & MPS_LINK_FLAG_HAS_TX) != 0U)) {
    commit_result =
        received_frame_commit(link, &peer_header, rx_wire, rx_frame, rx_seq);
    if (commit_result < 0) {
      goto fail;
    }
  }

  link->stats.transactions++;
  transaction_end(link);
  return commit_result;

fail:
  if (soc_initiated != 0) {
    (void)gpio_write_value(SOC_MPS_LINUX_GPIO_SOC_INT, 0);
  }
  (void)spi_nss_release(link);
  if (link->verbose != 0) {
    soc_mps_link_linux_dump_gpio(link, "fail");
  }
  recover_bus(link);
  transaction_end(link);
  return 0;
}

static int process_mcu_initiated(SocMpsLinkLinux *link,
                                 int offer_pending,
                                 int retry_offer,
                                 MPS_Frame_t *rx_frame,
                                 uint16_t *rx_seq)
{
  return process_transaction(link,
                             offer_pending,
                             retry_offer,
                             0,
                             rx_frame,
                             rx_seq);
}

static int process_soc_initiated(SocMpsLinkLinux *link,
                                 int offer_pending,
                                 int retry_offer,
                                 MPS_Frame_t *rx_frame,
                                 uint16_t *rx_seq)
{
  if (gpio_write_value(SOC_MPS_LINUX_GPIO_SOC_INT, 1) < 0) {
    return -1;
  }
  usleep(SOC_MPS_LINUX_INT_HOLD_US);
  return process_transaction(link,
                             offer_pending,
                             retry_offer,
                             1,
                             rx_frame,
                             rx_seq);
}

static int pending_should_offer(const SocMpsLinkLinuxPendingTx *pending,
                                uint64_t now)
{
  if (pending->active == 0U) {
    return 0;
  }
  if ((pending->attempted == 0U) || (pending->payload_sent == 0U)) {
    return 1;
  }

  return (now >= pending->retry_deadline_ms) ? 1 : 0;
}

int soc_mps_link_linux_open(SocMpsLinkLinux *link,
                            const SocMpsLinkLinuxConfig *config)
{
  const char *device;
  uint8_t mode;
  uint32_t speed_hz;

  if ((link == NULL) || (config == NULL)) {
    errno = EINVAL;
    return -1;
  }

  device = (config->device != NULL) ? config->device
                                    : SOC_MPS_LINUX_SPI_DEVICE;
  mode = config->spi_mode;
  speed_hz = (config->speed_hz != 0U) ? config->speed_hz
                                      : SOC_MPS_LINUX_DEFAULT_SPEED_HZ;

  (void)memset(link, 0, sizeof(*link));
  link->spi_fd = -1;
  link->req_value_fd = -1;
  link->verbose = config->verbose;
  link->spi_speed_hz = speed_hz;
  link->next_tx_seq = MPS_LINK_SEQ_INITIAL;
  link->session_reset_pending = 1U;

  if (gpio_init_all(link) < 0) {
    soc_mps_link_linux_close(link);
    return -1;
  }

  link->spi_fd = spi_open_configured(device, mode, speed_hz);
  if (link->spi_fd < 0) {
    soc_mps_link_linux_close(link);
    return -1;
  }

  return 0;
}

void soc_mps_link_linux_close(SocMpsLinkLinux *link)
{
  if (link == NULL) {
    return;
  }

  (void)gpio_write_value(SOC_MPS_LINUX_GPIO_SOC_ACK, 0);
  (void)gpio_write_value(SOC_MPS_LINUX_GPIO_SOC_INT, 0);
  (void)spi_nss_release(link);
  if (link->req_value_fd >= 0) {
    (void)close(link->req_value_fd);
    link->req_value_fd = -1;
  }
  if (link->spi_fd >= 0) {
    (void)close(link->spi_fd);
    link->spi_fd = -1;
  }
}

void soc_mps_link_linux_request_stop(SocMpsLinkLinux *link)
{
  if (link != NULL) {
    if (link->in_transaction != 0) {
      link->stop_after_transaction = 1;
    } else {
      link->stop_requested = 1;
    }
  }
}

int soc_mps_link_linux_can_accept_tx(const SocMpsLinkLinux *link)
{
  return ((link != NULL) && (link->pending.active == 0U)) ? 1 : 0;
}

int soc_mps_link_linux_submit_tx(SocMpsLinkLinux *link,
                                 const MPS_Frame_t *frame)
{
  SocMpsLinkLinuxPendingTx *pending;

  if ((link == NULL) || (frame == NULL) || (link->pending.active != 0U)) {
    errno = EBUSY;
    return -1;
  }

  pending = &link->pending;
  (void)memset(pending, 0, sizeof(*pending));
  pending->frame = *frame;
  pending->seq = link->next_tx_seq;
  link->next_tx_seq = MPS_LinkSeq_Next(link->next_tx_seq);
  if (MPS_Frame_Encode(&pending->frame,
                       pending->wire,
                       sizeof(pending->wire),
                       &pending->wire_len) == 0U) {
    (void)memset(pending, 0, sizeof(*pending));
    errno = EINVAL;
    return -1;
  }
  pending->active = 1U;
  return 0;
}

int soc_mps_link_linux_has_pending_tx(const SocMpsLinkLinux *link)
{
  return ((link != NULL) && (link->pending.active != 0U)) ? 1 : 0;
}

int soc_mps_link_linux_service_once(SocMpsLinkLinux *link,
                                    MPS_Frame_t *rx_frame,
                                    uint16_t *rx_seq)
{
  uint64_t now;
  int offer_pending = 0;
  int retry_offer = 0;
  int req;

  if ((link == NULL) || (link->spi_fd < 0)) {
    errno = EINVAL;
    return -1;
  }
  if (link->stop_requested != 0) {
    errno = EINTR;
    return -1;
  }

  now = now_ms();
  req = gpio_read_value(SOC_MPS_LINUX_GPIO_MCU_REQ);
  if (req < 0) {
    return -1;
  }

  if (req != 0) {
    offer_pending = pending_should_offer(&link->pending, now);
    retry_offer =
        ((offer_pending != 0) && (link->pending.payload_sent != 0U)) ? 1 : 0;
    if ((retry_offer != 0) &&
        (link->pending.retries >= SOC_MPS_LINUX_TX_MAX_RETRIES)) {
      fprintf(stderr,
              "TX not acknowledged after %u retries: seq=%u\n",
              SOC_MPS_LINUX_TX_MAX_RETRIES,
              link->pending.seq);
      return -1;
    }
    if (retry_offer != 0) {
      link->pending.retries++;
    }
    return process_mcu_initiated(link,
                                 offer_pending,
                                 retry_offer,
                                 rx_frame,
                                 rx_seq);
  }

  if ((link->pending.active != 0U) &&
      ((pending_should_offer(&link->pending, now) != 0) ||
       ((link->pending.payload_sent != 0U) &&
        (now >= link->pending.ack_poll_deadline_ms)))) {
    offer_pending = pending_should_offer(&link->pending, now);
    retry_offer =
        ((offer_pending != 0) && (link->pending.payload_sent != 0U)) ? 1 : 0;
    if ((retry_offer != 0) &&
        (link->pending.retries >= SOC_MPS_LINUX_TX_MAX_RETRIES)) {
      fprintf(stderr,
              "TX not acknowledged after %u retries: seq=%u\n",
              SOC_MPS_LINUX_TX_MAX_RETRIES,
              link->pending.seq);
      return -1;
    }
    if (retry_offer != 0) {
      link->pending.retries++;
    }
    return process_soc_initiated(link,
                                 offer_pending,
                                 retry_offer,
                                 rx_frame,
                                 rx_seq);
  }

  if (link->ack_dirty != 0U) {
    return process_soc_initiated(link, 0, 0, rx_frame, rx_seq);
  }

  usleep(SOC_MPS_LINUX_WAIT_POLL_US);
  return 0;
}

void soc_mps_link_linux_get_stats(const SocMpsLinkLinux *link,
                                  SocMpsLinkLinuxStats *stats)
{
  if ((link == NULL) || (stats == NULL)) {
    return;
  }

  *stats = link->stats;
}

void soc_mps_link_linux_dump_stats(const SocMpsLinkLinux *link)
{
  if (link == NULL) {
    return;
  }

  printf("stats: transactions=%lu tx_payload_attempts=%lu tx_acked=%lu "
         "retries=%lu rx_committed=%lu duplicates=%lu rx_seq_errors=%lu "
         "rx_retry_offers=%lu header_errors=%lu payload_frame_errors=%lu "
         "payload_crc_errors=%lu timeouts=%lu recoveries=%lu\n",
         (unsigned long)link->stats.transactions,
         (unsigned long)link->stats.tx_payload_attempts,
         (unsigned long)link->stats.tx_acked,
         (unsigned long)link->stats.tx_retries,
         (unsigned long)link->stats.rx_committed,
         (unsigned long)link->stats.rx_duplicates,
         (unsigned long)link->stats.rx_sequence_errors,
         (unsigned long)link->stats.rx_retry_offers,
         (unsigned long)link->stats.header_errors,
         (unsigned long)link->stats.payload_frame_errors,
         (unsigned long)link->stats.payload_crc_errors,
         (unsigned long)link->stats.timeouts,
         (unsigned long)link->stats.recoveries);
}

void soc_mps_link_linux_dump_gpio(const SocMpsLinkLinux *link,
                                  const char *tag)
{
  int req = gpio_read_value(SOC_MPS_LINUX_GPIO_MCU_REQ);
  int ack = gpio_read_value(SOC_MPS_LINUX_GPIO_SOC_ACK);
  int intr = gpio_read_value(SOC_MPS_LINUX_GPIO_SOC_INT);
  int nss = gpio_read_value(SOC_MPS_LINUX_GPIO_SPI_NSS);

  printf("gpio %s: req=%d ack=%d int=%d nss=%d nss_soft=%d\n",
         (tag != NULL) ? tag : "-",
         req,
         ack,
         intr,
         nss,
         (link != NULL) ? link->nss_asserted : 0);
}
