/*
    ChibiOS port for INGCHIPS ING916 - Copyright (C) 2026 Ricardo Arcos

    Licensed under the Apache License, Version 2.0 (the "License");
    you may not use this file except in compliance with the License.
    You may obtain a copy of the License at

        http://www.apache.org/licenses/LICENSE-2.0

    Unless required by applicable law or agreed to in writing, software
    distributed under the License is distributed on an "AS IS" BASIS,
    WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
    See the License for the specific language governing permissions and
    limitations under the License.
*/

/**
 * @file    ING916/hal_lld.c
 * @brief   ING916 HAL subsystem low level driver source.
 *
 * Clocks are configured by the INGCHIPS platform before the app runs, so
 * hal_lld_init() only opens the clock gates of the peripherals the port
 * itself uses.
 *
 * @addtogroup HAL
 * @{
 */

#include "hal.h"
#include "peripheral_sysctrl.h"

/*===========================================================================*/
/* Driver local definitions.                                                 */
/*===========================================================================*/

/*===========================================================================*/
/* Driver exported variables.                                                */
/*===========================================================================*/

/*===========================================================================*/
/* Driver local variables and types.                                         */
/*===========================================================================*/

/*===========================================================================*/
/* Driver local functions.                                                   */
/*===========================================================================*/

/*===========================================================================*/
/* Driver interrupt handlers.                                                */
/*===========================================================================*/

/*===========================================================================*/
/* Driver exported functions.                                                */
/*===========================================================================*/

/**
 * @brief   Low level HAL driver initialization.
 *
 * @notapi
 */
void hal_lld_init(void) {

  /* GPIO and pin control clocks, needed by PAL.*/
  SYSCTRL_ClearClkGateMulti((1U << SYSCTRL_ITEM_APB_GPIO0) |
                            (1U << SYSCTRL_ITEM_APB_GPIO1) |
                            (1U << SYSCTRL_ITEM_APB_PinCtrl));

  ing916IrqInit();
}

/**
 * @brief   Current AHB (core) clock frequency in Hz.
 * @note    The platform may change it (PLATFORM_CFG_AUTO_REDUCE_CLOCK_FREQ),
 *          so it is read from the hardware each time.
 */
uint32_t ing916GetHClk(void) {

  return SYSCTRL_GetHClk();
}

/**
 * @brief   Leaves the application and starts the vendor USB bootloader.
 * @details Same entry as the stock firmware's updater command 0xC0: load MSP
 *          from word 0 of the bootloader image and jump to word 1. Before
 *          that, everything ChibiOS set up that could fire into code that
 *          is no longer running is turned off:
 *          - the SysTick interrupt (left counting, as the SDK's no-OS
 *            driver does),
 *          - pending SysTick and PendSV requests,
 *          - the interrupts registered through ing916IrqRegister().
 *          The core goes back to privileged thread mode on MSP with no FPU
 *          context, and interrupts are unmasked, as the stock firmware does
 *          when it jumps.
 */
void ing916JumpToBootloader(void) {
  const volatile uint32_t *bl = (const volatile uint32_t *)ING916_BOOTLOADER_BASE;
  uint32_t sp, entry;

  __disable_irq();

  SysTick->CTRL = SysTick_CTRL_ENABLE_Msk;          /* No TICKINT.*/
  SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;
  ing916IrqDisableAll();

  sp    = bl[0];
  entry = bl[1];

  /* From here on the stack must not be used: the switch to MSP, the new
     MSP value and the jump are done in one asm block.*/
  __asm volatile (
    "movs   r2, #0          \n"
    "msr    CONTROL, r2     \n"     /* MSP, privileged, no FPCA.*/
    "isb                    \n"
    "msr    MSP, %0         \n"
    "isb                    \n"
    "cpsie  i               \n"
    "bx     %1              \n"
    : : "r" (sp), "r" (entry) : "r2", "memory");

  while (true) {
  }
}

/** @} */
