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
 * @file    ING916/hal_lld.h
 * @brief   ING916 HAL subsystem low level driver header.
 *
 * @addtogroup HAL
 * @{
 */

#ifndef HAL_LLD_H
#define HAL_LLD_H

#include "ing916_registry.h"
#include "ing916_irq.h"

/*===========================================================================*/
/* Driver constants.                                                         */
/*===========================================================================*/

/**
 * @brief   Platform name.
 */
#define PLATFORM_NAME           "ING916"

/*===========================================================================*/
/* Driver pre-compile time settings.                                         */
/*===========================================================================*/

/*===========================================================================*/
/* Derived constants and error checks.                                       */
/*===========================================================================*/

#if !defined(ING916_MCUCONF)
#error "Using a wrong mcuconf.h file, ING916_MCUCONF not defined"
#endif

/*===========================================================================*/
/* Driver data structures and types.                                         */
/*===========================================================================*/

/*===========================================================================*/
/* Driver macros.                                                            */
/*===========================================================================*/

/**
 * @name    Clock points
 * @{
 */
#define CLK_HCLK                0U      /**< AHB (core) clock.*/
#define CLK_ARRAY_SIZE          1U
/** @} */

/**
 * @brief   Returns the frequency of a clock point in Hz.
 */
#define hal_lld_get_clock_point(clkpt)                                      \
  ((clkpt) == CLK_HCLK ? ing916GetHClk() : 0U)

/*===========================================================================*/
/* External declarations.                                                    */
/*===========================================================================*/

#ifdef __cplusplus
extern "C" {
#endif
  void hal_lld_init(void);
  uint32_t ing916GetHClk(void);
  void ing916JumpToBootloader(void);
#ifdef __cplusplus
}
#endif

#endif /* HAL_LLD_H */

/** @} */
