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
 * @file    ING916/ing916_registry.h
 * @brief   ING916 capabilities registry.
 *
 * @addtogroup HAL
 * @{
 */

#ifndef ING916_REGISTRY_H
#define ING916_REGISTRY_H

/*===========================================================================*/
/* Platform capabilities.                                                    */
/*===========================================================================*/

/**
 * @name    ING916 capabilities
 * @{
 */
/* GPIO: 42 pads, GPIO0 = pads 0..20, GPIO1 = pads 21..41.*/
#define ING916_GPIO_PADS                    42U
#define ING916_GPIO1_FIRST_PAD              21U
#define ING916_GPIO_PADS_PER_PORT           21U

/* SysTick external reference clock (the 32 kHz real time clock).*/
#define ING916_SYSTICK_REF_HZ               32768U

/* USB: Synopsys DWC2 compatible core.*/
#define ING916_HAS_USB                      TRUE
#define ING916_USB_BASE                     0x40180000U

/* Vendor USB bootloader (GMK68 / P75 firmware layout).*/
#define ING916_BOOTLOADER_BASE              0x02078000U
/** @} */

#endif /* ING916_REGISTRY_H */

/** @} */
