# 振源充电器监控设备

[![STM32](https://img.shields.io/badge/STM32-F407XX-blue)](https://www.st.com/zh/microcontrollers-microprocessors/stm32f407vg.html)
[![C](https://img.shields.io/badge/C-11-orange)](https://en.wikipedia.org/wiki/C11)
[![License](https://img.shields.io/badge/license-MIT-green)](LICENSE)

## 项目简介

振源充电器监控设备是基于 STM32F407 开发的嵌入式智能控制系统，用于监控和控制充电器模块。该设备通过 CAN 总线与充电器通信，并通过 MQTT 协议连接到云平台，实现远程监控、参数设置和状态上报功能。

### 主要特性

- **双通道充电控制**：支持最多 4 路独立充电通道（地址 0x80-0x83）的控制
- **多种充电模式**：支持慢充（5A）、正常（10A）、快充（20A）三种模式
- **MQTT 云平台接入**：通过以太网接入 MQTT 服务器，实现远程控制
- **CAN 总线通信**：与充电器模块进行实时数据交互
- **状态实时上报**：每 10 秒上报一次充电器状态
- **功率优先级管理**：支持 4 通道功率分配优先级设置
- **心跳保活机制**：内置心跳查询确保设置参数持续生效
- **故障检测保护**：过压、过流、短路、反接等多重保护

---

## 硬件架构

### 主控制器

- **MCU**：STM32F407VGT6
- **内核**：ARM Cortex-M4F @ 168MHz
- **Flash**：1MB
- **SRAM**：192KB
- **外设**：CAN、以太网（10/100M）、UART、GPIO

### 硬件接口

| 接口 | 功能 | 说明 |
|-----|------|------|
| CAN | 充电器通信 | 与充电模块进行控制指令和状态数据交互 |
| ETH | MQTT通信 | 通过以太网连接MQTT服务器 |
| UART | 调试输出 | 串口调试信息输出 |
| LED | 状态指示 | 网络状态、通信状态指示 |

---

## 软件架构

### 目录结构

```
Mini/
├── Src/              # 主程序源码
│   ├── main.c        # 主函数入口
│   ├── can.c         # CAN外设配置
│   ├── lwip.c        # LwIP网络协议栈配置
│   └── usart.c       # 串口配置
├── APP/              # 应用层代码
│   ├── CHARGER/      # 充电器控制应用
│   │   ├── app_charger.c/h     # 充电器控制逻辑
│   │   └── charger_can.h       # CAN协议定义
│   └── MQTT/         # MQTT协议处理
│       ├── app_mqtt.c/h         # MQTT应用层协议
│       └── mqtt_charger_bridge.c/h  # MQTT-充电器桥接层
├── BSP/              # 板级支持包
│   ├── CAN/          # CAN驱动
│   ├── ETH/          # 以太网驱动
│   ├── MQTT/         # MQTT客户端
│   └── cJSON/        # JSON解析库
├── Middlewares/      # 第三方中间件
│   └── LwIP/         # 轻量级TCP/IP协议栈
├── docs/             # 文档
│   └── MQTT_PROTOCOL.md  # MQTT协议文档
├── CMakeLists.txt    # CMake构建配置
└── README.md         # 项目说明
```

### 软件架构分层

```
┌─────────────────────────────────────────────────────┐
│                  MQTT Cloud Platform                 │
└─────────────────────┬───────────────────────────────┘
                      │ Ethernet (MQTT)
┌─────────────────────▼───────────────────────────────┐
│              APP/MQTT (MQTT Protocol Layer)         │
│  - 命令解析与应答                                     │
│  - 状态数据组装与上报                                 │
└─────────────────────┬───────────────────────────────┘
                      │ 数据接口
┌─────────────────────▼───────────────────────────────┐
│         APP/CHARGER (Charger Control Layer)         │
│  - 充电器控制逻辑                                     │
│  - 状态管理与查询                                     │
└─────────────────────┬───────────────────────────────┘
                      │ CAN接口
┌─────────────────────▼───────────────────────────────┐
│              BSP/CAN (CAN Driver Layer)              │
│  - CAN消息收发                                        │
│  - 协议封装                                           │
└─────────────────────┬───────────────────────────────┘
                      │ CAN Bus
┌─────────────────────▼───────────────────────────────┐
│              Charger Modules (0x80-0x83)             │
│  通道1(0x80) │ 通道2(0x81) │ 通道3(0x82) │ 通道4(0x83) │
└─────────────────────────────────────────────────────┘
```

---

## 功能说明

### 1. 充电模式控制

支持三种充电模式，通过 `SET_MODE` 命令设置：

| 模式 | 单路电流 | 双路合计电流 |
|-----|---------|-------------|
| SLOW（慢充） | 5A | 10A |
| NORMAL（正常） | 10A | 20A |
| FAST（快充） | 20A | 40A |

### 2. 双路同步输出

通过 `SET_POWER` 命令同步设置两个通道的输出参数：

- **电压范围**：45V - 90V
- **电流范围**：0A - 20A
- **通道地址**：0x80, 0x81, 0x82, 0x83

### 3. 单路独立设置

通过 `SET_CH` 命令单独设置某个通道的输出参数。

### 4. 功率优先级管理

通过 `SET_PRIORITY` 命令设置各通道功率分配优先级：

- 优先级范围：1-4（数值越小优先级越高）
- 示例：`[1,2,3,4]` 表示 0x80 最高优先级

### 5. 状态实时监控

每 10 秒自动上报以下状态信息：

- **整机状态**：环境温度、PFC温度、电网电压、LLC电压、警告、状态
- **通道状态**：设定电压/电流、输出电压/电流、运行状态、告警代码、功率限值

### 6. 心跳保活机制

程序内置心跳查询功能（`Charger_Task()`），确保 MQTT 设置的参数会一直生效。

---

## MQTT 协议

### 主题定义

| 主题 | 方向 | 说明 |
|-----|------|------|
| `charger/cmd` | 下行 | 接收控制命令 |
| `charger/ack` | 上行 | 命令应答 |
| `charger/state` | 上行 | 状态上报（每10秒） |

### 支持的命令

| 命令 | 功能 | 参数 |
|-----|------|------|
| `SET_MODE` | 充电模式控制 | mode, state |
| `SET_POWER` | 双路同步输出 | channels, cc, cv, state |
| `SET_CH` | 单路独立设置 | addr, cc, cv, state |
| `SET_PRIORITY` | 功率优先级 | priority[4] |

详细的协议文档请参考：[docs/MQTT_PROTOCOL.md](docs/MQTT_PROTOCOL.md)

---

## CAN 通信协议

### CAN ID 结构

```
CAN ID = 0x08 + 命令字 + 源地址 + 目标地址
```

### 命令定义

| 命令字 | 功能 | CAN ID |
|-------|------|--------|
| 0x50 | 设置电压、电流、开关 | 0x0850 |
| 0x60 | 设置功率优先级 | 0x0860 |
| 0x70 | 查询模块整机状态 | 0x0870 |
| 0x80 | 查询单路通道状态 | 0x0880 |

### 设备地址

- **监控板地址**：0x30
- **充电通道地址**：0x80, 0x81, 0x82, 0x83

---

## 编译与烧录

### 编译环境要求

- **编译器**：ARM GCC (arm-none-eabi-gcc)
- **构建工具**：CMake 3.22+
- **调试工具**：OpenOCD / J-Link

### 编译步骤

```bash
# 1. 进入项目目录
cd charge_zhenyuan/code/Mini

# 2. 创建构建目录
mkdir build && cd build

# 3. 配置构建
cmake .. -DCMAKE_BUILD_TYPE=Release

# 4. 编译
cmake --build . -j$(nproc)
```

### 烧录

使用 ST-Link 或 J-Link 进行烧录：

```bash
# 使用 ST-Link
st-flash write build/Mini.bin 0x8000000

# 或使用 flash.sh 脚本
./flash.sh
```

---

## 功能开关

在 `Src/main.c` 中可以控制各功能模块的开启/关闭：

```c
#define MQTT_CLIENT_ENABLE      1  // MQTT客户端功能开关
#define ETH_DIAG_ENABLE         1  // 以太网诊断功能开关
#define CHARGER_ENABLE          1  // 充电器功能开关
```

---

## 配置说明

### 网络配置

网络相关配置在 `Src/lwip.c` 中：

- IP 地址
- 子网掩码
- 网关地址
- MQTT 服务器地址和端口

### MQTT 配置

MQTT 相关配置在 `BSP/MQTT` 目录中：

- 客户端 ID
- 用户名/密码
- 主题订阅
- 心跳间隔

---

## 故障码定义

### 单路告警位（ch_alarm_t）

| 位 | 告警类型 | 说明 |
|----|---------|------|
| 0 | output_overvolt | 输出过压 |
| 1 | battery_overvolt | 电池过压 |
| 2 | output_overcurr | 输出过流 |
| 3 | battery_reverse | 电池反接 |
| 4 | output_short | 输出短路 |

### 整机警告位（module_warning_t）

| 位 | 警告类型 | 说明 |
|----|---------|------|
| 0 | grid_overvolt | 电网过压 |
| 1 | grid_undervolt | 电网欠压 |
| 3 | pfc_overtemp | PFC过温 |
| 4 | env_overtemp | 环境过温 |
| 6 | llc_output_overvolt | LLC输出过压 |
| 7 | llc_output_undervolt | LLC输出欠压 |
| 12 | comm_fail | 通讯失败 |

---

## 开源许可

本项目采用 MIT 许可证，详见 LICENSE 文件。

---

## 技术支持

如有问题或建议，请联系项目维护者。

---

## 更新日志

### v1.0.0 (2025-07-04)
- 初始版本发布
- 支持 MQTT 远程控制
- 支持双路同步输出
- 支持充电模式切换
- 支持功率优先级设置
- 支持 10 秒周期状态上报
- 添加心跳保活机制
