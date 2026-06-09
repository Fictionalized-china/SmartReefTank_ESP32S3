[README.md](https://github.com/user-attachments/files/28740379/README.md)
# SmartReefTank ESP32-S3

SmartReefTank ESP32-S3 是一个基于 ESP-IDF 的智能海缸控制器固件工程，面向 ESP32-S3 N16R8 硬件平台。项目集成传感器采集、继电器/蜂鸣器执行控制、本地屏幕 UI、按键输入、BLE 近场控制、云端通信、RTC 计时和本地存储等功能。

## 功能概览

- 温度、pH、水位等传感器数据采集
- 继电器、蜂鸣器等执行器控制
- ST7789 显示屏与 LVGL 图形界面
- 按键输入与本地交互
- BLE 近场控制，便于小程序或移动端配网/控制
- Wi-Fi、HTTPS 云端通信与设备注册码生成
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

- `Gerber_PCB1_2026-06-06.zip`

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

> `MiniProgram_ESP/` 是小程序相关工程。目前只上传 ESP32-S3 固件仓库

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
