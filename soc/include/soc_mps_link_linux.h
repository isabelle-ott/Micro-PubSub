#ifndef SOC_MPS_LINK_LINUX_H
#define SOC_MPS_LINK_LINUX_H

#include "mps_protocol.h"

#include <signal.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef SOC_MPS_LINUX_SPI_DEVICE
#define SOC_MPS_LINUX_SPI_DEVICE "/dev/spidev2.0"
#endif

#ifndef SOC_MPS_LINUX_GPIO_MCU_REQ
#define SOC_MPS_LINUX_GPIO_MCU_REQ 26
#endif

#ifndef SOC_MPS_LINUX_GPIO_SOC_ACK
#define SOC_MPS_LINUX_GPIO_SOC_ACK 28
#endif

#ifndef SOC_MPS_LINUX_GPIO_SOC_INT
#define SOC_MPS_LINUX_GPIO_SOC_INT 27
#endif

#ifndef SOC_MPS_LINUX_GPIO_SPI_NSS
#define SOC_MPS_LINUX_GPIO_SPI_NSS 20
#endif

#define SOC_MPS_LINUX_SPI_BITS             8U
#define SOC_MPS_LINUX_DEFAULT_SPEED_HZ     100000U
#define SOC_MPS_LINUX_WAIT_POLL_US         100U
#define SOC_MPS_LINUX_REQ_TIMEOUT_MS       2000U
#define SOC_MPS_LINUX_NSS_SETUP_US         1000U
#define SOC_MPS_LINUX_ACK_HOLD_US          1000U
#define SOC_MPS_LINUX_INT_HOLD_US          100U
#define SOC_MPS_LINUX_REQ_READY_SETTLE_US  2000U
#define SOC_MPS_LINUX_TX_ACK_POLL_MS       10U
#define SOC_MPS_LINUX_TX_RETRY_MS          100U
#define SOC_MPS_LINUX_TX_MAX_RETRIES       3U
#define SOC_MPS_LINUX_RECOVERY_GUARD_MS    100U

typedef struct {
  uint32_t transactions;
  uint32_t tx_payload_attempts;
  uint32_t tx_acked;
  uint32_t tx_retries;
  uint32_t rx_committed;
  uint32_t rx_duplicates;
  uint32_t rx_sequence_errors;
  uint32_t rx_retry_offers;
  uint32_t header_errors;
  uint32_t payload_frame_errors;
  uint32_t payload_crc_errors;
  uint32_t timeouts;
  uint32_t recoveries;
} SocMpsLinkLinuxStats;

typedef struct {
  MPS_Frame_t frame;
  uint8_t wire[MPS_FRAME_MAX_WIRE_SIZE];
  uint16_t wire_len;
  uint16_t seq;
  uint8_t active;
  uint8_t attempted;
  uint8_t payload_sent;
  uint8_t retries;
  uint64_t ack_poll_deadline_ms;
  uint64_t retry_deadline_ms;
} SocMpsLinkLinuxPendingTx;

typedef struct {
  const char *device;
  uint8_t spi_mode;
  uint32_t speed_hz;
  int verbose;
} SocMpsLinkLinuxConfig;

typedef struct {
  int spi_fd;
  int req_value_fd;
  int nss_asserted;
  int verbose;
  uint32_t spi_speed_hz;
  volatile sig_atomic_t stop_requested;
  volatile sig_atomic_t stop_after_transaction;
  volatile sig_atomic_t in_transaction;
  uint16_t next_tx_seq;
  uint16_t last_committed_peer_seq;
  uint8_t ack_dirty;
  uint8_t session_reset_pending;
  SocMpsLinkLinuxPendingTx pending;
  SocMpsLinkLinuxStats stats;
} SocMpsLinkLinux;

int soc_mps_link_linux_open(SocMpsLinkLinux *link,
                            const SocMpsLinkLinuxConfig *config);
void soc_mps_link_linux_close(SocMpsLinkLinux *link);
void soc_mps_link_linux_request_stop(SocMpsLinkLinux *link);

int soc_mps_link_linux_can_accept_tx(const SocMpsLinkLinux *link);
int soc_mps_link_linux_submit_tx(SocMpsLinkLinux *link,
                                 const MPS_Frame_t *frame);
int soc_mps_link_linux_has_pending_tx(const SocMpsLinkLinux *link);

int soc_mps_link_linux_service_once(SocMpsLinkLinux *link,
                                    MPS_Frame_t *rx_frame,
                                    uint16_t *rx_seq);

void soc_mps_link_linux_get_stats(const SocMpsLinkLinux *link,
                                  SocMpsLinkLinuxStats *stats);
void soc_mps_link_linux_dump_stats(const SocMpsLinkLinux *link);
void soc_mps_link_linux_dump_gpio(const SocMpsLinkLinux *link,
                                  const char *tag);

#ifdef __cplusplus
}
#endif

#endif /* SOC_MPS_LINK_LINUX_H */
