#include "bootloader_config.h"
#include "stm32f4xx_hal.h"

#include <stdint.h>

typedef void (*BootJumpHandler_t)(void);

static uint8_t address_is_in_range(uint32_t addr, uint32_t start, uint32_t end)
{
  return ((addr >= start) && (addr < end)) ? 1U : 0U;
}

static uint8_t stack_pointer_is_valid(uint32_t addr)
{
  return ((addr >= BOOT_SRAM_BASE_ADDR) && (addr <= BOOT_SRAM_END_ADDR))
             ? 1U
             : 0U;
}

uint8_t Boot_AppIsValid(uint32_t app_base, uint32_t app_max)
{
  uint32_t initial_sp = *(const uint32_t *)app_base;
  uint32_t reset_handler = *(const uint32_t *)(app_base + 4UL);

  if ((initial_sp & 0x3UL) != 0UL) {
    return 0U;
  }
  if (stack_pointer_is_valid(initial_sp) == 0U) {
    return 0U;
  }
  if ((reset_handler & 0x1UL) == 0UL) {
    return 0U;
  }
  if (address_is_in_range(reset_handler & ~0x1UL,
                          app_base,
                          app_max) == 0U) {
    return 0U;
  }

  return 1U;
}

void Boot_JumpToApp(uint32_t app_base)
{
  uint32_t app_sp = *(const uint32_t *)app_base;
  uint32_t app_reset = *(const uint32_t *)(app_base + 4UL);
  BootJumpHandler_t app_entry = (BootJumpHandler_t)app_reset;

  HAL_RCC_DeInit();
  HAL_DeInit();

  __disable_irq();

  SysTick->CTRL = 0UL;
  SysTick->LOAD = 0UL;
  SysTick->VAL = 0UL;

  for (uint32_t i = 0U; i < 8U; i++) {
    NVIC->ICER[i] = 0xFFFFFFFFUL;
    NVIC->ICPR[i] = 0xFFFFFFFFUL;
  }

  SCB->VTOR = app_base;
  __set_MSP(app_sp);
  __DSB();
  __ISB();

  __enable_irq();
  app_entry();

  while (1) {
  }
}
