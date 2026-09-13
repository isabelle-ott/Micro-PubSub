/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32f4xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define BUG_LED_Pin GPIO_PIN_9
#define BUG_LED_GPIO_Port GPIOF
#define sysLED_Pin GPIO_PIN_10
#define sysLED_GPIO_Port GPIOF
#define SPI1_REQ_Pin GPIO_PIN_4
#define SPI1_REQ_GPIO_Port GPIOC
#define SPI1_ACK_Pin GPIO_PIN_5
#define SPI1_ACK_GPIO_Port GPIOC
#define SPI1_INT_Pin GPIO_PIN_1
#define SPI1_INT_GPIO_Port GPIOB
#define SPI1_INT_EXTI_IRQn EXTI1_IRQn
#define Log_TX1_Pin GPIO_PIN_9
#define Log_TX1_GPIO_Port GPIOA
#define Log_RX1_Pin GPIO_PIN_10
#define Log_RX1_GPIO_Port GPIOA

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
