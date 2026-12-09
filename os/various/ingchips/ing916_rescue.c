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


#include "ch.h"
#include "hal.h"
#include "platform_api.h"
#include "ing916_rescue.h"

#define RESCUE_MAGIC                0x52455343U     /* "RESC" */

/* .ram0 is not cleared at startup, so this survives a soft reset.*/
static volatile uint32_t rescue_flag __attribute__((section(".ram0")));

/**
 * @brief   Gets to the bootloader from wherever the failure happened.
 * @details In thread mode it jumps straight there. In an interrupt it sets
 *          the rescue flag and resets, so the next boot jumps (this depends
 *          on RAM surviving platform_reset(), not verified yet).
 */
void ing916Rescue(void) {

  __disable_irq();
  if (__get_IPSR() == 0U) {
    ing916JumpToBootloader();
  }
  rescue_flag = RESCUE_MAGIC;
  platform_reset();
  while (true) {
  }
}

static void rescue_from_thread(void) {

  ing916JumpToBootloader();
}

/* `data` points to the exception frame (r0-r3, r12, lr, pc, xpsr), as the
   stock firmware's handler reads it. If the fault came from thread code,
   the frame's return address is replaced so that the exception return
   resumes in rescue_from_thread() instead of the faulting code. Whether
   the platform returns from the exception after this callback is not
   known; if it does not, the CPU stays in the platform's dead loop.*/
static uint32_t cb_hard_fault(void *data, void *user_data) {
  uint32_t *frame = (uint32_t *)data;

  (void)user_data;
  if (((uint32_t)frame >= 0x20000000U) && ((uint32_t)frame < 0x2000E000U) &&
      ((SCB->ICSR & SCB_ICSR_RETTOBASE_Msk) != 0U)) {
    frame[6] = (uint32_t)rescue_from_thread & ~1U;      /* pc */
    frame[7] = 0x01000000U;                             /* xpsr: Thumb */
    return 0U;
  }
  ing916Rescue();
  return 0U;
}

static uint32_t cb_assertion(void *data, void *user_data) {

  (void)data;
  (void)user_data;
  ing916Rescue();
  return 0U;
}

/**
 * @brief   CH_CFG_SYSTEM_HALT_HOOK target.
 */
void ing916RescueHaltHook(const char *reason) {

  (void)reason;
  ing916Rescue();
}

/**
 * @brief   Checks the rescue flag and installs the fault callbacks.
 * @note    Runs on the platform's stack, before the platform starts the OS:
 *          call it from ing916_app_init().
 */
void ing916RescueInit(void) {

  if (rescue_flag == RESCUE_MAGIC) {
    rescue_flag = 0U;
    ing916JumpToBootloader();
  }
  rescue_flag = 0U;

  platform_set_evt_callback(PLATFORM_CB_EVT_HARD_FAULT, cb_hard_fault, NULL);
  platform_set_evt_callback(PLATFORM_CB_EVT_ASSERTION, cb_assertion, NULL);
}
