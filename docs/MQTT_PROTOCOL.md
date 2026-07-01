# MQTT 充电器协议文档

## 概述

本文档描述充电器MQTT协议，用于通过MQTT控制充电器输出和查询状态。

## 主题

| 主题 | 方向 | 说明 |
|-----|------|------|
| `charger/cmd` | 下行 | 接收控制命令 |
| `charger/ack` | 上行 | 命令应答 |
| `charger/state` | 上行 | 状态上报（每10秒） |

## 命令列表

### 1. SET_MODE - 充电模式控制

设置充电器开机/关机，支持慢充、正常、快充三种模式。

**下行命令（charger/cmd）：**
```json
{
  "cmd": "SET_MODE",
  "mode": "SLOW|NORMAL|FAST",
  "state": "on|off"
}
```

**参数说明：**
- `mode`: 充电模式
  - `SLOW` - 慢充单路 5A——2路合计10A
  - `NORMAL` - 正常单路 10A——2路合计20A
  - `FAST` - 快充单路 20A——2路合计40A
- `state`: 开关状态
  - `on` - 开机
  - `off` - 关机

**上行应答（charger/ack）：**
```json
{
  "cm": "SET_MODE",
  "re": "OK|FAIL",
  "ch": [...],
  "pr": [1,2,3,4]
}
```

---

### 2. SET_POWER - 双路同步输出

同步设置两个通道的输出电压和电流。

**下行命令（charger/cmd）：**
```json
{
  "cmd": "SET_POWER",
  "channels": ["0x80", "0x81"],
  "cc": 13.0,
  "cv": 71.8,
  "state": "on|off"
}
```

**参数说明：**
- `channels`: 通道地址数组（2个通道），可选 `0x80`, `0x81`, `0x82`, `0x83`
- `cc`: 输出电流（A），范围 0-20A
- `cv`: 输出电压（V），范围 45-90V
- `state`: 开关状态，`on` 或 `off`

**上行应答（charger/ack）：**
```json
{
  "cm": "SET_POWER",
  "re": "OK|FAIL",
  "ch": [
    {
      "ad": "80",
      "vs": 71.8,
      "is": 13.0,
      "rs": 3,
      "ac": 0,
      "pl": 13.0
    },
    {
      "ad": "81",
      "vs": 71.8,
      "is": 13.0,
      "rs": 3,
      "ac": 0,
      "pl": 13.0
    }
  ]
}
```

---

### 3. SET_CH - 单路独立设置

单独设置某个通道的输出电压和电流。

**下行命令（charger/cmd）：**
```json
{
  "cmd": "SET_CH",
  "addr": "0x80",
  "cc": 10.0,
  "cv": 50.0,
  "state": "on|off"
}
```

**参数说明：**
- `addr`: 通道地址，`0x80`, `0x81`, `0x82`, `0x83` 之一
- `cc`: 输出电流（A），范围 0-20A
- `cv`: 输出电压（V），范围 45-90V
- `state`: 开关状态，`on` 或 `off`

**上行应答（charger/ack）：**
```json
{
  "cm": "SET_CH",
  "re": "OK|FAIL",
  "ch": [
    {
      "ad": "80",
      "vs": 50.0,
      "is": 10.0,
      "rs": 3,
      "ac": 0,
      "pl": 10.0
    }
  ]
}
```

---

### 4. SET_PRIORITY - 功率优先级

设置各通道的功率分配优先级。

**下行命令（charger/cmd）：**
```json
{
  "cmd": "SET_PRIORITY",
  "priority": [1, 2, 3, 4]
}
```

**参数说明：**
- `priority`: 优先级数组 [ch1, ch2, ch3, ch4]
  - 数值越小优先级越高
  - 例如 `[1,2,3,4]` 表示 0x80 最高优先级，0x83 最低
  - 例如 `[5,4,1,2]` 表示 0x82 最高优先级，0x80 最低

**上行应答（charger/ack）：**
```json
{
  "cm": "SET_PRIORITY",
  "re": "OK|FAIL",
  "priority": [1, 2, 3, 4]
}
```

---

## 字段说明

### 应答公共字段

| 字段 | 类型 | 说明 |
|-----|------|------|
| `cm` | string | 命令名称（cmd） |
| `re` | string | 执行结果，`OK` 或 `FAIL` |

### 通道字段（ch）

| 字段 | 类型 | 说明 |
|-----|------|------|
| `ad` | string | 通道地址（如 "80"） |
| `vs` | float | 设定电压（V） |
| `is` | float | 设定电流（A） |
| `rs` | int | 运行状态 |
| `ac` | int | 告警代码 |
| `pl` | float | 功率限值（A） |

### 运行状态（rs）

| 值 | 说明 |
|----|------|
| 0 | 待机关机 |
| 1 | 待机 |
| 2 | 预充电中 |
| 3 | 充电中 |

---

## 参数范围

| 参数 | 最小值 | 最大值 | 单位 |
|-----|-------|-------|------|
| 输出电压 | 45 | 90 | V |
| 输出电流 | 0 | 20 | A |
| 通道地址 | 0x80 | 0x83 | - |

---

## 错误处理

当命令执行失败时，应答包含错误信息：

```json
{
  "cm": "命令名",
  "re": "FAIL",
  "ms": "错误描述"
}
```

**常见错误：**
- `Invalid state, must be 'on' or 'off'` - state 参数错误
- `Voltage out of range (45-90V)` - 电压超出范围
- `Current out of range (0-20A)` - 电流超出范围
- `Unknown command` - 未知命令

---

## 示例

### 慢充模式开机
```json
// 发送
{"cmd":"SET_MODE","mode":"SLOW","state":"on"}

// 应答
{"cm":"SET_MODE","re":"OK","ch":[...],"pr":[1,2,3,4]}
```

### 双路快充输出
```json
// 发送
{"cmd":"SET_POWER","channels":["0x80","0x81"],"cc":20,"cv":75.6,"state":"on"}

// 应答
{"cm":"SET_POWER","re":"OK","ch":[{...},{...}]}
```

### 单路设置
```json
// 发送
{"cmd":"SET_CH","addr":"0x82","cc":15,"cv":60,"state":"on"}

// 应答
{"cm":"SET_CH","re":"OK","ch":[{...}]}
```

### 设置优先级
```json
// 发送
{"cmd":"SET_PRIORITY","priority":[1,3,2,4]}

// 应答
{"cm":"SET_PRIORITY","re":"OK","priority":[1,3,2,4]}
```



# 程序带心跳查询-保证上述MQTT设置参数会一直生效

```c
#if CHARGER_ENABLE
    /* 充电器周期任务 */
    Charger_Task();
#endif
```

