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
 * Hardware tests for the port's HAL drivers, over a USB serial port
 * (CDC-ACM, pid.codes test ID 1209:0001). One command per line:
 *
 *   info       clocks, uptime, ADC factory calibration
 *   gpt        GPTD1-3 on each clock source: continuous, one-shot, polled
 *   wdg        watchdog fed for 3 s (no reset expected), then stopped
 *   wdg bite   watchdog not fed: the chip resets within about 0.5 s
 *   adc        channels 4 and 9 (1.2 V reference), linear and circular
 *   boot       jump to the vendor bootloader
 *
 * 60 s without a command, 20 s without a USB host, or a command still
 * running after 30 s (a driver stuck) jump to the bootloader: commands run
 * in a thread below the one watching the time. Results are text lines;
 * "FAIL" marks a check that failed.
 */

#include <string.h>

#include "ch.h"
#include "hal.h"
#include "chprintf.h"
#include "platform_api.h"
#include "peripheral_sysctrl.h"
#include "ing916_rescue.h"
#include "usbcfg.h"

#define START_FAIL_DELAY_MS         1500U
#define CONFIGURE_TIMEOUT_MS        20000U
#define IDLE_TIMEOUT_MS             60000U
#define COMMAND_TIMEOUT_MS          30000U

static BaseSequentialStream *out = (BaseSequentialStream *)&SDU1;

/* Runs on the platform's stack, before the platform starts the OS.*/
void ing916_app_init(void) {
  ing916RescueInit();
}

static uint32_t us_now(void) {
  return (uint32_t)platform_get_us_time();
}

static void leave(void) {
  usbDisconnectBus(&USBD1);
  USBD1.otg->GAHBCFG &= ~GAHBCFG_GINTMSK;
  SYSCTRL_USBPhyConfig(0, 0);
  chThdSleepMilliseconds(500);
  usbConnectBus(&USBD1);
  ing916JumpToBootloader();
}

/*===========================================================================*/
/* info                                                                      */
/*===========================================================================*/

static void cmd_info(void) {
  chprintf(out, "hclk %lu pclk %lu slow %lu Hz\r\n",
           (unsigned long)SYSCTRL_GetHClk(), (unsigned long)SYSCTRL_GetPClk(),
           (unsigned long)SYSCTRL_GetSlowClk());
  chprintf(out, "uptime %lu ms\r\n",
           (unsigned long)TIME_I2MS(chVTGetSystemTime()));
  chprintf(out, "adc factory calibration %s\r\n",
           ing916AdcFactoryReady() ? "yes" : "no");
}

/*===========================================================================*/
/* gpt                                                                       */
/*===========================================================================*/

static volatile uint32_t gpt_count;

static void gpt_cb(GPTDriver *gptp) {
  (void)gptp;
  gpt_count++;
}

/* Measured rate of the 32 kHz clock, which is approximate: timings on
   it are checked against this.*/
static uint32_t rt_hz;

static void measure_rt(GPTDriver *gptp) {
  static const GPTConfig cfg = {.frequency = ING916_GPT_FREQ_32K,
                                .callback = gpt_cb};
  uint32_t t0, us;

  gptStart(gptp, &cfg);
  t0 = us_now();
  gptPolledDelay(gptp, 3277U);
  us = us_now() - t0;
  gptStop(gptp);
  rt_hz = (uint32_t)((3277ULL * 1000000U + us / 2U) / us);
}

static bool gpt_test(GPTDriver *gptp, const char *name, uint32_t freq,
                     const char *src) {
  GPTConfig cfg = {.frequency = freq, .callback = gpt_cb};
  uint32_t interval = freq / 1000U;
  uint32_t hz = freq == ING916_GPT_FREQ_32K ? rt_hz : freq;
  uint32_t t0, us, expected, n, c0, c1, lo, hi;
  bool ok = true;

  gptStart(gptp, &cfg);

  /* Continuous, 1 ms period, for about 200 ms.*/
  gpt_count = 0U;
  t0 = us_now();
  gptStartContinuous(gptp, interval);
  chThdSleepMilliseconds(5);
  c0 = gptGetCounterX(gptp);
  chThdSleepMilliseconds(195);
  c1 = gptGetCounterX(gptp);
  gptStopTimer(gptp);
  us = us_now() - t0;
  n = gpt_count;
  expected = (uint32_t)(((uint64_t)us * hz) / ((uint64_t)interval * 1000000U));
  if ((n + 2U < expected) || (n > expected + 2U)) {
    ok = false;
  }
  chprintf(out, "%s %s %lu Hz (real %lu): continuous %lu ticks in %lu us (expected %lu)%s, counter %lu %lu\r\n",
           name, src, (unsigned long)freq, (unsigned long)hz,
           (unsigned long)n, (unsigned long)us,
           (unsigned long)expected, ok ? "" : " FAIL",
           (unsigned long)c0, (unsigned long)c1);

  /* One-shot, 5 ms.*/
  gpt_count = 0U;
  gptStartOneShot(gptp, interval * 5U);
  chThdSleepMilliseconds(20);
  n = gpt_count;
  if ((n != 1U) || (gptp->state != GPT_READY)) {
    ok = false;
  }
  chprintf(out, "%s %s: one-shot %lu tick(s), state %s%s\r\n", name, src,
           (unsigned long)n, gptp->state == GPT_READY ? "ready" : "not ready",
           ((n == 1U) && (gptp->state == GPT_READY)) ? "" : " FAIL");

  /* Polled, 5 ms.*/
  lo = (uint32_t)((interval * 5ULL * 1000000U) / hz) - 100U;
  hi = lo + 400U;
  t0 = us_now();
  gptPolledDelay(gptp, interval * 5U);
  us = us_now() - t0;
  if ((us < lo) || (us > hi)) {
    ok = false;
  }
  chprintf(out, "%s %s: polled %lu ticks took %lu us%s\r\n", name, src,
           (unsigned long)(interval * 5U), (unsigned long)us,
           ((us >= lo) && (us <= hi)) ? "" : " FAIL");

  gptStop(gptp);
  return ok;
}

/* The polled delay's steps by hand, bounded, with the registers.*/
static void cmd_gpt(void) {
  static const struct {
    GPTDriver   *gptp;
    const char  *name;
  } timers[] = {{&GPTD1, "GPTD1"}, {&GPTD2, "GPTD2"}, {&GPTD3, "GPTD3"}};
  bool ok = true;
  unsigned i;

  measure_rt(&GPTD1);
  chprintf(out, "32 kHz clock measured at %lu Hz%s\r\n", (unsigned long)rt_hz,
           ((rt_hz > 31000U) && (rt_hz < 34000U)) ? "" : " FAIL");
  ok &= (rt_hz > 31000U) && (rt_hz < 34000U);
  for (i = 0U; i < 3U; i++) {
    ok &= gpt_test(timers[i].gptp, timers[i].name, SYSCTRL_GetPClk(), "pclk");
    ok &= gpt_test(timers[i].gptp, timers[i].name, 2000000U, "osc/12");
    ok &= gpt_test(timers[i].gptp, timers[i].name, ING916_GPT_FREQ_32K, "32k");
  }
  chprintf(out, "gpt %s\r\n", ok ? "ok" : "FAIL");
}

/*===========================================================================*/
/* wdg                                                                       */
/*===========================================================================*/

static void cmd_wdg(bool bite) {
  static const WDGConfig fed = {
    .stage1 = ING916_WDG_STAGE1_1S, .stage2 = ING916_WDG_STAGE2_500MS
  };
  static const WDGConfig starved = {
    .stage1 = ING916_WDG_STAGE1_250MS, .stage2 = ING916_WDG_STAGE2_250MS
  };
  unsigned i;

  if (bite) {
    chprintf(out, "wdg: not fed, expect a reset in about 0.5 s\r\n");
    chThdSleepMilliseconds(50);
    wdgStart(&WDGD1, &starved);
    for (i = 0U; i < 30U; i++) {
      chThdSleepMilliseconds(100);
      chprintf(out, "%u ms: ctrl %08lx st %08lx\r\n", (i + 1U) * 100U,
               (unsigned long)APB_WDT->Ctrl, (unsigned long)APB_WDT->St);
    }
    wdgStop(&WDGD1);
    chprintf(out, "wdg bite: no reset after 3 s FAIL\r\n");
    return;
  }
  wdgStart(&WDGD1, &fed);
  for (i = 0U; i < 10U; i++) {
    chThdSleepMilliseconds(300);
    wdgReset(&WDGD1);
  }
  wdgStop(&WDGD1);
  chprintf(out, "wdg: fed every 300 ms for 3 s (timeout 1.5 s), no reset\r\n");
  chThdSleepMilliseconds(2000);
  chprintf(out, "wdg: stopped, no reset 2 s later\r\nwdg ok\r\n");
}

/*===========================================================================*/
/* adc                                                                       */
/*===========================================================================*/

#define ADC_DEPTH                   8U
#define ADC_CIRC_DEPTH              16U

static adcsample_t samples[2U * ADC_DEPTH];
static adcsample_t circ[ADC_CIRC_DEPTH];
static volatile uint32_t adc_halves, adc_fulls;

static void adc_circ_cb(ADCDriver *adcp) {
  if (adcIsBufferComplete(adcp)) {
    adc_fulls++;
  }
  else {
    adc_halves++;
  }
}

static void cmd_adc(void) {
  static const ADCConfig cfg = {.clkdiv = 0U};
  static const ADCConversionGroup lin = {
    .circular = false, .num_channels = 2U, .end_cb = NULL, .error_cb = NULL,
    .channels = (1U << 4) | (1U << ING916_ADC_CH_VREF), .loop_delay = 0x49BU
  };
  static const ADCConversionGroup cg = {
    .circular = true, .num_channels = 1U, .end_cb = adc_circ_cb,
    .error_cb = NULL, .channels = 1U << ING916_ADC_CH_VREF,
    .loop_delay = 0x49BU
  };
  static const uint8_t chs[2] = {4U, ING916_ADC_CH_VREF};
  uint32_t t0, us;
  msg_t msg;
  bool ok = true;
  unsigned c, i;

  t0 = us_now();
  adcStart(&ADCD1, &cfg);
  us = us_now() - t0;
  chprintf(out, "adc: start (calibration) took %lu us, factory data %s\r\n",
           (unsigned long)us, ing916AdcFactoryReady() ? "yes" : "no");

  memset(samples, 0xFF, sizeof(samples));
  t0 = us_now();
  msg = adcConvert(&ADCD1, &lin, samples, ADC_DEPTH);
  us = us_now() - t0;
  chprintf(out, "adc: linear %u x %u samples in %lu us, %s\r\n",
           (unsigned)ADC_DEPTH, 2U, (unsigned long)us,
           msg == MSG_OK ? "ok" : "FAIL");
  if (msg != MSG_OK) {
    ok = false;
  }
  for (c = 0U; c < 2U; c++) {
    uint32_t sum = 0U, lo = 0xFFFFU, hi = 0U;
    for (i = 0U; i < ADC_DEPTH; i++) {
      uint32_t s = samples[i * 2U + c];
      sum += s;
      lo = s < lo ? s : lo;
      hi = s > hi ? s : hi;
    }
    if (hi > ING916_ADC_MAX) {
      ok = false;
    }
    chprintf(out, "adc: ch%u avg %lu min %lu max %lu = %lu mV%s\r\n",
             (unsigned)chs[c], (unsigned long)(sum / ADC_DEPTH),
             (unsigned long)lo, (unsigned long)hi,
             (unsigned long)(adcING916ToVolts((adcsample_t)(sum / ADC_DEPTH)) *
                             1000.0f),
             hi > ING916_ADC_MAX ? " FAIL (unfilled)" : "");
  }

  adc_halves = 0U;
  adc_fulls = 0U;
  adcStartConversion(&ADCD1, &cg, circ, ADC_CIRC_DEPTH);
  chThdSleepMilliseconds(100);
  adcStopConversion(&ADCD1);
  if ((adc_fulls == 0U) || (adc_halves + 1U < adc_fulls) ||
      (adc_halves > adc_fulls + 1U)) {
    ok = false;
  }
  chprintf(out, "adc: circular 100 ms: %lu halves, %lu fulls, last %u\r\n",
           (unsigned long)adc_halves, (unsigned long)adc_fulls,
           (unsigned)circ[ADC_CIRC_DEPTH - 1U]);

  adcStop(&ADCD1);
  chprintf(out, "adc %s\r\n", ok ? "ok" : "FAIL");
}

/*===========================================================================*/
/* Main.                                                                     */
/*===========================================================================*/

static void run(const char *line) {
  if (strcmp(line, "info") == 0) {
    cmd_info();
  }
  else if (strcmp(line, "gpt") == 0) {
    cmd_gpt();
  }
  else if (strcmp(line, "wdg") == 0) {
    cmd_wdg(false);
  }
  else if (strcmp(line, "wdg bite") == 0) {
    cmd_wdg(true);
  }
  else if (strcmp(line, "adc") == 0) {
    cmd_adc();
  }
  else if (strcmp(line, "boot") == 0) {
    chprintf(out, "bootloader\r\n");
    chThdSleepMilliseconds(100);
    leave();
  }
  else if (line[0] != '\0') {
    chprintf(out, "commands: info gpt wdg \"wdg bite\" adc boot\r\n");
  }
}

/* Activity, for the watcher.*/
static volatile systime_t last_activity;
static volatile systime_t command_started;
static volatile bool command_running;

static THD_WORKING_AREA(wa_console, 2048);
static THD_FUNCTION(console_thread, arg) {
  static char line[32];
  size_t len = 0U;

  (void)arg;
  chRegSetThreadName("console");
  while (true) {
    uint8_t ch;

    if (chnReadTimeout(&SDU1, &ch, 1U, TIME_MS2I(500)) != 1U) {
      continue;
    }
    last_activity = chVTGetSystemTime();
    if ((ch == '\r') || (ch == '\n')) {
      line[len] = '\0';
      command_started = chVTGetSystemTime();
      command_running = true;
      run(line);
      command_running = false;
      len = 0U;
      last_activity = chVTGetSystemTime();
    }
    else if (len < sizeof(line) - 1U) {
      line[len++] = (char)ch;
    }
  }
}

int main(void) {
  systime_t start;

  halInit();
  chSysInit();

  sduObjectInit(&SDU1);
  sduStart(&SDU1, &serusbcfg);
  if (usbStart(serusbcfg.usbp, &usbcfg) != HAL_RET_SUCCESS) {
    chThdSleepMilliseconds(START_FAIL_DELAY_MS);
    ing916JumpToBootloader();
  }
  usbConnectBus(serusbcfg.usbp);

  start = chVTGetSystemTime();
  while (USBD1.state != USB_ACTIVE) {
    if (chVTTimeElapsedSinceX(start) > TIME_MS2I(CONFIGURE_TIMEOUT_MS)) {
      leave();
    }
    chThdSleepMilliseconds(100);
  }

  /* Commands below this thread, which keeps the timeouts.*/
  last_activity = chVTGetSystemTime();
  chThdCreateStatic(wa_console, sizeof(wa_console), NORMALPRIO - 1,
                    console_thread, NULL);
  while (true) {
    chThdSleepMilliseconds(500);
    if (command_running) {
      if (chVTTimeElapsedSinceX(command_started) >
          TIME_MS2I(COMMAND_TIMEOUT_MS)) {
        leave();
      }
    }
    else if (chVTTimeElapsedSinceX(last_activity) >
             TIME_MS2I(IDLE_TIMEOUT_MS)) {
      leave();
    }
  }
}
