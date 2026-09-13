#ifndef __SPI_TEST_H
#define __SPI_TEST_H

#include <stdint.h>

/* GPIO wiggle test — verify all 4 handshake pins with scope/LED */
void MPS_Test_GPIOWiggle(void);

/* SPI raw pattern test — send distinctive byte patterns for scope verification */
void MPS_Test_SPIPattern(void);

/* Transport handshake test — single-shot send, trigger scope on NSS falling edge */
void MPS_Test_TransportHandshake(void);

/* Transport continuous loop — repeated sends for steady waveform viewing */
void MPS_Test_TransportLoop(void);

/* STM32 internal Flash OTA storage smoke test; use only on reserved sector. */
void MPS_Test_OtaFlashStorageSmoke(void);

/* OTA topic adapter -> STM32 Flash 4KB end-to-end board test. */
void MPS_Test_OtaTopicFlash4KB(void);

#endif /* __SPI_TEST_H */
