#include "bootloader_config.h"
#include "gpio.h"
#include "main.h"
#include "mps_boot_flag.h"

#include <stdint.h>

uint8_t Boot_AppIsValid(uint32_t app_base, uint32_t app_max);
void Boot_JumpToApp(uint32_t app_base);
void SystemClock_Config(void);

typedef struct {
  MPS_BootSlot_t slot;
  uint32_t base;
  uint32_t max;
} BootSelection_t;

#define BOOT_UART_BRR_16MHZ_115200 (0x008BU)
#define BOOT_UART_BRR_84MHZ_115200 (0x02D9U)

static void boot_raw_uart_init(uint32_t brr)
{
  RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;
  RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
  (void)RCC->AHB1ENR;
  (void)RCC->APB2ENR;

  GPIOA->MODER &= ~((3UL << (9U * 2U)) | (3UL << (10U * 2U)));
  GPIOA->MODER |= ((2UL << (9U * 2U)) | (2UL << (10U * 2U)));
  GPIOA->OTYPER &= ~(GPIO_OTYPER_OT9 | GPIO_OTYPER_OT10);
  GPIOA->OSPEEDR |= ((3UL << (9U * 2U)) | (3UL << (10U * 2U)));
  GPIOA->PUPDR &= ~((3UL << (9U * 2U)) | (3UL << (10U * 2U)));
  GPIOA->AFR[1] &= ~((0xFUL << 4U) | (0xFUL << 8U));
  GPIOA->AFR[1] |= ((7UL << 4U) | (7UL << 8U));

  USART1->CR1 = 0U;
  USART1->CR2 = 0U;
  USART1->CR3 = 0U;
  USART1->BRR = brr;
  USART1->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;
}

static void boot_raw_putc(char ch)
{
  while ((USART1->SR & USART_SR_TXE) == 0U) {
  }
  USART1->DR = (uint8_t)ch;
}

static void boot_raw_puts(const char *text)
{
  while ((text != NULL) && (*text != '\0')) {
    boot_raw_putc(*text);
    text++;
  }

  while ((USART1->SR & USART_SR_TC) == 0U) {
  }
}

static void boot_raw_put_hex32(uint32_t value)
{
  static const char hex[] = "0123456789ABCDEF";

  for (int shift = 28; shift >= 0; shift -= 4) {
    boot_raw_putc(hex[(value >> (uint32_t)shift) & 0xFUL]);
  }
}

static const char *boot_slot_name(MPS_BootSlot_t slot)
{
  switch (slot) {
  case MPS_BOOT_SLOT_A:
    return "A";
  case MPS_BOOT_SLOT_B:
    return "B";
  default:
    return "NONE";
  }
}

static BootSelection_t boot_select_slot(void)
{
  const MPS_BootFlag_t *flag =
      (const MPS_BootFlag_t *)(uintptr_t)BOOT_FLAG_BASE_ADDR;
  BootSelection_t selection = {
      MPS_BOOT_SLOT_A,
      BOOT_APP_A_BASE_ADDR,
      BOOT_APP_A_MAX_ADDR,
  };

  boot_raw_puts("[BOOT] flag magic=0x");
  boot_raw_put_hex32(flag->magic);
  boot_raw_puts(" crc=0x");
  boot_raw_put_hex32(flag->crc32);
  boot_raw_puts("\r\n");

  if (MPS_BootFlag_IsValid(flag) == 0U) {
    boot_raw_puts("[BOOT] flag invalid, default A\r\n");
    return selection;
  }

  if (flag->active_slot == MPS_BOOT_SLOT_B) {
    selection.slot = MPS_BOOT_SLOT_B;
    selection.base = BOOT_APP_B_BASE_ADDR;
    selection.max = BOOT_APP_B_MAX_ADDR;
  }

  boot_raw_puts("[BOOT] flag active=");
  boot_raw_puts(boot_slot_name(selection.slot));
  boot_raw_puts(" pending=");
  boot_raw_puts(boot_slot_name((MPS_BootSlot_t)flag->pending_slot));
  boot_raw_puts(" confirmed=0x");
  boot_raw_put_hex32(flag->confirmed);
  boot_raw_puts("\r\n");

  return selection;
}

static void boot_fail_blink(void)
{
  while (1) {
    HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_RESET);
    for (volatile uint32_t i = 0U; i < 1200000U; i++) {
    }
    HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_SET);
    for (volatile uint32_t i = 0U; i < 1200000U; i++) {
    }
  }
}

static void boot_min_gpio_init(void)
{
  RCC->AHB1ENR |= RCC_AHB1ENR_GPIOFEN;
  RCC->AHB1ENR |= RCC_AHB1ENR_GPIOCEN;
  (void)RCC->AHB1ENR;

  GPIOF->MODER &= ~((3UL << (9U * 2U)) | (3UL << (10U * 2U)));
  GPIOF->MODER |= ((1UL << (9U * 2U)) | (1UL << (10U * 2U)));
  GPIOF->OTYPER &= ~(GPIO_OTYPER_OT9 | GPIO_OTYPER_OT10);
  GPIOF->OSPEEDR &= ~((3UL << (9U * 2U)) | (3UL << (10U * 2U)));
  GPIOF->PUPDR &= ~((3UL << (9U * 2U)) | (3UL << (10U * 2U)));
  GPIOF->BSRR = GPIO_BSRR_BS9;
  GPIOF->BSRR = GPIO_BSRR_BR10;

  GPIOC->MODER &= ~(3UL << (4U * 2U));
  GPIOC->MODER |= (1UL << (4U * 2U));
  GPIOC->OTYPER &= ~GPIO_OTYPER_OT4;
  GPIOC->OSPEEDR |= (3UL << (4U * 2U));
  GPIOC->PUPDR &= ~(3UL << (4U * 2U));
  GPIOC->BSRR = GPIO_BSRR_BR4;
}

static void boot_uart_wait_tx_done(void)
{
  while ((USART1->SR & USART_SR_TC) == 0U) {
  }
}

int main(void)
{
  BootSelection_t app;

  boot_raw_uart_init(BOOT_UART_BRR_16MHZ_115200);
  boot_raw_puts("\r\nRAW0 boot entry\r\n");

  HAL_Init();
  boot_raw_puts("RAW1 hal init\r\n");

  SystemClock_Config();
  boot_raw_uart_init(BOOT_UART_BRR_84MHZ_115200);
  boot_raw_puts("RAW2 clock init\r\n");

  boot_min_gpio_init();
  boot_raw_puts("RAW3 gpio init\r\n");

  app = boot_select_slot();

  boot_raw_puts("[BOOT] selected slot=");
  boot_raw_puts(boot_slot_name(app.slot));
  boot_raw_puts(" base=0x");
  boot_raw_put_hex32(app.base);
  boot_raw_puts("\r\n");
  boot_raw_puts("[BOOT] app sp=0x");
  boot_raw_put_hex32(*(const uint32_t *)app.base);
  boot_raw_puts(" reset=0x");
  boot_raw_put_hex32(*(const uint32_t *)(app.base + 4UL));
  boot_raw_puts("\r\n");

  if (Boot_AppIsValid(app.base, app.max) == 0U) {
    boot_raw_puts("[BOOT] selected app invalid\r\n");
    if ((app.slot == MPS_BOOT_SLOT_B) &&
        (Boot_AppIsValid(BOOT_APP_A_BASE_ADDR, BOOT_APP_A_MAX_ADDR) != 0U)) {
      boot_raw_puts("[BOOT] fallback app_a\r\n");
      app.slot = MPS_BOOT_SLOT_A;
      app.base = BOOT_APP_A_BASE_ADDR;
      app.max = BOOT_APP_A_MAX_ADDR;
    } else {
      boot_fail_blink();
    }
  }

  if (Boot_AppIsValid(app.base, app.max) == 0U) {
    boot_raw_puts("[BOOT] no valid app\r\n");
    boot_fail_blink();
  }

  boot_raw_puts("[BOOT] app valid slot=");
  boot_raw_puts(boot_slot_name(app.slot));
  boot_raw_puts("\r\n");
  boot_raw_puts("[BOOT] jump app\r\n");
  boot_uart_wait_tx_done();
  for (volatile uint32_t i = 0U; i < 240000U; i++) {
  }

  Boot_JumpToApp(app.base);
  boot_fail_blink();
}

void Error_Handler(void)
{
  __disable_irq();
  boot_raw_puts("[BOOT] error\r\n");
  boot_fail_blink();
}
