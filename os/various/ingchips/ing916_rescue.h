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
 * @file    ing916_rescue.h
 * @brief   Crash rescue: on a fault, a platform assertion or a ChibiOS halt,
 *          get to the vendor USB bootloader so the keyboard can be reflashed.
 * @details Call ing916RescueInit() from ing916_app_init(), and set
 *          @code
 *          #define CH_CFG_SYSTEM_HALT_HOOK(reason) {                        \
 *            extern void ing916RescueHaltHook(const char *r);                \
 *            ing916RescueHaltHook(reason);                                   \
 *          }
 *          @endcode
 *          in chconf.h.
 */

#ifndef ING916_RESCUE_H
#define ING916_RESCUE_H

#ifdef __cplusplus
extern "C" {
#endif
  void ing916RescueInit(void);
  void ing916Rescue(void);
  void ing916RescueHaltHook(const char *reason);
#ifdef __cplusplus
}
#endif

#endif /* ING916_RESCUE_H */
