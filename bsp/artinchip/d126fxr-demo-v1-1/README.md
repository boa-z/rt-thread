# ArtInChip D126FxR-DEMO-V1-1

This configuration targets **D126FCR** with 16 MiB SiP PSRAM and SPI NOR.
The D126FBR variant on the same schematic has only 8 MiB. Its smaller RAM
requires a different linker limit and matching boot resources.

## Build

Use Python 3, SCons, kconfiglib and a GNU bare-metal toolchain with Newlib
and the `rv32imafc/ilp32f` multilib. GCC 10.2.0 was tested. The default
prefix is `riscv64-unknown-elf-`. Set `RTT_CC_PREFIX` for another prefix.

```sh
cd bsp/artinchip/d126fxr-demo-v1-1
export RTT_EXEC_PATH=/path/to/toolchain/bin
scons --pyconfig-silent
scons -j8
```

The outputs are `rtthread.elf`, `rtthread.map` and `rtthread.bin`. Use
`scons --menuconfig` to change the default configuration. Keep serial-v1
and BSP_USING_UART0 enabled for FinSH. The native build uses RT-Thread
and GNU runtime libraries. The vendor tools below are for packaging only.

## Loader contract

- Boot ROM and the vendor pre-boot program initialize PSRAM. tinySPL loads
  the external FIT payload at `0x40000000` and jumps there in M-mode on
  hart 0 with interrupts disabled. The BSP reads mhartid and ignores boot
  parameters. Finish DMA, clean D-cache and invalidate I-cache before entry.
- Preserve the loader's CPU and bus setup, 24 MHz crystal, 1.2 GHz PLL_INT1,
  PSRAM attributes and non-cacheable MMIO. The BSP sets the UART divider to
  25 and enables the 4 MHz GTC feeding CLINT. Cache policy stays with the
  loader. Cache maintenance for DMA is outside this port's scope.
- The linker places code, data, BSS and the early stack in PSRAM. The heap
  spans the aligned end of the image and stacks to `0x41000000` exclusive.
  tinySPL at `0x406c0000` must relinquish RAM on handoff. Use a matching
  board configuration with the entire 16 MiB available to RT-Thread.

## Package and flash

Use the Luban-Lite build environment and the generated images directory
from `d12p_d126-demo124-nor_rt-thread_helloworld_defconfig`. Its generated
`d12p_os.its` must describe one segment, `seg0.bin`, load and entry both
`0x40000000`. The OS FIT must fit the 4 MiB partition at NOR offset 1 MiB.
Run from this BSP directory in Bash with the SDK Python environment active.

```sh
sdk=/path/to/luban-lite
resources="$sdk/output/d12p_d126-demo124-nor_rt-thread_helloworld/images"
pack=$(mktemp -d)
cp "$resources"/{bootloader.bin,d12p.pbp,pbp_cfg.bin,image_cfg.json,d12p_os.its,env.txt,bootcfg.txt} "$pack/"
cp rtthread.bin "$pack/seg0.bin"
(cd "$pack" && python3 "$sdk/tools/scripts/mk_image.py" -d . -b)
ls "$pack"/*.img
```

Select the resulting `d12p_d126-demo124-nor_v1.0.0.img` in ArtInChip AiBurn.
The package contains the USB updater, SPL, environment and OS. It omits
optional rodata and data images. Back up any required flash contents first.
Connect USB DEVICE (Type-C), hold UBOOT-KEY while resetting, then release
it when the USB downloader enumerates. Start the SPI NOR upgrade, wait for
success, then reset with the key released.

## Console and architecture

Connect UART0 on the debug header, PA0 TX to adapter RX, PA1 RX to adapter
TX and common ground. Use 3.3 V TTL, 115200 8N1, flow control off. Expect
`D126FxR-DEMO-V1-1` and `msh >`. Run `help`, `ps`, `free` and `list device`.
`reboot` requests a watchdog reset. TX polls the FIFO and RX uses IRQ 78.
The console supports this fixed framing and speed. GPIO device support,
UART DMA and interrupt nesting are outside the initial scope.

The E907F uses New Common startup, exception and context switching code.
RV32F uses 32-bit floating-point slots and a separate fcsr slot. The BSP
clears the hardware push and stack swap bits in mexstatus because the
common IRQ entry already switches stacks using mscratch. It selects mtvec
mode 3 with a shared non-vectored trap entry. CLIC source 7 must be enabled
separately after programming mtimecmp for the default 1000 Hz tick.

The SPI NOR boot path, console and watchdog restart have been exercised on
the D126 QEMU model with a replacement ROM. Physical board testing is pending.

Register references are the D126 User Manual sections 4.1, 7.1, 10.1,
10.2, 11.3 and 11.7, and the D126FxR-DEMO-V1-1 schematic. The E907 handoff
was cross-checked against Luban-Lite `bsp/artinchip/sys/d12p/system.c`,
`sys_freq.c` and `target/d12p/d126-demo124-nor/pinmux.c`. The BSP uses the
Apache-2.0 license. Vendor boot resources are supplied separately.
