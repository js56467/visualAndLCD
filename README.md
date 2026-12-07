# Visual Platform · STM32F407 视觉平台

基于 **STM32F407VET6** 的多传感器视觉平台固件，采用 **FreeRTOS** 多任务架构，集成 DCMI 摄像头接口、SPI NOR Flash、I2C OLED 显示与 EEPROM 参数存储，面向嵌入式视觉与数据采集场景。

> 状态：摄像头预览与显示链路已打通并上板验证。OV2640（DCMI）→ ST7789（SPI2）实时预览、红色目标识别、SSD1306 OLED、W25Q128、AT24C256 均已落地。

---

## 目录

- [功能特性](#功能特性)
- [硬件平台](#硬件平台)
- [引脚分配](#引脚分配)
- [目录结构](#目录结构)
- [软件架构](#软件架构)
- [开发环境](#开发环境)
- [快速开始](#快速开始)
- [模块说明](#模块说明)
- [路线图](#路线图)
- [贡献](#贡献)
- [许可证](#许可证)

---

## 功能特性

| 特性 | 说明 | 状态 |
|---|---|---|
| 实时操作系统 | FreeRTOS（CMSIS-RTOS v2 封装），LVGL 任务独立 | ✅ |
| 摄像头采集 | OV2640 + DCMI + DMA，SVGA 800×600，单帧快照采集 | ✅ |
| TFT 显示 | ST7789 240×320，SPI2 流式整块推屏 | ✅ |
| 实时预览 | 中心裁剪 400×300 → 输出 240×180，视野 50%，1.67 倍轻压缩 | ✅ |
| 视觉处理 | RGB565 红色目标识别，重心法求坐标，抗部分遮挡 | ✅ |
| OLED 显示 | SSD1306 128×64，I2C 接口，页寻址显存 | ✅ |
| SPI NOR Flash | W25Q128（16 MB），支持扇区/块/整片擦除与分页写入 | ✅ |
| 参数存储 | AT24C256（32 KB），I2C 接口，分页写入 | ✅ |
| 串口调试 | UART4（PA0/PA1）+ printf 重定向 | ✅ |
| 远程升级 | Bootloader + CAN / TPUNB 传输 | 🚧 规划中 |

---

## 硬件平台

| 项目 | 参数 |
|---|---|
| 主控 | STM32F407VET6（ARM Cortex-M4F，LQFP100） |
| 主频 | 168 MHz（HSI 16 MHz + PLL） |
| Flash | 512 KB |
| SRAM | 192 KB（SRAM1 112 KB + SRAM2 16 KB + CCM 64 KB） |
| 时钟源 | 内部 HSI，不依赖外部晶振 |
| HAL 时基 | TIM14（SysTick 让给 FreeRTOS） |
| 调试接口 | SWD（PA13 / PA14） |

**外设配置**：`DCMI` · `DMA` · `FREERTOS` · `I2C1` · `I2C3` · `SPI1` · `SPI2` · `UART4` · `CAN1` · `NVIC` · `RCC` · `SYS`

---

## 引脚分配

### I2C1 — OLED / EEPROM

| 信号 | 引脚 | 连接设备 |
|---|---|---|
| I2C1_SDA | **PB7** | SSD1306 OLED（0x3C）· AT24C256（0x50） |
| I2C1_SCL | **PB8** | 同上 |

> 两个从机共用一条总线，通过 7 位设备地址区分，不冲突。

### SPI1 — W25Q128

| 信号 | 引脚 | 说明 |
|---|---|---|
| SPI1_SCK | **PA5** | 时钟 |
| SPI1_MISO | **PB4** | 数据输入 |
| SPI1_MOSI | **PA7** | 数据输出 |
| W25Q_CS | **PC1** | 片选（GPIO 输出，空闲高） |

### SPI2 — 预留显示接口

| 信号 | 引脚 |
|---|---|
| SPI2_SCK | **PB13** |
| SPI2_MISO | **PC2** |
| SPI2_MOSI | **PC3** |

### DCMI — 摄像头

| 信号 | 引脚 | 信号 | 引脚 |
|---|---|---|---|
| DCMI_PIXCLK | **PA6** | DCMI_D4 | **PE4** |
| DCMI_D0 | **PC6** | DCMI_D5 | **PB6** |
| DCMI_D1 | **PC7** | DCMI_D6 | **PE5** |
| DCMI_D2 | **PC8** | DCMI_D7 | **PE6** |
| DCMI_D3 | **PC9** | — | — |

### 其他 GPIO

| 标签 | 引脚 | 用途 |
|---|---|---|
| `ST_DC` | **PC5** | 显示数据/命令选择 |
| `ST_BLK` | **PB1** | 背光使能 |
| `CYP_RST` | **PB10** | 触摸/显示复位（低有效） |

---

### SPI2 — ST7789 TFT

| 信号 | 引脚 | 说明 |
|---|---|---|
| SPI2_SCK | **PB13** | 时钟，CubeMX 分频 8 → 5.25 MHz |
| SPI2_MOSI | **PB15** | 数据输出 |
| LCD_CS | **PB12** | 片选（GPIO，空闲高=未选中） |
| ST_DC | **PC5** | 数据/命令选择 |
| CYP_RST | **PB10** | 屏复位 |
| ST_BLK | **PB1** | 背光，高电平点亮 |

> 显示只用 MOSI，不需要 MISO。屏为 240×320，RGB565。

### DCMI — OV2640 摄像头

| 信号 | 引脚 | 信号 | 引脚 |
|---|---|---|---|
| DCMI_D0 | PC6 | DCMI_D4 | PE4 |
| DCMI_D1 | PC7 | DCMI_D5 | PB6 |
| DCMI_D6 | PE5 | DCMI_D2 | PC8 |
| DCMI_D7 | PE6 | DCMI_D3 | PC9 |
| DCMI_PIXCLK | PA6 | DCMI_HSYNC | PA4 |
| DCMI_VSYNC | PB7 | | |

| 控制信号 | 引脚 | 说明 |
|---|---|---|
| OV2640_PWDN | **PC13** | 低=上电工作 |
| OV2640_RST | **PB5** | 低电平复位 |

### I2C3 — OV2640 SCCB

| 信号 | 引脚 | 说明 |
|---|---|---|
| I2C3_SCL | **PA8** | SCCB 时钟，100 kHz |
| I2C3_SDA | **PC9** | SCCB 数据 |

> SCCB 地址 `0x60`（8 位）。XCLK 由模块板载有源晶振提供，MCU 不出时钟。

### UART4 — 调试串口

| 信号 | 引脚 | 说明 |
|---|---|---|
| UART4_TX | **PA0** | → CH340 RXD |
| UART4_RX | **PA1** | ← CH340 TXD |

> 115200 8N1，`mod/mod_ch340.c` 里把 `printf` 重定向到这里。

### 摄像头关键实现说明

两个坑记录在此，避免重复踩：

1. **写表顺序必须是 `sensor → yuv422 → rgb565`**。只写 rgb565 表会跳过 DSP 的格式切换，画面呈紫绿黄粉的伪彩色。
2. **`CAM_SWAP_BYTES` 必须为 1**。DCMI 按 32 位字接收，两个像素打包成一个 `uint16_t`，像素内高低字节需要交换。

调节视野只改 `mod/mod_ov2640.h` 里的两个宏（保持 4:3、4 的倍数）：

| `CROP_W × CROP_H` | 视野 | 缩放比 |
|---|---|---|
| 240×180 | 30% | 1.00（最锐） |
| 400×300 | **50%（当前）** | 1.67 |
| 480×360 | 60% | 2.00 |
| 800×600 | 100% | 3.33（最糊） |

---

## 目录结构

```
Visual_Platform_Project/
├── app/                        # 应用层任务（业务逻辑，待补充）
├── bsp/                        # 板级支持包 —— 只操作硬件，不含业务逻辑
│   ├── bsp_w25q128.c/.h        #   W25Q128 底层 SPI 字节收发与片选
│   └── bsp_at24c256.c/.h       #   AT24C256 底层 I2C 访问（待实现）
├── mod/                        # 功能模块层 —— 芯片时序与业务接口
│   ├── mod_oled.c/.h           #   SSD1306 驱动（显存 + 刷屏）
│   ├── mod_oled_font.h         #   8×16 ASCII 字模
│   ├── mod_w25q128.c/.h        #   W25Q128 擦除 / 读 / 写 / 指令定义
│   └── mod_at24c256.c/.h       #   AT24C256 分页读写（待实现）
├── Core/                       # CubeMX 生成的核心代码
│   ├── Inc/                    #   外设头文件、FreeRTOSConfig
│   └── Src/                    #   main、外设初始化、中断、FreeRTOS 任务
├── Drivers/                    # ST HAL 库 + CMSIS
├── Middlewares/                # FreeRTOS 内核
├── MDK-ARM/                    # Keil 工程
│   ├── Visual_Platform_Project.uvprojx
│   └── startup_stm32f407xx.s
└── Visual_Platform_Project.ioc # CubeMX 工程文件
```

**分层原则**

```
应用层 app/  →  模块层 mod/  →  板级层 bsp/  →  HAL
  业务逻辑        芯片时序        字节收发
```

上层可以调用下层，下层不反向依赖上层；`bsp` 层不出现任何业务概念。

---

## 软件架构

```
┌──────────────────────────────────────────────┐
│            应用任务（FreeRTOS）                │
│   OLED 刷新 · Flash 读写 · 视觉采集             │
└──────────────────┬───────────────────────────┘
                   │
┌──────────────────▼───────────────────────────┐
│  mod_*  功能模块层                             │
│  页寻址显存 · 扇区擦除 · 分页写入                │
└──────────────────┬───────────────────────────┘
                   │
┌──────────────────▼───────────────────────────┐
│  bsp_*  板级层                                │
│  HAL_SPI_Transmit / HAL_I2C_Mem_Write         │
└──────────────────┬───────────────────────────┘
                   │
┌──────────────────▼───────────────────────────┐
│  STM32F4 HAL + CMSIS + FreeRTOS               │
└──────────────────────────────────────────────┘
```

- **时基**：TIM14 提供 HAL 的 1 ms tick，SysTick 专供 FreeRTOS 调度器
- **并发**：OLED 与 EEPROM 共用 I2C1，多任务访问需互斥保护（`configUSE_MUTEXES = 1`）
- **初始化顺序**：所有需要延时的初始化必须在 `osKernelStart()` 之后，或改用 `HAL_Delay()`（`vTaskDelay()` 在调度器启动前会导致 HardFault）

---

## 开发环境

| 工具 | 版本 |
|---|---|
| Keil MDK-ARM | V5.32 |
| STM32CubeMX | FW_F4 V1.28.3 |
| 编译器 | ARMCC V5 |
| 调试器 | ST-Link V2（SWD） |

> 源码中的中文注释使用 **GBK** 编码（Keil ARMCC V5 的默认编码）。用 VS Code 打开时请选择 `GBK` 或 `GB18030`，否则中文会显示为乱码。

---

## 快速开始

### 1. 克隆仓库

```bash
git clone https://github.com/js56467/Visual_platform.git
cd Visual_Platform_Project
```

### 2. 编译

用 Keil 打开工程：

```
MDK-ARM/Visual_Platform_Project.uvprojx
```

按 **F7** 编译，产物输出到 `MDK-ARM/Visual_Platform_Project/`。

### 3. 烧录

连接 ST-Link，按 **F8**（Download）烧录。

命令行烧录：

```bash
ST-LINK_CLI.exe -c SWD UR -P MDK-ARM/Visual_Platform_Project/Visual_Platform_Project.hex -V -Rst
```

### 4. 修改外设配置

用 CubeMX 打开 `Visual_Platform_Project.ioc`，修改后 **GENERATE CODE**。

> ⚠️ CubeMX 重新生成会覆盖 `Core/Src` 与 `Core/Inc` 中的非 `USER CODE` 区域。所有自定义代码必须写在 `/* USER CODE BEGIN */` 与 `/* USER CODE END */` 之间，否则会被删除。

---

## 模块说明

### OLED（SSD1306）

- 分辨率 128×64，I2C 地址 `0x3C`（HAL 传 `0x78`）
- 采用**页寻址**：8 页 × 128 列，每字节的 bit0 是最上面一行
- 所有绘制函数只写显存 `OLED_FrameBuf[8][128]`，必须调用 `OLED_Refresh()` 才会显示到屏幕
- 字模为纵向取模、低位在上，与页寻址显存天然对齐

### W25Q128

- 容量 16 MB，页 256 B，扇区 4 KB，块 64 KB
- 使用 3 字节地址指令：`0x03` 读 / `0x02` 页编程 / `0x20` 扇区擦除 / `0xD8` 块擦除
- 状态寄存器 SR1：`bit0 = BUSY`，`bit1 = WEL`
- 写操作流程：`0x06` 写使能 → 发指令与数据 → 等 BUSY 清零
- **写前必须擦除**（NOR Flash 只能 1→0）

### AT24C256（待实现）

- 容量 32 KB，页 **64 B**，写入后需等待约 5 ms 内部编程
- 器件地址 `0x50`（HAL 传 `0xA0`），A0/A1/A2 接地
- 必须使用 `I2C_MEMADD_SIZE_16BIT`（8 位地址宽度是 24C01~24C16 用的）
- **WP 引脚必须接 GND**，否则芯片拒绝写入但读取正常

---

## 路线图

- [x] FreeRTOS 多任务框架
- [x] SSD1306 OLED 显示驱动
- [x] W25Q128 擦除 / 读写驱动
- [ ] AT24C256 EEPROM 驱动与参数持久化
- [ ] DCMI 补齐 HSYNC / VSYNC，接入 OV2640
- [ ] 视觉目标检测与坐标输出
- [ ] I2C1 总线互斥保护
- [ ] OLED 刷新策略优化（合并刷屏，降低总线占用）
- [ ] 参数 CRC 校验与掉电保护

---

## 贡献

欢迎提 Issue 或 Pull Request。

1. Fork 本仓库
2. 新建分支 `git checkout -b feature/your-feature`
3. 提交改动 `git commit -m "feat: 描述改动"`
4. 推送分支 `git push origin feature/your-feature`
5. 提交 Pull Request

---

## 许可证

本项目基于 [MIT License](LICENSE) 开源。
