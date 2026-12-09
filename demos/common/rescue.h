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


/*
 * Crash rescue for the demos: on a fault, a platform assertion or a ChibiOS
 * halt, get to the vendor USB bootloader so the keyboard can be reflashed.
 *
 * Call rescue_init() from ing916_app_init(), and set
 *   #define CH_CFG_SYSTEM_HALT_HOOK(reason) rescue_halt_hook(reason)
 * in chconf.h (with an extern declaration).
 */

#ifndef RESCUE_H
#define RESCUE_H

#ifdef __cplusplus
extern "C" {
#endif
  void rescue_init(void);
  void rescue(void);
  void rescue_halt_hook(const char *reason);
#ifdef __cplusplus
}
#endif

#endif /* RESCUE_H */
