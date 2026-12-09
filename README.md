# ChibiOS port for the INGCHIPS ING916 (ING9168x)

This is a ChibiOS/RT port for the INGCHIPS ING9168x, the chip in the ZUOYA GMK68 and PMO P75 keyboards. Its goal is QMK
support: QMK runs on ARM chips through ChibiOS.

**Status: first milestone. It builds, but it has never run on hardware.** The kernel, the system tick, GPIO (PAL) and interrupt
routing are written, and a self-test image is ready. No USB, flash or keyboard drivers yet.

> **Do not flash anything from here until you have a tested recovery path** (SWD, or the ING916 ROM loader through its boot
> strap pin). The vendor bootloader can only be entered from a running app, and a firmware that crashes early leaves no way
> back without one. The self-test tries hard to end in the bootloader (see below), but it can't cover every failure.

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
  time clock, as in the SDK's own RTOS ports.

### Memory

Same layout as the stock GMK68 firmware, so the platform and vendor bootloader see what they expect:

| Range | Use |
| --- | --- |
| 0x02002000 | platform binary, noos_mini bundle v2.3.39 |
| 0x02027000 – 0x02069000 | app image (ends below the P75 firmware's first settings sector) |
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
| `os/hal/ports/INGCHIPS/ING916/` | HAL port: `hal_lld`, interrupt routing (`ing916_irq`), ST (SysTick), PAL (GPIO) |
| `os/various/ingchips/ing916_gen_os.c` | The `gen_os_driver_t` on ChibiOS, and the BLE host thread |
| `boards/ZUOYA_GMK68/` | Board files (known pads only, nothing configured yet) |
| `demos/ING916-selftest/` | Self-test image |
| `tools/fetch_deps.sh` | Fetches the INGCHIPS SDK and QMK (with its ChibiOS) at pinned commits into `ext/` |
| `tools/apis2ld.py` | Platform API addresses → linker script |
| `tools/mkupdate.py` | App image → vendor update file (128-byte `INGCHIPS` header + app) |

The port uses the SDK's register definitions and three of its FWlib drivers (sysctrl, pinctrl, gpio), which are Apache-2.0 like
ChibiOS's HAL.

## Building

```sh
tools/fetch_deps.sh                 # once: ext/ING918XX_SDK_SOURCE and ext/qmk_firmware
cd demos/ING916-selftest
make
```

Needs `arm-none-eabi-gcc` and Python 3. Output in `build/`:

* `ing916_selftest.bin`: the raw app image, for 0x02027000.
* `ing916_selftest_update.bin`: the update file for `gmk68flash.py`. Its header (chip ID, HW/SW strings the bootloader checks)
  is copied from an update file the keyboard already accepts, by default `../P75_GMK68_3057_with_header.bin` (override with
  `make UPDATE_TEMPLATE=...`). Without it, only the raw image is built.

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

## Assumptions not yet checked on hardware

* The platform ignores word 0 of the app image (or sets MSP from it, which also works).
* The tick reference is 32768 Hz (self-test 2).
* GPIO `DoutSet`/`DoutClear` are write-1-to-set/clear registers. The SDK writes them with `|=`, which gives the same result
  only if they are. PAL isn't exercised by the self-test.
* Jumping to the vendor bootloader from a ChibiOS context works the way the stock firmware's jump does.
* RAM survives `platform_reset()`, and the platform returns from a hard fault after its callback (the self-test's rescue paths).

## Next steps

1. Run the self-test, once a recovery path exists.
2. USB: adapt ChibiOS's OTGv1 driver. The ING916 USB block at 0x40180000 is a Synopsys DWC2 core (register layout checked
   against the SDK driver).
3. Flash (EFL) driver for QMK's settings storage, on the SDK's flash routines.
4. Keyboard matrix: GPIO scanning first, the hardware keyscan block later.
5. QMK platform files: MCU entry, board definition, bootloader jump (`ing916JumpToBootloader()`).
6. BLE: run the platform's host task (`ing916BleStart()`, written, never run), then replace its 1-tick polling with a wake-up
   from the radio interrupt.
7. Power management: tickless idle with the platform's sleep hooks.
