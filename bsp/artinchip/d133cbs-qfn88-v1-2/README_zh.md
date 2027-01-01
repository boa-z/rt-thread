# ArtInChip D133CBS-QFN88-V1-2

[English](README.md) | [中文](README_zh.md)

**实板配置**：PCB 丝印为 **D133CBS-QFN88-V1-2**，实际搭载 **D133CCS**（QFN88），内置 **16 MiB SiP PSRAM**（16,777,216 字节），通过 QSPI0 连接外部 SPI NAND。参考原理图标注的 D133CBS 只有 8 MiB PSRAM。烧录前请核对芯片型号，8 MiB 型号使用此镜像会导致堆的高地址部分超出物理内存。

## 支持范围

| 功能 | 配置 |
|---|---|
| 处理器 | 玄铁 E907，M 模式，RV32IMAFDC，ILP32D |
| 中断与系统节拍 | CLIC 基址 `0x20800000`，CLINT 基址 `0x20000000`，GTC 频率 4 MHz，每秒 1,000 个 tick |
| 控制台 | UART0，PA0 发送、PA1 接收，复用功能 5，CLIC 中断号 76，115200 8N1 |
| 扩展串口 | UART1 使用 PD2/PD3，UART2 使用 PD4/PD5，各组依次为 TX/RX，复用功能 5，CLIC 中断号 77/78 |
| 看门狗 | `wdt`，32 kHz 计数，超时单位为秒 |
| 硬件 RTC | `rtc`，32 位秒计数，可选闹钟使用 CLIC 中断号 50 |
| GPIO | PA 至 PE，CLIC 中断号 68–72，RT-Thread PIN 设备 |
| 内存 | PSRAM 地址范围 `0x40000000` 至 `0x40FFFFFF`，堆上界 `0x41000000`（不含） |
| 重启 | `reboot` 使用看门狗配置组 0 |

SPI NAND 用于存放引导程序和固件。RT-Thread 从 PSRAM 运行，默认注册 `uart0`、`gpio`、`wdt` 和 `rtc`。串口使用 Serial-v1，采用中断接收和轮询发送。

默认使用 Serial-v1。选择 RT_USING_SERIAL_V2 时，控制台保留轮询发送，其他串口支持中断收发及阻塞和非阻塞模式。应用须使用 Serial-v2 打开标志。暂不支持流控。

可选的 `BSP_UART_DMA` 使用 GPDMA 搬运发送缓冲区的连续数据和接收 FIFO 中已有的数据，每批 8–64 字节。串口与内存复制共享通道 3–7。短包和通道不足时使用中断收发。硬定时器检查完成中断是否丢失。传输失败时，该方向改用中断，重新打开端口后可再次使用 DMA。全软定时器配置下不可用。

通过 `BSP_USING_UART1` 和 `BSP_USING_UART2` 启用双线串口。由于这些引脚与 LCD 数据线复用，两个选项默认关闭，启用前请确认板级接线。蓝牙电源和流控由应用管理。

用 `list device` 检查设备注册。RTC 使用板载 32 kHz 时钟源，可开启 `RT_USING_ALARM` 使用单次闹钟。启用软件 RTC 时由它注册 `rtc`。打开空闲的看门狗后，默认超时为 10 秒，调用 `RT_DEVICE_CTRL_WDT_START` 启动。若引导程序已启动看门狗，驱动沿用原有超时值。关闭看门狗设备配置后仍可使用 `reboot`。

寄存器与引脚配置参考 ArtInChip D13x 用户手册第 8.1、11.2、11.3 节及 Luban-Lite 的 Demo88 NAND 引脚配置。

### 可选外设

以下功能默认关闭，通过 `scons --menuconfig` 选择。启用前请核对实板接线。UART3 至 UART7 依次使用 PE0 至 PE9 的五对 TX/RX，与以太网复用。

| 选项 | 设备与引脚 |
|---|---|
| `BSP_USING_I2C0/1/2` | `i2c0` PD0/1、`i2c1` PA2/3、`i2c2` PA8/9，需要外部上拉 |
| `BSP_USING_GT911` | `touch` 支持轮询和中断接收，I2C2 地址 0x5d，PA10 复位，PA11 INT，依赖 GPIO |
| `BSP_USING_TSEN` | ADC v1/v2 设备 `tsen`，通道 0/1 输出片内温度的 12 位原始采样值，未做摄氏度校准 |
| `BSP_USING_GPAI` | ADC v1/v2 设备 `adc0`，PA2 或 PA3 对应通道 2 或 3，输出 12 位原始值，需先关闭 I2C1 |
| `BSP_USING_PWM` | `pwm0` 通道 0，PD7 输出 PWM0_B，PD0–7 与 LCD 数据线复用 |
| `BSP_USING_CAN0` | PA4/5 对应 `can0`，接外部总线需要收发器和终端电阻 |
| `BSP_USING_SPI0` | PB0–5，单线传输，可选 `BSP_SPI_RX_DMA`、`BSP_SPI_TX_DMA`，共用 GPDMA 通道 0 |
| `BSP_USING_W25N01GV` | SPI0 上的只读设备 `nand0`，请勿向启动介质发送原始编程或擦除命令 |
| `BSP_USING_SDMC1` | PC0–5，启动前插入 TF 卡 |
| `BSP_USING_GMAC0` | 可选 RMII 网口 e0，PE0–10，需安装地址为 1 的 RTL8201F。PE6 复位，PE10 输出 25 MHz，PE3 输入 50 MHz。启用 GPIO、lwIP 和接收线程，关闭 UART3–7。每块板需设置唯一的 BSP_GMAC0_MAC_SUFFIX。 |
| `BSP_USING_USBH0` | PU0/PU1 高速 USB0 主机。先启用 CherryUSB Host 并选择 ehci_custom。主机模式在启动后占用下载口，请先断开电脑并使用有合适 VBUS 供电的主机转接器。直连低速或全速设备需要 OHCI。 |
| `BSP_USING_AUDIO` | PE12 输出 DSPK1，PD10 低电平开启功放。sound0 支持有符号 16 位双声道，标称采样率为 8、12、16、24、32、48 kHz。D13x 使用 PLL_INT1 / 49，实际采样率约低 0.35%，占用 GPDMA 通道 2。 |
| `BSP_USING_LVDS0` | PD18–27 单链路 VESA-24，1024×600，像素时钟 52 MHz，PE13 高电平启用背光。占用 PLL_FRA2，每帧 RGB565 消耗 1200 KiB PSRAM。启用 `BSP_LCD_DOUBLE_BUFFER` 可翻页，复用旧帧前需等待 VSYNC。 |
| `BSP_USING_GE` | `aic_ge_rgb565` 填充与复制，每行独占完整的 32 字节缓存行 |

使用 DMA 的外设自动选择 RT_USING_CACHE。BSP 通过 RT-Thread 的 rt_hw_cpu_dcache_ops 和 rt_hw_cpu_dcache_clean_and_invalidate 执行缓存维护。DMA 缓冲区必须独占完整缓存行，不能与其他数据共用首尾缓存行。

BSP_USING_DMA_MEMCPY 启用 GPDMA 通道 3–7。在线程中调用 aic_dma_copy_start 提交互不重叠且独占完整缓存行的 RAM 区域。每个任务须调用 aic_dma_copy_finish，超时单位为系统节拍。返回 -RT_EBUSY 时硬件尚未停止，必须保留缓冲区并用原票号重试。SPI 和音频仍使用通道 0–2。

多段复制可调用 `aic_dma_copyv_start`，一次提交 1–8 段，共用一个通道和一张任务票。源区间可以重复，目标区间之间以及目标与任意源区间均不得重叠。提交返回后可复用段列表，所有数据缓冲区须保留到 `aic_dma_copy_finish` 完成回收。超时或传输错误可能留下部分写入的数据。

I²C 默认 100 kHz。通过 rt_i2c_control 和 RT_I2C_CTRL_SET_MAX_HZ 设置各总线速率上限，下次传输时生效。24 MHz APB1 下最高 400 kHz，低于 200 Hz 时传输返回 -RT_EINVAL。实际配置频率可从 bus->config.usage_freq 读取。

启用 BSP_USING_CLOCK_TIMER 时，PWM1 作为系统高精度定时器的事件源，应用通过 timer2 使用 PWM2 计数器，支持单次、周期、停止和读取计数。默认 1 MHz，支持 25 kHz 至 1 MHz 范围内能整除模块时钟的频率。两路定时器均不占用引脚，背光 PWM 可同时工作。

BSP 读取引导程序配置的 PLL_INT1 和 PLL_FRA0，不修改共享 PLL。PWM 最高 100 MHz，GE 和 DE 最高 200 MHz，QSPI 和 SDMC1 分别最高 50 和 100 MHz。模块支持 24 MHz 旁路。GMAC0 要求 PLL_INT1 能精确分频出 50 MHz 和 25 MHz，旁路模式下不注册网口。

ADC v2 仅支持软件触发的同步序列。执行 `adc probe tsen` 和 `adc seq 50 0 1` 可按通道顺序读取两个原始值。

## 启动和中断交接

Boot ROM 加载预启动程序（PBP）初始化 PSRAM，tinySPL 从 SPI NAND 读取 FIT，将固件加载到 `0x40000000`。交接时 hart 0 以 M 模式从该地址开始执行，全局中断关闭。引导程序应将 PLL_INT1 配置为 1.2 GHz，确保固件可执行、MMIO 不可缓存，并将完整的 16 MiB PSRAM 交给 RT-Thread。BSP 沿用引导程序的 Cache 配置，将 PLL_INT1 分频至 48 MHz 供 UART0 使用。

RISC-V New Common 负责启动、异常入口、线程切换、浮点上下文和系统节拍。BSP 清除 `MEXSTATUS.SPUSHEN` 和 `SPSWAPEN`，由软件保存异常帧并通过 `mscratch` 管理独立中断栈。BSP 在配置中断属性前屏蔽引导程序遗留的各中断源，保留公共入口基址并设置 `mtvec.MODE=3`。默认使用非向量 CLIC 中断，Timer 和 UART0 分别在计时器就绪和串口开启中断接收后使能。ISR 执行期间保持全局中断关闭。

链接脚本为镜像、BSS 和启动栈预留空间，堆从 16 字节对齐的 `__heap_start` 延伸至 `__heap_end`。默认独立中断栈为 4096 字节，位于 BSS 中。

## 可选的设备树与驱动模型

默认配置沿用板级中断初始化。安装设备树编译器 `dtc`，保留系统堆并在
`scons --menuconfig` 中启用 `RT_USING_DM`，即可使用 RT-Thread 的 OFW 和
PIC 驱动初始化 E907 CLIC。SCons 将 `board/rtthread.dts` 编译为
`build/rtthread.dtb` 并嵌入镜像。驱动通过 `AIC_IRQ_VECTOR(n)`
将硬件中断号转换为 RT-Thread 中断号。BSP 负责时钟和引脚复用。
启用 SPI 后，驱动通过别名绑定控制器节点，使用硬件 CS0。

启用 `BSP_USING_GPIO` 后，平台驱动将 `gpio@18700000` 绑定到 PIN 接口。
各组中断按顺序填写（CLIC 68–72）。引脚格式为 `<&gpio 组号 引脚号 标志>`，
A 组编号为 0，组内引脚编号为 0–31。触摸屏使用低电平有效的复位线
`reset-gpios = <&gpio 0 10 1>;` 和双向 INT 线 `irq-gpios = <&gpio 0 11 0>;`。
两项都必须配置。禁用 GPIO 控制器后，GPIO 和触摸设备均不会注册。

平台驱动分别探测每个已启用的 I²C 控制器。`i2cN` 别名和寄存器地址范围须与
`BSP_USING_I2CN` 对应。可在控制器节点用 `clock-frequency` 设置初始速率上限，
单位为 Hz，默认 100000，最高 400000。上限低于 200 时，该总线注册失败。

启用 GPIO、I²C2 和 `BSP_USING_GT911` 后，I²C 核心在 I²C2 上枚举
`goodix,gt911`，板级驱动注册 `touch` 设备。默认地址为 `0x5d`。
如需选择 `0x14`，请将子节点名改为 `touchscreen@14`，并设置 `reg = <0x14>;`。
驱动按地址设置复位时的 INT 电平。在子节点设置 `status = "disabled";` 可单独
关闭触摸探测。通用驱动 `RT_INPUT_TOUCHSCREEN_GOODIX` 与 `BSP_USING_GT911` 互斥。

可选的多点触摸方案依赖独立的 Input Touch 和 Goodix 修复，分别处理各触点状态、
电平中断和轮询回退。保留 GPIO 和 I²C2，启用 `RT_USING_DM`、`RT_USING_REGULATOR`、
`RT_USING_INPUT`、`RT_INPUT_TOUCHSCREEN` 和 `RT_INPUT_TOUCHSCREEN_GOODIX`。
只有一块触摸屏时，`input0` 上报所有触点，`touch0` 的接收回调在 Goodix 工作线程中
执行，可读取每帧最后上报的触点。驱动自行管理 INT。读取配置或申请中断失败时，
工作线程每隔 8 ms 轮询一次。若无法读取配置，可在触摸屏节点用
`touchscreen-size-x` 和 `touchscreen-size-y` 指定像素尺寸。

## GT911 触摸输入

只读打开 `touch` 可轮询读取。使用中断接收时，先确认设备支持
`RT_DEVICE_FLAG_INT_RX`，用 `rt_device_set_rx_indicate` 设置回调，再以
`RT_DEVICE_OFLAG_RDONLY | RT_DEVICE_FLAG_INT_RX` 打开。驱动读取 `0x804d`
确定触发模式，保留面板原有配置。该寄存器读取失败时仅支持轮询。

回调在中断上下文执行，用 `RT_TOUCH_CTRL_DISABLE_INT` 屏蔽引脚中断并唤醒线程。
电平触发时必须先安装回调再打开设备，进入回调前驱动会屏蔽中断。
在线程中调用 `rt_device_read(dev, 0, &point, 1)`，
即使返回 0，也要用 `RT_TOUCH_CTRL_ENABLE_INT` 重新使能中断。关闭设备后释放引脚中断。

## 编译

准备 Python 3、SCons、kconfiglib 和含 Newlib、支持 `rv32imafdc/ilp32d` 多库的 GNU 裸机工具链。已使用 GCC 10.2.0 编译。默认工具链前缀为 `riscv64-unknown-elf-`，可通过 `RTT_CC_PREFIX` 修改。

```sh
cd bsp/artinchip/d133cbs-qfn88-v1-2
export RTT_EXEC_PATH=/path/to/toolchain/bin
scons --pyconfig-silent
scons -j8
```

原生编译依赖 RT-Thread 和 GNU 工具链，生成 `rtthread.elf`、`rtthread.map` 和 `rtthread.bin`。通过 `scons --menuconfig` 修改配置。FinSH 需要启用串口及 `BSP_USING_UART0`。

## 固件打包

打包时使用 `d13x_demo88-nand_rt-thread_helloworld_defconfig` 构建 Luban-Lite，取对应的引导程序、PSRAM 参数和单段 `d13x_os.its`。激活 SDK 的 Python 环境后，在本 BSP 目录下使用 Bash 执行以下命令。所有打包操作在临时目录中完成。

```sh
sdk=/path/to/luban-lite
resources="$sdk/output/d13x_demo88-nand_rt-thread_helloworld/images"
pack=$(mktemp -d)
cp "$resources"/{bootloader.bin,d13x.pbp,pbp_cfg.bin,image_cfg.json,d13x_os.its,env.txt,bootcfg.txt} "$pack/"
cp rtthread.bin "$pack/seg0.bin"
(cd "$pack" && python3 "$sdk/tools/scripts/mk_image.py" -d . -b)
ls "$pack"/*.img
```

参考分区表按 128 MiB SPI NAND 配置，页大小 2 KiB，OOB 64 字节，擦除块 128 KiB。`os` 分区偏移为 `0x00180000`，含 FIT 头的固件不得超过 4 MiB。上述流程打包引导程序、环境变量和系统固件，省略可选的 `rodata` 和 `data` 镜像。

## 烧录与验证

1. 使用 3.3 V USB 转串口适配器连接 J1（DEBUG/UART0）。J1 的 5 脚（DEBUG_TX）接适配器 RX，4 脚（DEBUG_RX）接适配器 TX，1 脚或 2 脚接 GND。终端设为 115200 8N1，关闭流控。
2. 断电后保持 J19 断开，按住 K2（UBOOT-KEY），通过 P1（USB DEVICE）连接电脑并上电。AiBurn 识别设备后松开 K2。
3. 在 AiBurn 中选择生成的 `d13x_demo88-nand_page_2k_block_128k_v1.0.0.img`，烧录至 SPI NAND。烧录完成后松开所有按键并重新上电。
4. 串口应依次输出 tinySPL 的 `FDT CRC32 verify OK.`、RT-Thread 启动信息、`D133CBS-QFN88-V1-2` 和 `msh >`。在 FinSH 中执行以下命令。

```text
ps
free
list device
reboot
```

确认 `tshell` 正常运行，设备列表包含 `uart0`，堆总量接近 16 MiB，重启后可以再次输入命令。

## 参考资料

- D133CBS-QFN88-V1-2 原理图第 2、3、5、6 页，分别对应升级按键、USB 切换、存储和调试串口。
- D13x 数据手册产品规格对比表，D13x 用户手册第 5、7、8、11、12 章。
- 玄铁 E907 R1S3 用户手册第 6、8、17 章，涵盖中断响应、CLIC 和机器模式寄存器。
