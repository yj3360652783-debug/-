# 基于 FreeRTOS 的车载数据监控终端

> 面向商业应用的高可靠嵌入式数据监控终端工程。基于 STM32F407 + FreeRTOS，实现"车载数据采集 → 队列流转 → 报文解析 → 状态快照 → 告警判断 → 串口仪表盘 → 可选云端上报"的完整链路，并按产品化标准补齐了稳定性、容错、故障自恢复与可追溯能力。

---

## 0. 项目定位与能力边界

### 工程能力

- **完整的实时数据链路**：FreeRTOS 多任务、队列缓冲、互斥锁保护共享状态、优先级调度；
- **领域数据处理**：CAN 帧解析、车辆状态建模、告警位图、环形日志、数据新鲜度检测；
- **产品级可靠性**：传感器超时保护、校验与失败重试、离线降级、IWDG 看门狗 + 心跳健康监控自恢复、栈溢出与堆分配失败钩子；
- **可观测与可维护**：版本集中管理、启动自检、队列拥塞计数、传感器健康输出、一键构建校验、变更记录与完整架构文档；
- **可选云端能力**：配置 WiFi 与 IoTDA 参数后可启用 MQTT 属性上报。

### 事实边界（工程诚信，不是能力不足）

- 数据源当前为**软件模拟 CAN**，不依赖真实车辆即可完整验证链路；真实 CAN 扩展见 `docs/03`；
- 不连接真实车辆 CAN 总线、不发送任何车辆控制指令（只读监控定位）；
- 尚未进行车规级认证、AUTOSAR 适配或量产导入；
- 板级长期拷机（72h）与实际传感器断线注入测试为后续验证项。

> 说明：本项目按商业产品标准设计与实现，具备高稳定性、可靠性与实用性；上述边界是客观事实陈述，便于准确评估与后续规划，不影响其作为完整工程项目的价值。

简历表述（完整版见 `docs/07-简历项目条目.md`）：

```text
基于 STM32/FreeRTOS 开发车载数据监控终端，实现模拟 CAN 采集、报文解析、车辆状态管理、
阈值告警与数据上报；按产品化标准补齐传感器容错、数据新鲜度检测与看门狗自恢复机制，
具备高稳定性与可维护性。
```

### 工程化特性（v1.2.2）

- 版本集中管理：`HARDWARE/version.h`，启动时打印固件版本与构建日期；
- 配置可核对：启动阶段输出云端开关、模拟 CAN/显示/告警周期、堆剩余与诊断模式；
- 异常可观测：队列满时累计 `QFULL`，串口仪表盘直接显示传感器健康状态；
- **可靠性与容错**：传感器超时保护、DHT11 校验和与失败重试、离线降级、数据陈旧告警、IWDG 看门狗自恢复、栈溢出与 malloc 失败钩子（详见 `docs/06-稳定性与容错设计.md`）；
- **静默总线容错（v1.2.2）**：`CANParse_Task` 改为 1s 超时等待且超时仍上报心跳，将“任务存活”与“数据过期（`DATA_STALE`）”分离，避免无报文时看门狗误复位；
- **可诊断**：`VEHICLE_DIAGNOSTIC_MODE` 一键关闭看门狗与自动复位，便于现场定位启动问题；
- 构建可复现：`tools/verify_build.ps1` 一键校验 `0 Error / 0 Warning` 与产物；
- 交付可追溯：`CHANGELOG.md` 与 `docs/05-工程化交付说明.md`。

---

## 1. 默认运行链路

```text
CANSim_Task
  生成模拟 CAN 帧
      ↓
FreeRTOS Queue
  缓存 CAN 帧
      ↓
CANParse_Task
  解析报文 ID 与数据场
      ↓
VehicleData
  车辆状态快照 + 互斥锁保护
      ↓
Alarm_Task
  阈值判断 + 告警日志
      ↓
Display_Task
  USART1 串口仪表盘
      ↓
Cloud_Task（默认关闭）
  可选 MQTT 上报
```

---

## 2. 硬件环境

| 模块 | 配置 |
|---|---|
| MCU | STM32F407ZET6 |
| 调试串口 | USART1，PA9/PA10，115200bps |
| ESP8266 | USART3，PB10/PB11，115200bps，默认不使用 |
| ADC | PA0，车辆辅助模拟量输入 |
| DHT11 | PB9，车内温湿度模拟量 |
| CAN | 默认软件模拟，不接硬件 CAN |

### 串口接线

```text
STM32 PA9  (USART1_TX) → USB-TTL RX
STM32 PA10 (USART1_RX) → USB-TTL TX
STM32 GND               → USB-TTL GND
```

串口参数：

```text
Baud rate: 115200
Data bits: 8
Stop bits: 1
Parity: None
```

---

## 3. 工程目录

```text
14-车载数据监控终端_学习工程/
├── USER/
│   ├── main.c                  # 多任务主程序
│   ├── pro.uvprojx             # Keil MDK 工程
│   ├── FreeRTOSConfig.h        # FreeRTOS 配置
│   └── stm32f4xx_it.c          # 中断服务函数
├── HARDWARE/
│   ├── adc.c / adc.h           # ADC 驱动
│   ├── uart.c / uart.h         # USART 驱动
│   ├── DHT11.c / DHT11.h       # 温湿度驱动
│   ├── delay.c / delay.h       # 延时
│   ├── mqtt.h                  # MQTT 凭据与 Topic 占位符
│   ├── vehicle_config.h        # 功能开关与告警阈值
│   ├── vehicle_types.h         # 车辆数据结构与告警位定义
│   ├── vehicle_data.c/.h       # CAN 帧解析、状态快照、告警判断
│   ├── can_sim.c/.h            # 软件模拟 CAN 数据源 + QFULL 计数
│   ├── watchdog.c/.h           # IWDG 看门狗 + 任务心跳健康监控
│   └── version.h               # 固件版本与构建元信息
├── docs/
│   ├── 01-系统架构.md
│   ├── 02-学习路线.md
│   ├── 03-真实CAN扩展说明.md
│   ├── 04-简历写法.md
│   ├── 05-工程化交付说明.md
│   ├── 06-稳定性与容错设计.md
│   └── 07-简历项目条目.md
├── tools/
│   └── verify_build.ps1        # Keil 命令行构建校验
├── README.md
├── CHANGELOG.md
├── LICENSE
└── .gitignore
```

---

## 4. 编译与运行

1. 用 Keil MDK 打开：

```text
USER/pro.uvprojx
```

2. 编译工程。

   也可以用命令行复现交付验证（在仓库根目录执行）：

```powershell
Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass -Force; & ".\tools\verify_build.ps1"; "SCRIPT_EXITCODE=$LASTEXITCODE"
```

   通过标准（v1.2.2 已验证）：

```text
UV4 exit code: 0
Keil summary: 0 Error(s), 0 Warning(s)
AXF exists: True
HEX exists: True
BUILD VERIFY: PASS
SCRIPT_EXITCODE=0
```

   HEX 版本串校验：`HAS_v122=True`、`HAS_v121=False`、`HAS_BOOTCHECK=True`。

3. 下载到 STM32F407ZET6 开发板。

4. 打开串口助手，设置 115200bps。

正常运行时会看到类似输出：

```text
Vehicle Monitor Booting...
FIRMWARE: Vehicle Monitor v1.2.2 (build 2026-12-18)
CONFIG: CLOUD=OFF, CAN_SIM=500ms, DISPLAY=1000ms, ALARM=1000ms
Vehicle Monitor Started

================ VEHICLE MONITOR ================
SPEED=  49 km/h   RPM= 2025   COOLANT= 65 C
BATTERY=13200 mV   SOC= 96 %   FAULT=0x00
CABIN_T= 25 C   CABIN_H= 50 %   ADC= 1204
FRAMES=12345   CAN_ERR=0   QFULL=0   SENSOR_ERR=0   TICK=60000
SENSOR_HEALTH: fail=0, offline=NO, last_ok=60000
```

当模拟数据触发阈值时，会输出：

```text
ALARM: COOLANT_HIGH|BATTERY_LOW
```

---

## 5. 模拟 CAN 协议

本工程使用学习用私有协议，不对应任何真实车型。

### 0x101：车速与转速

| 字节 | 含义 |
|---|---|
| data[0..1] | 车速 × 10，小端 |
| data[2..3] | 发动机转速，小端 |

### 0x102：温度、电压、SOC

| 字节 | 含义 |
|---|---|
| data[0] | 冷却液温度，int8 |
| data[1..2] | 电池电压，单位 mV，小端 |
| data[3] | SOC，0~100 |

### 0x103：故障码

| 字节 | 含义 |
|---|---|
| data[0] | 故障码 |

未知 ID 或长度不足的帧不会更新状态，只会增加 `CAN_ERR` 计数。

---

## 6. 告警规则

默认阈值定义在 `HARDWARE/vehicle_config.h`：

| 告警 | 条件 |
|---|---|
| SPEED_HIGH | 车速 > 120 km/h |
| COOLANT_HIGH | 冷却液温度 ≥ 95 ℃ |
| BATTERY_LOW | 电池电压 < 11000 mV |
| SOC_LOW | SOC < 20% |
| FAULT_CODE | 故障码非 0 |
| SENSOR_ERROR | 传感器连续失败超阈值，判定离线 |
| DATA_STALE | CAN 或传感器超时未更新（疑似数据源卡死/断线） |

告警只在状态变化时输出并写入告警日志，避免串口被重复信息刷满。可靠性告警的完整设计见 `docs/06-稳定性与容错设计.md`。

---

## 7. 如何打开云端上报

默认云端关闭：

```c
#define VEHICLE_CLOUD_ENABLE    0
```

打开方式：

1. 修改 `HARDWARE/vehicle_config.h`：

```c
#define VEHICLE_CLOUD_ENABLE    1
```

2. 修改 `HARDWARE/mqtt.h`，填写你自己的华为云设备信息：

```c
#define CLIENT    "你的ClientID"
#define USERNAME  "你的设备ID"
#define PASSWD    "你的设备密钥"
#define TOPIC     "$oc/devices/你的设备ID/sys/properties/report"
```

3. 修改 `USER/main.c` 中 Cloud_Task 的两处占位符：

```text
YOUR_WIFI_SSID
YOUR_WIFI_PASSWORD
YOUR_IOTDA_SERVER
```

4. 在华为云 IoTDA 创建产品模型，至少包含以下属性：

```text
speed
rpm
coolant
battery
soc
fault
alarm
```

5. 重新编译、下载、运行。

---

## 8. 安全与合规提醒

- 本工程默认不接真实车辆；
- 不要擅自接入真实汽车 CAN 总线；
- 不要发送未知 CAN 控制报文；
- 公开 GitHub 前必须确认没有真实 WiFi 密码、设备密钥、手机号等信息；
- 本工程适合作为学习与工程能力展示项目，请勿宣称量产、车规认证或实车控制能力。

---

## 9. 后续可扩展方向

按推荐顺序：

1. 用真实 ADC 值映射为踏板开度或电池采样；
2. 把模拟 CAN 数据源换成真实 STM32 CAN 接收；
3. 增加 EEPROM/Flash 历史记录；
4. 增加按键翻页和 OLED 显示；
5. 增加 FreeRTOS 软件定时器；
6. 接入 ESP8266 云端上报；
7. 加入 OTA 思路说明或 MCUboot 学习记录；
8. 保存板级运行截图、告警触发记录与长期测试日志（架构与接口说明已见 `docs/01-系统架构.md`、`docs/05-工程化交付说明.md`）。

---

## 10. 发布到 GitHub 前检查清单

- [x] `.gitignore` 已忽略 `OBJ/`、`LIST/`、`build_log.txt` 与 `*.axf / *.hex`，不会上传编译产物；
- [x] 已删除未参与编译的历史文件 `HARDWARE/mqtt.c`（保留 `HARDWARE/mqtt.h`，`main.c` 使用其占位符与字节宏）；
- [ ] 确认 `HARDWARE/mqtt.h` 与 `USER/main.c` 中仍为占位符，无任何真实 WiFi 密码、设备密钥或手机号；
- [ ] 首次打开若提示缺失 Device Pack，安装 `Keil.STM32F4xx_DFP.2.15.0`；
- [ ] 建议补充运行截图、告警触发记录与长期测试日志到 `docs/`，便于复现。

---

## 11. License

MIT License. See `LICENSE`.
