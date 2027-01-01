# ArtInChip D133CBS-QFN88-V1-2

[English](README.md) | [中文](README_zh.md)

**Board configuration:** The PCB is marked **D133CBS-QFN88-V1-2**. The target board is populated with a **D133CCS** (QFN88), **16 MiB of SiP PSRAM** (16,777,216 bytes) and external SPI NAND on QSPI0. The D133CBS part listed in the reference schematic has 8 MiB of PSRAM. Check the installed part before using this image. On an 8 MiB part the upper half of this heap would be outside physical RAM.

## Supported hardware

| Function | Configuration |
|---|---|
| CPU | T-Head E907, M-mode, RV32IMAFDC, ILP32D |
| Interrupts and tick | CLIC at `0x20800000`, CLINT at `0x20000000`, 4 MHz GTC, 1,000 ticks/s |
| Console | UART0, PA0 TX and PA1 RX (function 5), CLIC source 76, 115200 8N1 |
| Additional UARTs | UART1 on PD2/PD3 and UART2 on PD4/PD5, TX/RX, function 5, CLIC 77/78 |
| Watchdog | `wdt`, 32 kHz counter, timeout in seconds |
| Hardware RTC | `rtc`, 32-bit seconds, optional alarm on CLIC 50 |
| GPIO | PA through PE, CLIC sources 68–72, RT-Thread pin device |
| Memory | PSRAM from `0x40000000` through `0x40FFFFFF`, heap ends at `0x41000000` exclusive |
| Reset | `reboot` uses watchdog configuration 0 |

SPI NAND stores the bootloader and firmware. RT-Thread runs from PSRAM and registers `uart0`, `gpio`, `wdt` and `rtc` by default. The serial-v1 driver uses interrupt-driven receive and polled transmit.

Serial-v1 remains the default. With RT_USING_SERIAL_V2, the console uses polled TX even before interrupts are available. Other ports use interrupt-driven buffered TX and RX, with blocking and nonblocking modes. Use the Serial-v2 open flags. Flow control is unavailable.

Optional `BSP_UART_DMA` uses GPDMA for contiguous TX data and bytes already in the RX FIFO, in batches of 8–64 bytes. It shares channels 3–7 with memory copies. Short transfers and requests with no free channel use interrupts. A hard timer checks for lost completions. A failed transfer falls back to interrupts for that direction until the port is reopened. Leave this option off with all-soft timers.

Enable `BSP_USING_UART1` or `BSP_USING_UART2` for two-wire serial. Both default off because their pins also carry LCD data. Check the board wiring before enabling them. The BSP leaves Bluetooth power and flow control to the application.

Use `list device` to check registration. The RTC uses the board's 32 kHz source. Enable `RT_USING_ALARM` for one-shot alarms. Selecting the software RTC gives it ownership of `rtc`. Opening an idle watchdog sets a default timeout of 10 seconds. Start it explicitly with `RT_DEVICE_CTRL_WDT_START`. An inherited running watchdog keeps its timeout. The `reboot` command also works when the watchdog device is disabled.

See the ArtInChip D13x User Manual, sections 8.1, 11.2 and 11.3, and the Demo88 NAND pinmux in Luban-Lite.

### Optional peripheral routes

Select these in `scons --menuconfig`. They default off. Check external wiring before enabling a route. UART3 through UART7 use successive TX/RX pairs on PE0 through PE9 and conflict with Ethernet.

| Option | Device and pins |
|---|---|
| `BSP_USING_I2C0/1/2` | `i2c0` PD0/1, `i2c1` PA2/3, `i2c2` PA8/9. Use external pull-ups. |
| `BSP_USING_GT911` | `touch` with polling or INT_RX on I2C2 at 0x5d, PA10 reset, PA11 INT. Requires GPIO. |
| `BSP_USING_TSEN` | Raw 12-bit thermal samples on `tsen` channels 0/1 (ADC v1/v2), without Celsius calibration |
| `BSP_USING_GPAI` | ADC v1/v2 `adc0`, raw 12-bit channel 2 or 3 on PA2 or PA3. Disable I2C1 first. |
| `BSP_USING_PWM` | `pwm0` channel 0, PWM0_B on PD7. PD0–7 also carry LCD data. |
| `BSP_USING_CAN0` | `can0` on PA4/5. External bus operation requires a transceiver and termination. |
| `BSP_USING_SPI0` | PB0–5, single-bit transfers. Optional `BSP_SPI_RX_DMA` and `BSP_SPI_TX_DMA` reserve GPDMA channel 0. |
| `BSP_USING_W25N01GV` | Read-only `nand0` on SPI0. Do not send raw program or erase commands to the boot device. |
| `BSP_USING_SDMC1` | PC0–5, insert the TF card before boot. |
| `BSP_USING_GMAC0` | Optional RMII e0 on PE0–10 with RTL8201F at address 1. PE6 resets the PHY, PE10 supplies 25 MHz and PE3 receives 50 MHz. Requires GPIO, lwIP and its RX thread. Disable UART3–7. Set a unique BSP_GMAC0_MAC_SUFFIX on each board. |
| `BSP_USING_USBH0` | High-speed USB0 host on PU0/PU1. Enable CherryUSB host and ehci_custom first. This takes over the download port after boot. Use a host adapter with a suitable VBUS supply and disconnect the PC before boot. Direct low/full-speed devices require OHCI. |
| `BSP_USING_AUDIO` | DSPK1 playback on PE12, active-low amplifier enable on PD10. Use sound0 with signed 16-bit stereo at nominal 8, 12, 16, 24, 32 or 48 kHz. The D13x PLL_INT1 / 49 clock runs about 0.35% below nominal. GPDMA channel 2 is reserved. |
| `BSP_USING_LVDS0` | Single-link VESA-24 on PD18–27, 1024×600 at 52 MHz with active-high PE13 backlight. Uses PLL_FRA2 and 1200 KiB of PSRAM per RGB565 frame. Enable `BSP_LCD_DOUBLE_BUFFER` for page flips. Wait for VSYNC before reusing the old frame. |
| `BSP_USING_GE` | `aic_ge_rgb565` fill and copy. Each row must own complete 32-byte cache lines. |

DMA peripherals select RT_USING_CACHE. The BSP implements RT-Thread’s rt_hw_cpu_dcache_ops and rt_hw_cpu_dcache_clean_and_invalidate hooks. DMA buffers must own complete cache lines, including any padding at the end.

BSP_USING_DMA_MEMCPY enables GPDMA channels 3–7. In thread context, submit disjoint RAM regions that own whole cache lines with aic_dma_copy_start. Call aic_dma_copy_finish for each ticket with a timeout in ticks. On -RT_EBUSY retain both buffers and retry the same ticket until hardware stops. SPI and audio retain channels 0–2.

Use `aic_dma_copyv_start` for 1–8 segments on one channel with one ticket. Sources may repeat. Destinations must be disjoint from each other and from every source. Reuse the segment list after submission, but retain all data buffers until `aic_dma_copy_finish` releases the job. A timeout or transfer error may leave partial writes.

I²C defaults to 100 kHz. Use rt_i2c_control with RT_I2C_CTRL_SET_MAX_HZ to set a per-bus ceiling for the next transfer. With 24 MHz APB1, rates are capped at 400 kHz. Transfers below 200 Hz return -RT_EINVAL. Read bus->config.usage_freq for the programmed rate.

BSP_USING_CLOCK_TIMER reserves PWM1 for system clock events. Open timer2 for one-shot and periodic operation, elapsed time and stop control on PWM2. The default is 1 MHz. Frequencies from 25 kHz to 1 MHz must divide the module clock exactly. Neither timer needs pins. Backlight PWM remains available.

The BSP reads the loader’s PLL_INT1 and PLL_FRA0 settings without retuning either PLL. PWM runs at up to 100 MHz, GE and DE at up to 200 MHz, QSPI at up to 50 MHz and SDMC1 at up to 100 MHz. These modules also support the 24 MHz bypass. GMAC0 requires exact 50 MHz and 25 MHz clocks from PLL_INT1 and skips registration in bypass mode.

ADC v2 supports synchronous software sequences only. Run `adc probe tsen` and `adc seq 50 0 1` for both raw samples in channel order.

## Boot and interrupt handoff

The Boot ROM loads the pre-boot program (PBP) to initialize PSRAM. tinySPL reads the FIT from SPI NAND and loads the firmware at `0x40000000`. Hart 0 enters at that address in M-mode with global interrupts disabled. The loader must supply PLL_INT1 at 1.2 GHz, make the payload executable, keep MMIO uncached and release all 16 MiB of PSRAM to RT-Thread. The BSP retains the loader's cache policy and divides PLL_INT1 down to 48 MHz for UART0.

RISC-V New Common handles startup, trap entry, thread switching, floating-point context and the system tick. The BSP clears `MEXSTATUS.SPUSHEN` and `SPSWAPEN` so software saves the trap frame and manages the dedicated IRQ stack through `mscratch`. It masks inherited sources before configuring their attributes and sets `mtvec.MODE=3` while preserving the common trap base. The default configuration uses non-vectored CLIC delivery. The timer source is enabled after timer setup and UART0 when interrupt-driven reception starts. Handlers keep global interrupts disabled.

The linker reserves space for the image, BSS and startup stack. The heap starts at the 16-byte aligned `__heap_start` and ends at `__heap_end`. The default 4096-byte IRQ stack resides in BSS.

## Optional device tree and driver model

The default build retains board interrupt setup. To use RT-Thread OFW and
PIC drivers for the E907 CLIC, install `dtc`, keep the system heap enabled
and enable `RT_USING_DM` in `scons --menuconfig`. SCons compiles
`board/rtthread.dts` into `build/rtthread.dtb` and embeds it in the image.
Drivers use `AIC_IRQ_VECTOR(n)` to translate hardware IDs to RT-Thread IRQ
numbers. The BSP manages clocks and pinmux. Enabled SPI buses use their
aliases to bind controller nodes and drive native CS0.

With `BSP_USING_GPIO`, the platform driver binds `gpio@18700000` to the PIN
API. Keep the bank interrupts in order (CLIC 68–72). GPIO references use
`<&gpio bank pin flags>`, with bank A numbered 0 and pins numbered 0–31.
The panel uses `reset-gpios = <&gpio 0 10 1>;` for active-low reset and
`irq-gpios = <&gpio 0 11 0>;` for the bidirectional INT line. Both are
required. Disabling the controller prevents GPIO and touch registration.

The platform driver probes each enabled I²C controller independently.
Keep its `i2cN` alias and register range consistent with `BSP_USING_I2CN`.
The optional `clock-frequency` property sets the initial speed limit in Hz.
It defaults to 100000 and the controller caps it at 400000. A limit below
200 prevents that bus from registering.

With GPIO, I²C2 and `BSP_USING_GT911` enabled, the I²C core enumerates
`goodix,gt911` on I²C2. The board driver registers the `touch` device.
The default address is `0x5d`. To select `0x14`, change both the node name to
`touchscreen@14` and its address to `reg = <0x14>;`. The driver sets INT
during reset to match the address. Setting `status = "disabled";` on the
child keeps the bus available without probing the panel.
The generic `RT_INPUT_TOUCHSCREEN_GOODIX` driver and `BSP_USING_GT911`
are mutually exclusive.

The optional multitouch path requires the separate Input Touch and Goodix
fixes for per-slot events, level interrupts and polling fallback.
Keep GPIO and I²C2 enabled and select
`RT_USING_DM`, `RT_USING_REGULATOR`, `RT_USING_INPUT`, `RT_INPUT_TOUCHSCREEN`
and `RT_INPUT_TOUCHSCREEN_GOODIX`. With a single panel, `input0` reports all
contact slots. The `touch0` RX callback runs in the Goodix worker and can
read the last slot in each frame. The worker manages INT and polls every
8 ms if it cannot read the configuration or acquire the IRQ. Set
`touchscreen-size-x` and `touchscreen-size-y` on the panel node to supply
the pixel dimensions when the configuration is unavailable.

## GT911 input

A read-only open supports polling. For interrupts, check that `touch`
advertises `RT_DEVICE_FLAG_INT_RX`, install an RX callback with
`rt_device_set_rx_indicate` and open with
`RT_DEVICE_OFLAG_RDONLY | RT_DEVICE_FLAG_INT_RX`. The driver reads the
trigger mode from `0x804d` without changing panel settings. If that read
fails, only polling is available.

The callback runs in interrupt context. Mask the pin with
`RT_TOUCH_CTRL_DISABLE_INT` and wake a thread. Level-triggered opens require
a callback and the driver masks the pin before invoking it. In the thread,
call `rt_device_read(dev, 0, &point, 1)` and then `RT_TOUCH_CTRL_ENABLE_INT`
even if the read returned zero.
Closing the device releases the pin interrupt.

## Build

Use Python 3, SCons, kconfiglib and a GNU bare-metal toolchain with Newlib and the `rv32imafdc/ilp32d` multilib. GCC 10.2.0 was tested. The default prefix is `riscv64-unknown-elf-`. Set `RTT_CC_PREFIX` for a different prefix.

```sh
cd bsp/artinchip/d133cbs-qfn88-v1-2
export RTT_EXEC_PATH=/path/to/toolchain/bin
scons --pyconfig-silent
scons -j8
```

The build produces `rtthread.elf`, `rtthread.map` and `rtthread.bin` using RT-Thread and the GNU toolchain. Use `scons --menuconfig` to configure the BSP. Keep serial support and `BSP_USING_UART0` enabled for FinSH.

## Package the firmware

For packaging, build Luban-Lite with `d13x_demo88-nand_rt-thread_helloworld_defconfig`. Use the matching generated loader, PSRAM parameters and single-segment `d13x_os.its`. Run these commands in Bash from this BSP directory with the SDK Python environment active. The temporary directory keeps the SDK build intact.

```sh
sdk=/path/to/luban-lite
resources="$sdk/output/d13x_demo88-nand_rt-thread_helloworld/images"
pack=$(mktemp -d)
cp "$resources"/{bootloader.bin,d13x.pbp,pbp_cfg.bin,image_cfg.json,d13x_os.its,env.txt,bootcfg.txt} "$pack/"
cp rtthread.bin "$pack/seg0.bin"
(cd "$pack" && python3 "$sdk/tools/scripts/mk_image.py" -d . -b)
ls "$pack"/*.img
```

The reference layout uses 128 MiB SPI NAND, 2 KiB pages, 64-byte OOB and 128 KiB erase blocks. The `os` partition starts at `0x00180000` and holds up to 4 MiB including the FIT header. The procedure packages the loader, environment and OS, omitting the optional `rodata` and `data` images.

## Flash and verify

1. Connect a 3.3 V USB-to-UART adapter to J1 (DEBUG/UART0). Connect pin 5 (DEBUG_TX) to adapter RX, pin 4 (DEBUG_RX) to adapter TX and pin 1 or 2 to GND. Set the terminal to 115200 8N1 without flow control.
2. With power off, leave J19 open. Hold K2 (UBOOT-KEY), connect P1 (USB DEVICE) to the host and power up. Release K2 once AiBurn detects the board.
3. Select the generated `d13x_demo88-nand_page_2k_block_128k_v1.0.0.img` in AiBurn and program SPI NAND. Power-cycle the board with all buttons released.
4. Look for `FDT CRC32 verify OK.` from tinySPL, the RT-Thread banner, `D133CBS-QFN88-V1-2` and the `msh >` prompt. Run the following commands in FinSH.

```text
ps
free
list device
reboot
```

Check that `tshell` is running, `uart0` is listed, the total heap is close to 16 MiB and the shell accepts input again after reboot.

## References

- D133CBS-QFN88-V1-2 schematic, sheets 2, 3, 5 and 6 for the upgrade key, USB switch, storage and debug UART.
- D13x Datasheet product comparison table and D13x User Manual chapters 5, 7, 8, 11 and 12.
- XuanTie E907 R1S3 User Manual chapters 6, 8 and 17 for interrupt handling, CLIC and machine-mode registers.
