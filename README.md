# SmartReefTank ESP32-S3

SmartReefTank ESP32-S3 是一个基于 ESP-IDF 的智能海缸控制器固件工程，面向 ESP32-S3 N16R8 硬件平台。项目集成传感器采集、继电器/蜂鸣器执行控制、本地屏幕 UI、按键输入、BLE 近场控制、云端通信、RTC 计时和本地存储等功能。

## 功能概览

- 温度、pH、水位等传感器数据采集
- 继电器、蜂鸣器等执行器控制
- ST7789 显示屏与 LVGL 图形界面
- 按键输入与本地交互
- BLE 近场控制，便于小程序或移动端配网/控制
- BLE 近场通信为主；Wi-Fi/HTTPS 云端通信代码保留但当前主控不常驻启用，异地控制建议交给独立网关
- DS3231 RTC 时间保持
- AT24C32、NVS 与 FATFS 存储
- Task Watchdog 与双核运行任务划分
- OTA 分区表预留

## 硬件平台

- MCU：ESP32-S3
- Flash：16 MB
- PSRAM：Octal PSRAM，80 MHz
- 显示：ST7789
- RTC：DS3231
- EEPROM：AT24C32
- 温度传感器：DS18B20 / OneWire
- pH 采集：ADC
- 其他外设：按键、水位 GPIO、继电器、蜂鸣器等

硬件资料位于 `Hardware/`：

- `ST_ESP.eprj2`
- `Gerber_PCB1_2026-06-06.zip`
- `ST_ESP_backup/`

## 硬件选型说明

本工程当前面向 ESP32-S3 N16R8 方案设计：

- ESP32-S3：提供双核 MCU、BLE、Wi-Fi、充足 GPIO，并支持 LVGL 屏幕 UI、传感器采集和本地控制任务并行运行。
- 16 MB Flash：用于 factory/OTA/FATFS 分区，方便后续 OTA、日志、资源文件或历史数据扩展。
- 8 MB Octal PSRAM：主要用于 LVGL/UI 栈、图形缓冲和较大的动态数据，降低内部 RAM 压力。
- ST7789 240×320 SPI 屏：成本低、驱动简单，适合本地 Dashboard 和设置菜单。
- DS18B20：数字温度传感器，OneWire 接线简单，适合水温采集。
- pH 模块：通过 ESP32-S3 ADC1_CH0 读取模拟电压，软件侧做 offset/scale 校准。
- 浮球水位开关：GPIO 输入，硬件简单可靠，用于低水位/补水逻辑。
- DS3231 RTC：断电后保持时间，避免完全依赖网络校时。
- AT24C32 EEPROM：与 DS3231 常见模块共板，用于少量历史/配置类数据备份。
- 继电器输出：用于灯光、加热、水泵等 AC/DC 负载开关控制。
- 蜂鸣器：用于本地报警提示。
- 四按键：SET/UP/DOWN/BACK，保证脱离手机时仍可本地操作。

当前固件启动 BLE、本地 UI、采集和控制任务；Wi-Fi 前置初始化和 CloudTask 已停用，以避免 Wi-Fi/HTTPS/TLS 占用内部 RAM 导致稳定性问题。异地控制推荐使用独立 ESP32 网关：网关连接 Wi-Fi/云端，鱼缸主控保持 BLE 本地控制。

## 引脚映射

### 显示屏 ST7789

| 功能 | GPIO | 说明 |
| --- | --- | --- |
| SCK | GPIO12 | SPI2 SCLK |
| MOSI | GPIO11 | SPI2 MOSI |
| CS | GPIO10 | 片选 |
| RST | GPIO9 | 复位 |
| DC | GPIO13 | 数据/命令选择 |
| Backlight | 未单独定义 | 当前驱动接口保留 `st7789_backlight()`，硬件若接固定背光可不占 GPIO |

显示参数：

- 分辨率：240×320
- 色彩：RGB565
- SPI：SPI2_HOST，Mode 0，40 MHz

### 传感器输入

| 功能 | GPIO / 通道 | 说明 |
| --- | --- | --- |
| DS18B20 DQ | GPIO4 | OneWire，建议外接 4.7 kΩ 上拉到 3.3 V |
| pH ADC | GPIO1 / ADC1_CH0 | 12-bit，ADC_ATTEN_DB_12，0~3.3 V 量程 |
| 水位浮球 | GPIO38 | 输入，上拉；当前逻辑为低电平表示水位正常 |

### 执行器输出

| 功能 | GPIO | 说明 |
| --- | --- | --- |
| 灯光继电器 | GPIO5 | 低电平吸合，高电平释放 |
| 加热继电器 | GPIO6 | 低电平吸合，高电平释放 |
| 水泵继电器 | GPIO14 | 低电平吸合，高电平释放 |
| 蜂鸣器 | GPIO21 | 高电平开启，低电平关闭 |

### 按键输入

| 按键 | GPIO | 说明 |
| --- | --- | --- |
| SET | GPIO15 | 确认/进入 |
| UP | GPIO16 | 上/增加 |
| DOWN | GPIO17 | 下/减少 |
| BACK | GPIO18 | 返回 |

按键输入使用内部上拉，低电平表示按下。软件消抖为 30 ms，长按阈值 1 s，长按后 200 ms 连发。

### I2C 设备

| 设备 | 地址 | GPIO | 说明 |
| --- | --- | --- | --- |
| DS3231 RTC | 0x68 | SCL=GPIO8，SDA=GPIO7 | 100 kHz I2C |
| AT24C32 EEPROM | 0x57 | SCL=GPIO8，SDA=GPIO7 | 与 DS3231 共享 I2C 总线，容量 4096 bytes |

### BLE 通信

BLE 不占用外部 GPIO。当前鱼缸主控作为 BLE Peripheral 广播：

- 广播名：`SmartReef-XXXXXX`
- Service UUID：`0000FFF0-0000-1000-8000-00805F9B34FB`
- Command：`0000FFF1-0000-1000-8000-00805F9B34FB`
- Status：`0000FFF2-0000-1000-8000-00805F9B34FB`
- Identity：`0000FFF3-0000-1000-8000-00805F9B34FB`

## 目录结构

```text
SmartReefTank/
├── Hardware/              # PCB、Gerber 等硬件资料
├── certificates/          # HTTPS/TLS 证书
├── components/            # 业务组件
│   ├── actuator/          # 执行器与控制任务
│   ├── app/               # 全局类型与状态
│   ├── ble/               # BLE 近场控制
│   ├── display/           # ST7789 + LVGL 显示
│   ├── input/             # 按键输入
│   ├── network/           # 云端通信
│   ├── protocol/          # 控制协议解析
│   ├── sensor/            # 传感器采集任务
│   ├── storage/           # NVS / EEPROM / FATFS 存储
│   └── timekeeper/        # RTC 与系统时间
├── drivers/               # 底层驱动
│   ├── at24c32/
│   ├── ds18b20/
│   ├── ds3231/
│   ├── onewire/
│   ├── ph_adc/
│   └── st7789/
├── main/                  # app_main 入口
├── scripts/               # 辅助脚本
├── CMakeLists.txt
├── partitions.csv         # 16 MB Flash 分区表
├── sdkconfig.defaults     # 推荐默认配置
└── dependencies.lock      # ESP-IDF 组件依赖锁定
```

> `MiniProgram_ESP/` 是小程序相关工程。如果只上传 ESP32-S3 固件仓库，可以按需排除该目录。

## 软件依赖

- ESP-IDF：6.0.1
- Target：`esp32s3`
- LVGL：8.4.0
- Espressif `esp_lvgl_port`：1.4.0

依赖信息记录在 `dependencies.lock`，组件管理器会在构建时按需恢复依赖。

## 快速开始

### 1. 准备 ESP-IDF 环境

请先安装并启用 ESP-IDF 环境。Windows PowerShell 示例：

```powershell
cd D:\Espressif\frameworks\esp-idf-v6.0.1
.\export.ps1
```

如果你的 ESP-IDF 安装路径不同，请按本机实际路径调整。

### 2. 进入工程目录

```powershell
cd ....
```

### 3. 设置目标芯片

```powershell
idf.py set-target esp32s3
```

### 4. 配置项目

```powershell
idf.py menuconfig
```

常见需要检查的配置：

- Flash size：16 MB
- PSRAM：启用 Octal PSRAM
- Partition table：使用 `partitions.csv`
- Wi-Fi / BLE / TLS / LVGL 相关选项

### 5. 构建

```powershell
idf.py build
```

### 6. 烧录与串口监视

将串口号替换为你的实际端口，例如 `COM5`：

```powershell
idf.py -p COM5 flash monitor
```

退出串口监视：

```text
Ctrl + ]
```

## 分区表

项目使用 16 MB Flash 自定义分区：

| 分区 | 类型 | 大小 | 说明 |
| --- | --- | --- | --- |
| `nvs` | data/nvs | 144 KB | 参数存储 |
| `otadata` | data/ota | 8 KB | OTA 状态 |
| `phy_init` | data/phy | 4 KB | PHY 初始化 |
| `factory` | app/factory | 2 MB | 出厂固件 |
| `ota_0` | app/ota_0 | 3 MB | OTA 槽 0 |
| `ota_1` | app/ota_1 | 3 MB | OTA 槽 1 |
| `storage` | data/fat | 约 7.8 MB | FATFS 数据区 |

## 运行任务

固件入口位于 `main/main.c`，主要任务包括：

- `Storage`：配置与数据存储
- `Timekeeper`：RTC 与系统时间维护
- `UI`：LVGL 页面与显示刷新
- `Input`：按键输入
- `Acquire`：传感器采集
- `Control`：控制逻辑与执行器调度
- BLE 任务：近场控制服务

全局队列包括：

- `g_sensor_queue`
- `g_command_queue`
- `g_key_queue`
- `g_storage_queue`

## 仓库地址

```text
https://github.com/Fictionalized-china/SmartReefTank_ESP32S3.git
```
