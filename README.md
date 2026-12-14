# ChibiOS port for the INGCHIPS ING916 (ING9168x)

This is a ChibiOS/RT port for the INGCHIPS ING9168x, the chip in the ZUOYA GMK68 and PMO P75 keyboards. Its goal is QMK
support: QMK runs on ARM chips through ChibiOS.

**Status: QMK runs on it on a GMK68 (2026-12-09)**: the keyboard boots, enumerates as a QMK keyboard over the port's USB
driver and types ([QMK](#qmk) below). The kernel, the system tick, GPIO (PAL), interrupt routing and the USB device driver
are therefore exercised by QMK. The self-test, the USB test and the flash test also pass on the GMK68 (see
[Assumptions](#assumptions)).

The first boot failed on a platform assertion: the vendor platform allocates 2496 bytes before the kernel starts (most of it
a 64 x 32 byte message queue) and the early arena was 2048 bytes. `ING916_GEN_OS_EARLY_ARENA_SIZE` is now 4096.

> **Set up the recovery path before flashing anything from here.** The vendor bootloader can only be entered from a running app, and
> a firmware that crashes early leaves no way back without one. The test images try hard to end in the bootloader (see below),
> but they can't cover every failure. The recovery path is the ING916 ROM loader plus SWD, **tested on a GMK68 on 2026-12-09**:
> the whole flash was backed up and the app area rewritten over SWD with a Raspberry Pi Pico as the probe, and the keyboard
> booted from it. The procedure is in [gmk68flash's RECOVERY.md](https://github.com/rarcos/gmk68flash/blob/main/RECOVERY.md):
> hold the GPIO0 strap and tap the RS (reset) pad, then use `swd_dump.py` and `swd_flash.py`. The strap (GPIO0) and SWD (GPIO3,
> GPIO4) are keyboard matrix columns, reachable from the switch sockets. The test images leave those pins alone.

## How the port fits on the chip

The ING916 doesn't boot the app directly. It boots the INGCHIPS **platform binary** (at 0x02002000), which owns the vector
table and the Bluetooth stack. The platform then calls the app:

1. It calls word 1 of the app image (0x02027000) like a C function, on its own stack. The return value must point to a
   `gen_os_driver_t`: the platform's interface to whatever OS the app runs (timers, tasks, queues, critical sections).
2. Later it calls `os_start()` from that driver. `os_start()` never returns.

The port splits ChibiOS's startup across those two calls (`crt0_ing916.S`):

| Step | What happens |
| --- | --- |
| `Reset_Handler` | FPU setup, `.data`/`.bss`, `__early_init()`, constructors, then `ing916_app_entry()`, which returns the driver. Runs on the platform's stack and returns to the platform. |
| `os_start` | Moves thread code to the ChibiOS process stack (PSP) and exceptions to the ChibiOS main stack (MSP), then calls `main()`. From here on it is an ordinary ChibiOS application: `halInit()`, `chSysInit()`. |

### Interrupts

The vector table stays the platform's. Interrupts reach ChibiOS in two ways:

* **SysTick, PendSV, SVC**: the platform forwards them to the driver's `tick_isr`, `pendsv_isr` and `svc_isr`. In the v2.3.39
  platform binary these forwarders are pure tail-jumps (`ldr r0, [driver, #64]; bx r0`), so the ChibiOS handlers run exactly as
  if the hardware had entered them.
* **Peripheral IRQs**: callbacks registered with `platform_set_irq_callback()` (`ing916IrqRegister()`). The platform's
  dispatcher calls `callbacks[type].f(user_data)` on the exception stack. ChibiOS ISRs work there because the ARMv7-M port's IRQ
  epilogue (ChibiOS RT 7.0) decides whether to reschedule from `SCB->ICSR.RETTOBASE` and works on PSP only.

The platform's own handlers may call OS services (`event_set`, `queue_send_msg`) from interrupts it owns, where no ChibiOS
epilogue runs. For those, the driver signals with I-class calls and pends a spare IRQ (`ING916_RESCHEDULE_IRQ`, the unused PDM
block) whose handler is only a prologue and an epilogue: that is where the reschedule happens.

This needs two kernel settings, which the port checks:

* `CORTEX_SIMPLIFIED_PRIORITY TRUE`: the kernel lock is PRIMASK and ISR exits switch through PendSV. The platform's
  interrupts can't be kept above a BASEPRI threshold, since they call into the OS.
* `CH_CFG_ST_TIMEDELTA 0` (periodic tick) with a tick rate that divides 32768, e.g. 1024 Hz. SysTick runs from the 32 kHz real
  time clock, as in the SDK's own RTOS ports. The platform takes that clock from an internal RC oscillator by default;
  on the GMK68 it ran 10.6% fast untuned (self-test 2 failed, QMK's timer counted 33.2 s in 30 s). `hal_lld_init()`
  tunes it with `platform_rt_rc_auto_tune()` (about 250 ms at start-up), after which QMK's timer is within 0.2% of the
  host's clock. `ING916_TUNE_RT_RC = FALSE` skips it, for a board with a 32768 Hz crystal.

### USB

The USB block (0x40180000) is a Synopsys DWC2 core, full speed only. `hal_usb_lld.c` is a ChibiOS USB driver for it, with the
same structures and API as ChibiOS's OTGv1 driver (STM32), so QMK's endpoint initializers work unchanged. It differs from
OTGv1 in how data moves:

* **Buffer DMA mode, not FIFO (slave) mode.** The SDK driver, and so the stock keyboard firmware, only ever uses DMA mode: the
  stock firmware touches no FIFO window at 0x40181000, and the SDK's register map has none. DMA mode is the one known to work
  on this chip.
* **One packet at a time through per-endpoint bounce buffers.** The DMA engine needs word-aligned buffers and QMK passes any
  address; at keyboard data rates the copy costs nothing. Packets are at most 64 bytes, and isochronous endpoints are not
  supported.
* **EP0 follows the SDK's sequence.** EP0 OUT stays armed at all times (SETUP count 3, its bounce buffer as DMA target), NAKed
  for data until a request asks for data; SETUP packets are accepted regardless and read from the start of the buffer.
* Core setup, FIFO layout (RX 64 words, 32 words per IN endpoint) and FIFO flushing copy the SDK's register sequences.

Endpoints 0 to 5. At start the driver sets the USB clock to 48 MHz (PLL / n, failing `usbStart()` if the PLL is not a multiple
of 48 MHz), raises the AHB clock to PLL/4 if it is under 30 MHz (as the SDK's USB example does), switches pads 16/17 to USB and
enables the PHY's D+ pull-up. Every busy wait in the driver is bounded.

### Flash (settings storage)

`hal_efl_lld.c` is a ChibiOS EFL driver, the interface QMK's wear-leveling storage (`WEAR_LEVELING_DRIVER = embedded_flash`)
uses for keymaps and VIA data.

* **It exposes only the settings area**, not the chip's flash: by default 0x02069000–0x02076FFF, 14 sectors of 4 KB, the
  sectors the stock P75 firmware itself erases and rewrites at run time. Offset 0 of the device is 0x02069000, so no call through
  the driver can reach the platform binary, the app or the bootloader. The sector just below the bootloader (0x02077000) is used
  by neither stock firmware and is left out in case the bootloader uses it. The window can be moved with `ING916_EFL_BASE` /
  `ING916_EFL_SIZE` in `mcuconf.h`; compile-time checks keep it clear of the app area and the bootloader.
* **Erase and program use the SDK's routines** (`BSP/eflash.c`), which call the chip's mask ROM, and are called the same way
  the stock firmware calls them: sector erase with interrupts enabled (the stock firmware does the same, so the ROM must handle
  it), page programming with interrupts masked per page, then a cache flush so memory-mapped reads see the new data.
* **Erases block.** `flashStartEraseSector()` returns when the sector is erased; `flashQueryErase()` returns the result.
* Programming can only clear bits. Setting a 0 bit back to 1 fails with `FLASH_ERROR_PROGRAM` and writes nothing, which is what
  wear leveling expects. Source data may be anywhere: it is copied to RAM first, as the ROM requires.

For QMK, the device size has to be given explicitly: `WEAR_LEVELING_EFL_FLASH_SIZE = ING916_EFL_SIZE`.

### Timers, watchdog and ADC

Each is off until `mcuconf.h` enables it (`ING916_GPT_USE_TMR0`/`1`/`2`, `ING916_WDG_USE_WDT`, `ING916_ADC_USE_SADC`).
All three pass `demos/ING916-haltest` on the GMK68 (2026-12-14).

* **GPT** (`hal_gpt_lld.c`): GPTD1–3 are the APB timers TMR0–2, each on its channel 0 as a 32-bit down counter. The clock
  is picked from `GPTConfig.frequency`: the APB clock, the 24 MHz oscillator divided by 1 to 15 (one divider shared by the
  three timers, so all timers on it need the same frequency), or the real-time 32 kHz clock (`ING916_GPT_FREQ_32K`).
  That clock is nominal: on the GMK68 it is the platform's calibrated internal RC oscillator, measured at 32.0 kHz, and
  `SYSCTRL_GetCLK32k()` does not report it (it says 24000 Hz). A timer's status bit only sets while its interrupt is
  enabled, so `gptPolledDelay()` enables the interrupt and masks it in the NVIC instead.
* **WDG** (`hal_wdg_lld.c`): the two-stage watchdog. `WDGConfig` gives the stage lengths as `ING916_WDG_STAGE1_*` (2 ms to
  65536 s) and `ING916_WDG_STAGE2_*` (4 to 500 ms); the chip resets when `wdgReset()` isn't called for both stages together.
  The lengths are nominal at 32768 Hz, so about 2 % longer on the GMK68. The watchdog has its own clock gate,
  `SYSCTRL_ITEM_APB_WDT`: ingsoc's `SYSCTRL_ClkGate_APB_WDT` alias names TMR0's gate, and with only that one open the
  watchdog never counts.
* **ADC** (`hal_adc_lld.c`): the 14-bit SAR ADC, channels 0–11 (`ADCConversionGroup.channels` is a bit mask; channel 9 is
  the 1.2 V reference). Linear and circular conversions, with half and full callbacks; samples are stored in channel order.
  `adcStart()` runs the SDK's calibration (about 2 ms, busy-waiting), using the chip's factory data when there is a valid
  copy (`ing916AdcFactoryReady()`); `adcING916ToVolts()` converts a calibrated sample. `ing916_sdk_adc.c` builds the SDK's
  ADC code with read-only factory-data getters: the SDK's own ones rewrite the factory data sector when they find no valid
  copy, and the port never writes that sector.

### Serial, SPI, I2C and PWM

Each is off until `mcuconf.h` enables it (`ING916_SERIAL_USE_UART0`/`1`, `ING916_SPI_USE_SPI0`/`1`,
`ING916_I2C_USE_I2C0`/`1`, `ING916_PWM_USE_PWM0`/`1`/`2`). Each config names its pads (`ING916_NO_PAD` for none). The pin
controller allows each function on some pads only: on the GMK68, pads 0, 2–4, 7–10, 12–15, 21, 22, 31, 34 and 35 carry
every UART, SPI and I2C function, and of the pads the keyboard leaves free only 1, 5 and 6 do (the HAL test's `pads` lists
them). A refused pad fails `spiStart()` and `pwmStart()`, and is a failed debug check in `sdStart()` and `i2cStart()`.

A GPIO or UART RX input reads 0 from a pad whose output driver is on, so a pad can't read back its own output: a
loopback needs two pads wired together. The HAL test gets them from the GMK68's matrix, with keys held down (see [the HAL test](#the-hal-test)).

* **Serial** (`hal_serial_lld.c`): SD1 and SD2 are UART0 and UART1 (ARM PL011), on the 24 MHz oscillator, up to
  1.5 Mbit/s. `SerialConfig` gives the speed, the pads, the frame (`ING916_SD_LCR_*`: 5 to 8 data bits, parity, two stop
  bits; 0 is 8N1) and an internal loopback. RX is pulled up. Interrupt driven through the FIFOs; the RX
  interrupt level is at bit 8 of `FifoSelect` (bit 3 on ARM's PL011), as the SDK writes it.
* **SPI** (`hal_spi_v2_lld.c`, HAL SPI v2, so `HAL_LLD_SELECT_SPI_V2`): SPID1 is the AHB controller SPI0, SPID2 the APB one
  SPI1 (Andes ATCSPI200), as masters. SCK is 24 MHz, or 12 MHz divided by 1 to 255; frames of 1 to 32 bits, modes 0–3,
  MSB or LSB first. The controller samples MISO with its clock input, which has to be routed (from the SCK pad, as the
  SDK's `PINCTRL_SelSpiPins()` does when given the clock pad; unrouted, nothing is received), so reception needs an
  SCK pad. Chip select is a PAL line through `spiSelect()`. A command moves at most 512 frames, so the driver
  chains them; at 24 MHz the FIFO refills leave gaps between frames (1000 bytes take about 800 µs, 333 µs on the wire).
* **I2C** (`hal_i2c_lld.c`): I2CD1 and I2CD2 are I2C0 and I2C1 (Andes ATCIIC100), as masters with 7-bit addresses, up to
  1 MHz, with the pads' pull-ups. A write, a read, or a write then a read after a repeated start, each of 1 to 256 bytes.
  A missing ACK is `I2C_ACK_FAILURE`, lost arbitration `I2C_ARBITRATION_LOST`; a timeout resets the controller, and the
  driver then needs `i2cStop()` and `i2cStart()`.
* **PWM** (`hal_pwm_lld.c`, the enhanced API: `pwmStart()` returns a status): PWMD1–3 are the PWM block's three channels,
  one ChibiOS channel each, on output A, with its complement on output B if `pad_b` is set. The counter runs from the
  24 MHz oscillator divided by 1 to 15 or from the 32 kHz clock (`ING916_PWM_FREQ_32K`); the block has one clock, so a
  driver started at another frequency while one runs is refused. The block has no interrupts: callbacks are refused.

Checked with `demos/ING916-haltest` on the GMK68 (2026-12-14):

* Serial: internal loopback at 9600 to 1 Mbit/s, 8N1 and 8E1; over a key (pad 8 to pad 21) at 9600, 115200, 115200 8E1
  and 460800 (1 Mbit/s is past what the key carries), both UARTs.
* SPI: timing and transfers longer than one command; over a key (MOSI pad 8, MISO pad 21), both controllers: 8, 12, 16
  and 32-bit frames, all four modes, LSB first, 100 and 500 kHz (2 MHz is past what the key carries), send, receive,
  ignore and a polled frame.
* I2C: the NACK on an empty bus at 100 kHz, 400 kHz and 1 MHz, with the time it takes; recovery after a timeout. Nothing
  was attached, so no transfer to a device has been checked.
* PWM: all three channels over a key: idle, disabled and active-low levels, B as the complement of A, duty within 1 %
  of 25, 50, 75 and 90 %, widths 0 and the full period, a period change, the 32 kHz clock; with period 4 the output
  is 8 kHz and widths 1 and 3 give 25 and 75 %, so a period of N counts is N and the output is active for exactly the
  width. The shared clock.
* Refused pads fail `spiStart()` and `pwmStart()` and leave the drivers stopped.

### Power saving

`ing916_power.c` follows the SDK's RT-Thread and LiteOS ports: the idle thread (`CH_CFG_IDLE_LOOP_HOOK` calling
`ing916PowerIdle()`) hands the ticks until the next virtual timer to
`platform_pre_suppress_ticks_and_sleep_processing()`, then calls `platform_pre_sleep_processing()` and
`platform_post_sleep_processing()`, inside which the platform sleeps. It asks the app whether deep sleep is allowed
(`ing916_power_config_t.prepare`); otherwise the chip only waits for an interrupt. ChibiOS stays in tick mode: a sleep
never goes past the first timer, and the ticks that went by are added to the system time afterwards. What the app must
do: call `ing916PowerStart()` (and `ing916PowerStop()`), give the idle thread a stack for the platform's sleep code
(`PORT_IDLE_THREAD_STACK_SIZE`, 1024 in the HAL test), start the BLE controller (`ing916BleStart()`) before allowing
deep sleep, let the BLE host thread wait long enough for the chip to sleep (`ING916_BLE_HOST_IDLE_TICKS`, or
`ing916BleSetIdleTicks()` at run time), and stop the HAL drivers other than PAL and ST before allowing deep sleep,
starting them again from a thread once it ends (`wakeup` runs inside the platform's sleep: it may only read
registers and call I-class functions, to signal a thread; the idle thread reschedules after it). The pin snapshot
kept across a deep sleep (`ing916PinsSave()`) includes the GPIO interrupt and debounce settings, so GPIO interrupts
set as wake-ups stay set.

Measured with the HAL test's `ds` on the GMK68 (2026-12-14):

* Plain sleep (deep sleep refused, USB connected): over 10 s of 1 s sleeps the system time differs from the same sleeps
  without power saving by 0.8 ms in all; the chip slept 94 % of the time, woken about every millisecond (USB). The
  SDK ports' way of counting the time asleep, with the SysTick reloaded for the whole period, made the system time run
  ten times too fast here: the platform's sleep procedure changes the SysTick. The port times each sleep with
  `platform_get_us_time()` instead, both ends taken on a SysTick count, and converts with the clock's calibration value
  (the system tick counts the RC clock, 32692 to 32837 Hz after the start-up tune, so 1000 ms of system time is
  997–1002 ms of real time with or without power saving).
* Deep sleep (USB stopped, BLE controller running, nothing connected): over 7 s, 27 deep sleeps of up to 500 ms (the
  test's other thread wakes twice a second), 98 % of the time asleep, each woken by the platform's timer, and USB back
  after. Each deep sleep loses 35–170 us of system time. After every deep sleep the clock gates (`CguCfg` 3 and 5),
  the port's reschedule interrupt (PDM) and the FPU's `FPCCR` had changed; the port puts them back, with the pins
  (the GPIO retention holds them during the sleep). The AHB clock was back at 112 MHz.
* Without the BLE controller started, the first deep sleep never ended (the platform's sleep timer needs it), and
  neither did one with a flash write in `prepare`. A USB replug reset the chip both times, with the battery
  connected.
* The platform's automatic clock reduction (`PLATFORM_CFG_AUTO_REDUCE_CLOCK_FREQ`, on by default) stops USB while the
  chip sleeps: the host loses the device. Turn it off while USB is in use.

On the GMK68 with QMK (2026-12-14, keyboard/zuoya/gmk68 on the `gmk68_wireless` branch: deep sleep while the radio
sleeps, the matrix columns and the USB VBUS pin as wake-up sources, the BLE host running with nothing connected or
advertising): a key and plugging the cable both woke the chip from deep sleep; 143 sleeps of up to 1020 ticks (1 s),
all deep, 93.0 s asleep of 93.4 s.

### Memory

Same layout as the stock GMK68 firmware, so the platform and vendor bootloader see what they expect:

| Range | Use |
| --- | --- |
| 0x02002000 | platform binary, noos_mini bundle v2.3.39 |
| 0x02027000 – 0x02069000 | app image (ends below the P75 firmware's first settings sector) |
| 0x02069000 – 0x02077000 | settings area, the flash driver's device |
| 0x02078000 | vendor USB bootloader |
| 0x20000000 – 0x200043B4 | platform RAM |
| 0x200043B8 – 0x2000DE08 | app RAM: exception stack, main() stack, data, bss, heap |

Calls into the platform go to fixed addresses, generated from the bundle's `apis.json` (`tools/apis2ld.py`). The linker
warns "Forcing branch to absolute symbol in Thumb mode" for each one; the targets were checked and are correct (functions
in platform RAM get a long-branch veneer).

## Files

| Path | What |
| --- | --- |
| `os/common/startup/ARMCMx/compilers/GCC/crt0_ing916.S` | App header and the two-stage startup |
| `os/common/startup/ARMCMx/compilers/GCC/ld/ING9168xx_app.ld` | Memory layout |
| `os/common/startup/ARMCMx/compilers/GCC/mk/startup_ing916.mk` | Startup makefile fragment |
| `os/common/startup/ARMCMx/devices/ING916/cmparams.h` | Cortex-M4F parameters |
| `os/hal/ports/INGCHIPS/ING916/` | HAL port: `hal_lld`, interrupt routing (`ing916_irq`), ST (SysTick), PAL (GPIO), USB (`hal_usb_lld`, registers in `ing916_otg.h`), flash (`hal_efl_lld`), timers (`hal_gpt_lld`), watchdog (`hal_wdg_lld`), ADC (`hal_adc_lld`, calibration through `ing916_sdk_adc.c`), serial (`hal_serial_lld`), SPI (`hal_spi_v2_lld`), I2C (`hal_i2c_lld`), PWM (`hal_pwm_lld`) |
| `os/hal/ports/INGCHIPS/ING916/ing916_sdk_*.c` | Compile the SDK sources the port uses, with their warnings off (QMK builds with `-Werror`) |
| `os/common/ext/INGCHIPS/` | The INGCHIPS SDK files the port needs, unmodified, from the pinned commit (`tools/vendor_sdk.sh`) |
| `os/various/ingchips/ing916_gen_os.c` | The `gen_os_driver_t` on ChibiOS, and the BLE host thread (built by the port's `platform.mk`) |
| `os/various/ingchips/ing916_power.c` | The platform's power saving under ChibiOS: the idle hook that hands idle periods to the platform's sleep and deep sleep, the system time across a sleep, and what a deep sleep loses (pins, clock gates, interrupts, a core setting) saved and put back. Optional, see [Power saving](#power-saving) |
| `os/various/ingchips/ing916_rescue.c` | Optional crash rescue: fault, assertion or halt → vendor bootloader. Used by the demos and the QMK board. It records what happened in `ing916_crash` first; with `-DING916_RESCUE_STOP=TRUE` it stops there instead, for a debugger to read over SWD |
| `os/various/ingchips/ing916_2p4g.c` | Optional open driver for INGCHIPS's proprietary 2.4 GHz mode (master side), described in `docs/ING916_2P4G.md`; used by the GMK68's 2.4 GHz link with its stock dongle |
| `boards/ZUOYA_GMK68/` | Board files (known pads only, nothing configured yet) |
| `demos/ING916-selftest/` | Self-test image |
| `demos/ING916-usb-cdc/` | USB test image: a serial port that echoes |
| `demos/ING916-efl/` | Flash driver test image |
| `demos/ING916-haltest/` | HAL driver test image (GPT, WDG, ADC, serial, SPI, I2C, PWM): a serial console over USB |
| `tools/fetch_deps.sh` | Fetches QMK (with its ChibiOS), and the full INGCHIPS SDK, at pinned commits into `ext/` |
| `tools/vendor_sdk.sh` | Refreshes `os/common/ext/INGCHIPS` from the SDK checkout |
| `tools/apis2ld.py` | Platform API addresses → linker script |
| `tools/mkupdate.py` | App image → vendor update file (128-byte `INGCHIPS` header + app) |

The port uses the SDK's register definitions, eight of its FWlib drivers (sysctrl, pinctrl, gpio; ssp, dma and pwm for
drivers that use the SPI controller with DMA, such as QMK's WS2812 driver, dma needing pwm; keyscan for the key
scanner; adc for the ADC's calibration), its flash routines (`BSP/eflash.c`) and the platform bundle's API list, which are
Apache-2.0 like ChibiOS's HAL. The files it needs (listed in `tools/vendor_sdk.sh`) are
copied into `os/common/ext/INGCHIPS`, so the port builds without an SDK checkout. `ing916_otg.h` is derived from ChibiOS's
OTGv1 register header.

## Building

```sh
tools/fetch_deps.sh                 # once: ext/qmk_firmware (for its ChibiOS) and ext/ING918XX_SDK_SOURCE
cd demos/ING916-selftest            # or demos/ING916-usb-cdc, demos/ING916-efl, demos/ING916-haltest
make
```

Needs `arm-none-eabi-gcc` and Python 3. The demos only need ChibiOS from `ext/qmk_firmware`; the SDK checkout is only for
`tools/vendor_sdk.sh`. Output in `build/` (names for the self-test):

* `ing916_selftest.bin`: the raw app image, for 0x02027000.
* `ing916_selftest_update.bin`: the update file for `gmk68flash.py`. Its header carries the chip ID and HW/SW strings the
  bootloader checks; by default they are those of the update files the GMK68 3057 accepts (`ING91680C_TB`,
  `HS_KB_WH_V01`, `V0.0.1`; `mkupdate.py` reproduces the P75 port's update file byte for byte). `make UPDATE_TEMPLATE=FILE`
  takes them from another update file instead.

The linker prints "Forcing branch to absolute symbol in Thumb mode" for calls into the platform API. That is expected: the
symbols come from `apis.json` as plain addresses, all with the Thumb bit set, so the calls are right.

## QMK

QMK uses this repository as a submodule, `lib/chibios-ing916`, in the `gmk68` branch of
[rarcos/qmk_firmware](https://github.com/rarcos/qmk_firmware). On the QMK side:

* `platforms/chibios/mcu_selection.mk`: the `ING916` processor. It takes the startup files, `platform.mk` and the linker
  script from this port (`platform.mk` honours a preset `STARTUP_MK` and an `MCU_LDSCRIPT_PATH`).
* `platforms/chibios/vendors/INGCHIPS/`: `GPn` pin names (GPIO*n* of the chip), generation of `platform_syms.ld`, and a
  `*_update.bin` next to the `.bin`.
* `platforms/chibios/boards/GENERIC_ING9168XX/`: kernel settings the port needs (1024 Hz periodic tick,
  `CORTEX_SIMPLIFIED_PRIORITY`, heap and dynamic threads for gen_os), the crash rescue, and the wear-leveling size.
* `keyboards/zuoya/gmk68/`: the keyboard. Matrix 5×17 `ROW2COL` read by the chip's key scanner (`matrix.c`, through
  this port's `ing916_sdk_keyscan.c`), 65% ANSI layout, VIA, EEPROM in flash, `QK_BOOT`/bootmagic → vendor bootloader,
  RGB Matrix on the 68 LEDs.
* `platforms/chibios/drivers/vendor/INGCHIPS/ING916/ws2812_vendor.c`: a WS2812 driver on the AHB SPI controller with
  DMA (this port's `ing916_sdk_ssp.c`, `_dma.c` and `_pwm.c`), four SPI bits per LED bit, as the stock firmware drives
  the GMK68's LEDs.

**Don't time delays with the DWT cycle counter.** A debugger can stop it: pyOCD writes DEMCR = 0 when it detaches,
which clears TRCENA. QMK's matrix delay (`wait_us()`, then `chSysPolledDelayX()`) spun on it forever, and the keyboard
froze while still on USB. The GMK68 now counts instructions instead (qmk_firmware 40c1c4277b).

To build QMK against a local checkout of the port instead of the submodule, pass `CHIBIOS_ING916=/path/to/chibios-ing916`.

## The self-test

The keyboard has no debug output, so the self-test reports its result through **when it jumps to the vendor bootloader**
(USB 36b0:33ff). Time it from power-up with `gmk68flash.py list`, then reflash the real firmware right away.

| Bootloader appears | Meaning |
| --- | --- |
| after ~4–5 s | All tests passed |
| after ~10–12 s | A test failed. The test number is in `selftest_result.failed_test`, readable over SWD |
| in under 1 s | The system tick doesn't run, or a fault, assertion or ChibiOS halt happened |
| after ~20 s | A test hung (a guard thread gave up) |
| never | Something the self-test can't catch, see below. Recovery needs SWD or the ROM loader |

The tests:

1. The system tick runs (timed with the core cycle counter, so a dead tick can't hang the test).
2. The tick rate matches the core clock within 3%, which confirms the 32768 Hz SysTick reference.
3. 1000 thread switches through semaphores.
4. A ChibiOS ISR registered as a platform IRQ callback preempts `main()` with the thread it wakes.
5. A handler without ChibiOS prologue/epilogue, like the platform's own, gets its woken thread scheduled through
   `ing916RequestReschedule()`.
6. Heap allocation.
7. A virtual timer fires on time.

What it can't catch: a hang with interrupts masked; a fault that the platform doesn't return from after calling the fault
callback; a fault inside an interrupt if RAM doesn't survive `platform_reset()`; anything before `ing916_app_init()`.

## The USB test

`demos/ING916-usb-cdc` is ChibiOS's serial-over-USB demo on this driver: a CDC-ACM device with the pid.codes test ID
**1209:0001** that echoes back what it receives. It uses control transfers in both directions, bulk IN and OUT, and an
interrupt IN endpoint. Like the self-test, it ends in the vendor bootloader, and when it does tells how far it got:

| What the host sees | Meaning |
| --- | --- |
| Bootloader ~3 s after power-up | `usbStart()` failed: no 48 MHz USB clock from the PLL |
| 1209:0001 attaches, then the bootloader after ~20 s | The host never configured the device: enumeration problem (`dmesg`) |
| `/dev/ttyACMx` | Enumeration works. Typed text comes back (e.g. `picocom /dev/ttyACM0`). Sending `boot` jumps to the bootloader, so does 60 s without data |
| Bootloader at once | A fault, assertion or ChibiOS halt |
| Nothing at all | A hang; recovery needs SWD or the ROM loader |

Before jumping, it detaches from the bus with the PHY off for 500 ms (a soft disconnect alone left the host holding the
old device, see below), then leaves the USB block running with its interrupt masked, the way the stock firmware leaves it.

To see what the driver does during enumeration, build with `ING916_USB_TRACE` (the demo: `make
'UDEFS=$(PLATFORMDEFS_ING916) -DING916_USB_TRACE=TRUE'`; QMK: `EXTRAFLAGS="-DING916_USB_TRACE=TRUE"`). The driver then
records its first 128 events in `ing916_usb_trace`: bus resets, enumeration done, suspend and wake-up, SETUP packets, IN
starts, EP0 OUT completions and stalls with the function that called them. gmk68flash's `swd_usbtrace.py` reads and
decodes it over SWD. Normal builds leave it out.

## The flash test

`demos/ING916-efl` erases and programs **only the last sector of the settings area** (0x02076000). The stock P75 firmware
keeps settings there too, so going back to the stock firmware afterwards may reset some of them. It reports the same way as
the self-test:

| Bootloader appears | Meaning |
| --- | --- |
| after ~4–5 s | All tests passed |
| after ~10–12 s | A test failed; the number is in `efl_result.failed_test` (SWD) |
| in under 1 s | A fault, assertion or ChibiOS halt |
| after ~20 s | A test hung |

The tests:

1. The descriptor is the settings window, erased-is-one.
2. A sector erase, timed, then checked both by `flashVerifyErase()` and by reading.
3. A 2-byte write (QMK's wear leveling writes 4 bytes at a time; the ROM routine takes any size), read back from the memory map and through the driver.
4. An unaligned 3-byte write leaves the bytes around it erased.
5. 300 bytes across a 256-byte page boundary.
6. Clearing more bits of a written byte works; setting a bit back to 1 is refused and leaves the byte as it was.
7. Programming from data stored in flash.
8. A second erase leaves the sector clean.
9. The neighbouring sector is unchanged.

`efl_result` also records the erase time in core cycles and the system ticks counted during it, which shows how far an erase
holds up interrupts (readable over SWD).

## The HAL test

`demos/ING916-haltest` is a serial console over USB (CDC-ACM, pid.codes test ID 1209:0001), one command per line:

| Command | Test |
| --- | --- |
| `info` | Clocks, uptime, whether the ADC factory calibration is there |
| `gpt` | Measures the 32 kHz clock, then GPTD1–3 on each clock source (APB, 24 MHz / 12, 32 kHz): ticks of a 1 ms continuous run against `platform_get_us_time()`, a one-shot, a polled delay |
| `wdg` | The watchdog fed every 300 ms for 3 s, then stopped: no reset |
| `wdg bite` | The watchdog not fed: the chip resets after about 0.5 s and comes back as the test app |
| `adc` | Channels 4 (the GMK68's battery divider) and 9 (1.2 V reference), linear, then 100 ms circular counting callbacks |
| `pads` | Which UART, SPI, I2C and PWM outputs and inputs each free pad and each matrix pad can carry |
| `uart` | SD1 and SD2 in internal loopback: 115200 (200 bytes), 1 Mbit/s (256), 9600 (20) and 8E1, each checked for content, errors and time on the wire |
| `spi` | SPID1 and SPID2 with no MISO: 1000 bytes at 24 MHz, 600 at 1 MHz, 32-bit frames; send, receive and ignore; a refused pad fails `spiStart()` and a good start follows |
| `pwm` | The PWM block's shared clock: a second driver at another frequency is refused, at the same one accepted; a refused pad fails `pwmStart()` and frees the clock |
| `i2c` | I2CD1 and I2CD2 on pads 1 and 5 with nothing attached: a write, a read and a write-then-read are NACKed in about 10 SCL periods at 100 kHz, 400 kHz and 1 MHz; SDA held low times out, and a restart recovers |
| `keys` | Waits up to 60 s for S and E to be held, then runs the pad paths over them (below) |
| `efl` | How long flash operations hold off interrupts, on the settings window's first sector (0x02069000, used by neither the stock firmware nor QMK's wear leveling): a sector erase, a 256-byte program across a page, a second erase, each with the longest gap between the calls of a 10 kHz timer interrupt and the system ticks counted |
| `ds light N` | N seconds (up to 14) of 1 s sleeps with the platform's power saving on, deep sleep refused: each sleep timed with `platform_get_us_time()` against the same sleeps without power saving, measured just before (`ds off N` runs those alone); `ds lightr N` leaves the platform's automatic clock reduction on |
| `ds deep N` | The same with deep sleep allowed (up to 7 s): USB is stopped for the run and started again after, `dsr` prints the results. Key S (row high, column as a wake-up source) wakes the chip early. Needs the BLE controller (`ble` starts it, with no profile) |
| `dsf`, `dst` | Checkpoints of the last `ds` run, saved in flash at 0x02069000 once a second (they survive a USB that stops answering); the power saving trace (`ING916_POWER_TRACE`) found in RAM at boot, if RAM survived the reset |
| `boot` | Leave for the vendor bootloader |

`keys` uses the matrix as wiring: S joins row pad 8 to column pad 21 and E joins row pad 7 to column pad 22, through the
key's diode. The row drives the high level and the column's pull-down the low one, so the column falls slowly; `keys`
measures the fall and counts speeds past what it allows as expected failures. Over S it checks the UARTs (9600,
115200, 115200 8E1, 460800, 1 Mbit/s), SPI exchanges (MOSI on pad 8, MISO on pad 21: 8, 12, 16 and 32-bit frames, all
four modes, LSB first, 100 kHz to 6 MHz; receive, polled), and the PWM channels' A output; over E, PWM0's B output. It
checks again after each part that both keys are still held.

Each prints `ok` or `FAIL`. Commands run below a thread that leaves for the bootloader after 60 s without a command, 20 s
without a USB host, or a command still running after 90 s, so a hung driver doesn't need a power cycle. A ChibiOS halt (a
failed check, with the debug options the demo enables) stops that thread too, and does need one.

## Leaving for the vendor bootloader (checked on the GMK68)

`ing916JumpToBootloader()` works from a running ChibiOS/QMK: the vendor bootloader starts, sets its own vector table and
enables the USB interrupt itself. What it needs, all found the hard way on 2026-12-09:

* **Every NVIC interrupt off and cleared**, not only the port's own. The platform keeps IRQ 9 enabled; the bootloader's shared
  handler only serves IRQ 6 and 31 and returns from anything else, so a live IRQ 9 fires forever and the bootloader never
  runs. The stock firmware's jump disables IRQs 2-46 for the same reason. The jump now does this, and also restores the pin
  configuration saved when the HAL started.
* **A real USB detach.** The core's soft-disconnect bit alone is not seen by the host reliably, and the bootloader writes
  the same PHY value the app used, so D+ never drops: the host keeps the old device and never enumerates the bootloader.
  Turn the PHY off (`SYSCTRL_USBPhyConfig(0, 0)`) for about 500 ms before jumping; the bootloader turns it back on. The
  GMK68's `bootloader_jump()` in QMK does this.
* **`AON1_BOOT` bit 0** (0x40102014, "configure clocks at boot"): if it is clear, the bootloader sets it
  (`SYSCTRL_EnableConfigClocksAfterWakeup(1, 70, 3, 2, 0)`) and resets the chip, which boots the app again. The bit
  survives a reset but not a power cycle, so the first jump after power-up may only restart the app.

## Assumptions

Checked by running QMK on the GMK68 (2026-12-09):

* The platform ignores word 0 of the app image, or sets MSP from it: the app boots.
* GPIO `DoutSet`/`DoutClear` are write-1-to-set/clear registers (the SDK writes them with `|=`): QMK drives the matrix rows
  and the LED power pins through PAL, and the matrix reads right.
* USB: the core writes a SETUP packet at the start of EP0's DMA buffer and tolerates EP0 OUT being reprogrammed while
  enabled; it enumerates, and VIA's control transfers work. The FIFO RAM holds the SDK layout: the `swddebug` build,
  which asserts on `GHWCFG3`, runs.
* USB suspend, resume and remote wake-up: the GMK68's LEDs go off while the host sleeps and come back when it wakes,
  and a key press wakes the host. In suspend the driver stops the PHY clock (`PCGCCTL.STPPCLK`), as the SDK does; the
  wake-up, SOF and reset paths start it again. The current saved hasn't been measured.
* Flash: the ROM sector erase is safe with interrupts enabled; QMK's wear-leveling writes (VIA remaps, lighting
  settings) go through while the keyboard keeps typing, and the settings survive a power cycle.

Checked with the tests on the GMK68 (2026-12-09): the self-test passes (all 7, with the RC tuning: 500 ms of system time
is 100.08% of the expected core cycles; ISR latency 2402 cycles), the USB test echoes 12, 95 and 1000 bytes and leaves
for the bootloader on "boot", and the flash test passes.

Flash timing, measured with the HAL test's `efl` (2026-12-14): a sector erase takes 18.7 ms and no interrupt runs
during all of it, although the driver calls the ROM routine with interrupts enabled (likely because the handlers run from flash); the
system tick loses those 18 ms (1 tick counted where 19 were due). Programming 256 bytes across a page boundary takes
10.5 ms, with interrupts held off up to 4.2 ms at a time. QMK's wear leveling erases only when it compacts its log, so
the keyboard misses about 19 ms of interrupts then.

Not checked yet:

* Deep sleep with a BLE connection or advertising (waking by a key, and sleeps of 1 s, work: QMK on the GMK68).
* RAM survives `platform_reset()`, and the platform returns from a hard fault after its callback (the self-test's rescue
  paths).
* USB: three back-to-back SETUPs would be read wrongly.
* USB: connect right after `usbStart()`. With the core started and held soft-disconnected for 1.5 s before
  `usbConnectBus()` (the USB test did this), the host's first enumeration attempts fail: Linux logs "device descriptor
  read/64, error -32" four times, and only a later bus reset works. The driver's trace shows the resets and enumeration
  done, but no SETUP at all, so the core answers by itself. Connecting at once, or waiting before `usbStart()` instead,
  enumerates cleanly; QMK connects at once and had no errors in about 25 enumerations. The cause inside the core isn't
  known; it may be related to the soft-disconnect bit not being seen reliably (see the bootloader jump below).
* Flash: whether
  sector 0x02077000 can be used: the bootloader may need it, so the driver leaves it out.

## Next steps

1. QMK on the GMK68, wired: **works** (2026-12-09), see [QMK](#qmk). Tested: the matrix, USB HID, NKRO, media keys,
   VIA, EEPROM, the bootloader jump, bootmagic, RGB lighting with its settings kept across a replug, USB suspend,
   resume and remote wake-up, and the matrix read by the key scanner. The freezes and drops seen on 2026-12-09 stopped
   once QMK's matrix delay no longer waited on the DWT cycle counter (a debugger's detach stops it); if one comes back,
   the `swddebug` build stops on a crash and records it for `swd_inspect.py`.
2. BLE: the platform's host task runs (`ing916BleStart()`, used by the GMK68's 2.4 GHz mode since 2026-12-10). The
   port also carries the platform bundle's BLE host headers and the SDK's GATT database builder (`att_db_util.c`) for
   apps that use the host: the GMK68's Bluetooth LE keyboard in QMK runs on them (pairing, typing and reconnection
   tested on 2026-12-11). The idle host task polls the controller every tick; it now also wakes on each platform
   `event_set`, and `ING916_BLE_HOST_IDLE_TICKS` sets the idle wait, with counters (`ing916BleHostStats()`) to see
   whether the platform signals all the controller's work, so that the wait can grow. On the GMK68 it does: with a
   16-tick wait Bluetooth works as with 1, with 13 times fewer controller runs (2026-12-11); the GMK68 sets 16. The port also
   has an ADC driver on the SDK's ADC code (see [Timers, watchdog and ADC](#timers-watchdog-and-adc)), with read-only
   factory-data getters in place of the SDK's, which may write the factory data sector; the GMK68's battery level in
   QMK uses it (since 2026-12-14).
3. Power management: the idle thread waits with WFI, and the platform's sleep and deep sleep work under ChibiOS
   (`ing916_power.c`, see [Power saving](#power-saving), since 2026-12-14); the GMK68's QMK deep sleeps while its
   radio sleeps, woken by a key or the cable. Still to do: deep sleep while connected or advertising over BLE.

## License

Apache-2.0, see `LICENSE`. Copyright (C) 2026 Ricardo Arcos.

Files derived from ChibiOS (the USB register header and driver structure, the demos' `chconf.h`, `halconf.h` and `usbcfg.c`)
keep Giovanni Di Sirio's copyright and are Apache-2.0 like ChibiOS's HAL; their headers say they were modified.

What the code is built with has its own terms:

* The ChibiOS/RT kernel is GPLv3 (or commercial). An image that links it, such as the demos or a QMK firmware, is GPLv3 as a
  whole; Apache-2.0 code can be combined into it.
* The INGCHIPS SDK sources used here are Apache-2.0.
* The INGCHIPS platform binary (Bluetooth stack) is closed. It is not in this repository and is not linked into the app; the app
  calls it at fixed addresses on the chip.
