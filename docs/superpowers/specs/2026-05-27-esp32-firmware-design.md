# PressVox ESP32-S3 固件设计文档

版本：3.0 | 日期：2026-05-27 | 平台：Moji 小智 AI 衍生版 (ESP32-S3 + ES8311)

---

## 1. 项目目标

基于 Moji 小智 AI 衍生版实现 AI 语音输入器 ESP32 固件，完成"单键语音采集 → WebSocket 推流 → PC 端流式转写 → 逐字输入到 Claude Code"的 MVP 闭环。

## 2. 硬件平台

| 组件 | 芯片 | 接口 | 备注 |
|------|------|------|------|
| 主控 | ESP32-S3-WROOM-1-N16R8 | — | 16MB Flash, 8MB PSRAM |
| 音频编解码 | ES8311 | I2S + I2C (0x18) | ADC(麦克风) + DAC(喇叭, 暂不用) |
| 麦克风 | AP2718AT | 模拟 MEMS → ES8311 ADC | — |
| 功放 | NS4150B | PA_CTRL=GPIO9 | MVP 拉低禁用 |
| 按键 | 单按键 | GPIO0 | BOOT 引脚, 短按/长按/双击 |
| LED | 白色 LED | GPIO21 | 高电平点亮 |
| 显示屏 | GC9A01 (240×240 圆屏) | SPI (CS=15, DC=7, SCLK=16, MOSI=17, RST=18) | **MVP 不使用** |
| 电源 | USB-C 5V | — | 供电 + 串口烧录 |

> 板子自带 GC9A01 圆形 LCD，PCB 上已预留。但按用户要求 MVP 不驱动屏幕，仅用 LED 指示状态。

> **ES8311 vs ES7210**：ES8311 是低功耗单声道音频编解码器（ADC+DAC），配置比 ES7210 简单。I2C 地址 0x18（7-bit）。初始化参考小智 ESP32 开源项目。
>
> **GPIO0 注意事项**：GPIO0 是 ESP32 的 strapping pin（启动模式选择），作为按键使用时需外接上拉电阻，且启动时不能按下，否则进入下载模式。

### 引脚映射（已从 MoveCall/xiaozhi-esp32 代码确认）

| 功能 | 信号 | GPIO | 备注 |
|------|------|------|------|
| I2C SCL | ES8311_CCLK | **GPIO 4** | ES8311 控制接口 |
| I2C SDA | ES8311_CDATA | **GPIO 5** | ES8311 控制接口 |
| I2S MCLK | ES8311_MCLK | **GPIO 6** | 主时钟 |
| I2S WS | ES8311_LRCK | **GPIO 12** | 字时钟 |
| I2S BCK | ES8311_BCLK | **GPIO 14** | 位时钟 |
| I2S DIN | ES8311_DIN (麦克风) | **GPIO 13** | ES8311 → ESP32 (ADC 数据) |
| I2S DOUT | ES8311_DOUT (喇叭) | **GPIO 11** | ESP32 → ES8311 (DAC, MVP 暂不用) |
| 功放使能 | PA_CTRL | **GPIO 9** | NS4150B 使能, MVP 拉低禁用 |
| 按键 | BOOT | **GPIO 0** | 外接上拉, 按下列 GND |
| LED | STATUS_LED | **GPIO 21** | 白色 LED, 高电平点亮 |

> 来源: [movecall-moji-esp32s3/config.h](https://github.com/MoveCall/xiaozhi-esp32/blob/main/main/boards/movecall-moji-esp32s3/config.h)
>
> **采样率差异**: 小智项目使用 24kHz，但  PressVox 协议要求 **16kHz**。ES8311 和 I2S 初始化时需配置为 16kHz，不要直接复制小智的采样率参数。
>
> **GPIO0 注意事项**: GPIO0 是 Strapping Pin，启动时按下会进入下载模式。电路设计有外接上拉电阻，固件中配置为输入 + 内部上拉，使用 GPIO 双边沿中断检测按键。

## 3. 单键交互模型

### 3.1 按键操作定义

唯一的物理按键通过不同操作模式映射 3 种功能：

| 操作 | 判定条件 | 功能 | 发送消息 |
|------|---------|------|---------|
| **短按** | 按下 < 500ms 松开 | IDLE→START / RECORDING→STOP 切换 | `start` 或 `stop` |
| **双击** | 500ms 内连续两次短按 | RECORDING→发送给 Agent | `{"type":"agent","press":"short"}` |
| **长按** | 按下 ≥ 2s 松开 | 取消当前录音（任意状态回 IDLE） | 不发送任何消息，直接重置本地状态 |

### 3.2 状态机

```
                    ┌─ 长按2s ──▶ (取消, 回 IDLE) ─┐
                    │                                │
  IDLE ──短按──▶ RECORDING ──双击──▶ TRANSCRIBING ──▶ IDLE
    ▲              │    ▲                       │
    │              │    └── 短按 ──▶ TRANSCRIBING ┘
    │              │
    └── 长按2s ────┘ (取消, 无操作)
```

### 3.3 LED 状态指示

无屏幕，LED 是唯一的用户反馈通道：

| 状态 | LED 模式 | 含义 |
|------|---------|------|
| WiFi 连接中 | 快闪 3Hz | 正在连接网络 |
| IDLE（就绪） | 慢闪 1Hz | 等待操作 |
| RECORDING | 常亮 | 录音中，持续推流 |
| TRANSCRIBING | 双闪 (眨两下 / 秒) | 转写处理中 |
| 错误 | 快闪 10Hz × 5 次 | 操作失败，回到 IDLE |
| WiFi/WS 断开 | 灭 2s 闪 1 次 | 连接断开提醒 |

### 3.4 使用流程

```
用户在 PC 端先把光标定位到 VS Code Claude Code 输入框

  1. 短按按键 → LED 常亮 → 开始说话
     说话期间服务端自动检测静音，逐段转写 → 文字实时出现在 Claude Code 对话框

  2a. 短按按键 → LED 双闪 → 转写剩余文字 → 文字留在对话框（不发）→ LED 回到慢闪
      用户可以手动编辑后再发送

  2b. 双击按键 → LED 双闪 → 转写剩余文字 → 自动按 Enter → LED 回到慢闪
      文字直接发送给 Claude Code

  3a. 长按 2s → 取消 → LED 回到慢闪
      当前录音被丢弃，不发送任何数据
```

## 4. 任务架构

硬件简化后任务也减少：

| 任务 | 优先级 | 核心 | 栈 | 职责 |
|------|--------|------|-----|------|
| Button Task | 中 | Core 1 | 3KB | 按键扫描 + 消抖 + 短按/双击/长按识别 + LED 控制 |
| Audio Task | 高 | Core 0 | 4KB | I2S DMA 采集 → Ring Buffer |
| WS Task | 中 | Core 0 | 8KB | WebSocket 连接/收发/重连 + 协议状态管理 |
| WiFi Timer | — | — | — | 周期性检测连接 + 自动重连 |

### 任务间通信

```
Button Task ──(Queue: cmd_events)──▶ WS Task
WS Task ──(Queue: led_events)──────▶ Button Task
Ring Buffer: Audio Task 写入 → WS Task 读取（仅 RECORDING）
```

- `cmd_events` 队列：枚举 { START, STOP, AGENT, CANCEL }
- `led_events` 队列：枚举 { LED_IDLE, LED_RECORDING, LED_TRANSCRIBING, LED_ERROR, LED_WIFI_CONNECTING, LED_DISCONNECTED }

## 5. 音频流水线

```
AP2718AT 模拟 MEMS 麦
  → ES8311 ADC (模拟→I2S PCM)
  → I2S DIN (GPIO7, 典型值)
  → I2S RX DMA Buffer
  → Ring Buffer (10 帧 = 6.4KB)
  → WS Task 读取 → 拼装 binary 帧 → 发送
```

### 5.1 I2S 配置

| 参数 | 值 |
|------|-----|
| 模式 | I2S RX (Standard Philips) |
| 采样率 | 16kHz |
| 位深 | 16bit |
| 声道 | Mono |
| DMA 帧长 | 320 samples (640 bytes) = 20ms |

### 5.2 ES8311 初始化

ES8311 通过 I2C 配置（地址 0x18）：

1. 软复位
2. 设置 ADC 采样率 16kHz
3. 设置 ADC 位深 16bit
4. 设置 ADC 输入通道（单端/差分）
5. 设置 ADC 增益 (PGA)
6. 上电 ADC 通路
7. 配置 I2S 从模式（ESP32 提供 MCLK/BCK/WS）

初始化寄存器序列参考：小智 ESP32 项目的 `es8311_codec.c`。ES8311 比 ES7210 寄存器少很多（约 50 个寄存器 vs 100+）。

### 5.3 Ring Buffer

同 v2.0：10 帧容量，单生产者（Audio Task），单消费者（WS Task），Critical Section 保护。

## 6. WebSocket 通信

### 6.1 上行消息（ESP32 → 服务端）

| 操作 | 消息 | 按键触发 |
|------|------|---------|
| 开始录音 | `{"type":"start"}` | 短按 (IDLE 状态) |
| 停止录音 | `{"type":"stop"}` | 短按 (RECORDING 状态) |
| 发送 Agent | `{"type":"agent","press":"short"}` | 双击 (RECORDING 状态) |

长按取消：不发送任何消息，ESP32 本地重置状态。后续连接建立后直接进入 IDLE。

### 6.2 Binary 帧格式

```
┌─────────────────┬──────────────────────────┐
│  session_id     │  PCM samples              │
│  uint32 LE      │  int16 LE × 320           │
│  4 bytes        │  640 bytes                │
└─────────────────┴──────────────────────────┘
```

帧大小 644 bytes，每 20ms 一帧。session_id 由 ESP32 生成（uint32 LE，递增）。

### 6.3 下行消息（服务端 → ESP32）

| 消息 | 处理 |
|------|------|
| `{"type":"status","state":"recording"}` | LED → 常亮 |
| `{"type":"status","state":"transcribing"}` | LED → 双闪, 停止发送 audio |
| `{"type":"partial_result","text":"..."}` | 打印到串口日志（无屏幕可显示） |
| `{"type":"result","text":"..."}` | 打印到串口, LED → 慢闪 (回到 IDLE) |
| `{"type":"error","message":"..."}` | 打印到串口, LED → 快闪 5 次, LED → 慢闪 |

## 7. 模块清单

| 模块 | 文件 | 职责 |
|------|------|------|
| 入口 | `main.c` | 初始化 + 任务创建 |
| 按键 | `button.c/h` | GPIO0 按键扫描 + 消抖 + 短按/双击/长按识别 |
| LED | `led.c/h` | LED 模式控制（PWM 或 GPIO 闪烁定时器） |
| 音频编解码 | `es8311.c/h` | ES8311 I2C 初始化 + 寄存器配置 |
| 音频采集 | `audio_capture.c/h` | I2S RX 配置 + DMA 读取 → Ring Buffer |
| WiFi 管理 | `wifi_mgr.c/h` | STA 连接 + 断线自动重连 |
| WS 客户端 | `ws_client.c/h` | WS 连接/断线重连 + JSON 编解码 + binary 帧发送 |
| 环形缓冲 | `ring_buffer.c/h` | 线程安全环形缓冲区 |
| 配置 | `app_config.h` | WiFi SSID/PW, 服务器 IP, LED/按键 GPIO |
| 引脚映射 | `board_pins.h` | 所有 GPIO 宏定义（从原理图确认后填入） |

## 8. 启动顺序

```
main()
  1. NVS 初始化
  2. 读取 app_config.h → 连接 Wi-Fi STA（阻塞等待, 超时重试）
  3. ES8311 I2C 初始化 (配置 ADC 通路)
  4. I2S RX 初始化 + DMA 启动
  5. WebSocket 连接 ws://<server_ip>:8765/ws
  6. 按键 GPIO 初始化 (GPIO0, 上拉, 中断)
  7. LED GPIO 初始化, LED → 慢闪 (IDLE)
  8. xTaskCreate(audio_task)    ← 持续 I2S 采集 → Ring Buffer
  9. xTaskCreate(ws_task)       ← WebSocket 收发处理
  10. xTaskCreate(button_task)  ← 按键扫描 + LED 控制 (主循环, Core 1)
```

## 9. MVP 范围

### 做

- [ ] ESP-IDF 项目编译通过，所有模块就位
- [ ] ES8311 I2C 初始化 + ADC 通路配置
- [ ] I2S RX DMA 采集 16kHz/16bit/Mono PCM
- [ ] Ring Buffer 线程安全读写
- [ ] Wi-Fi STA 连接 + 自动重连
- [ ] WebSocket 连接 + start/stop/agent JSON + binary 帧发送
- [ ] 单按键短按/双击/长按识别
- [ ] LED 状态指示（慢闪/常亮/双闪/快闪错误）
- [ ] 下行消息接收 + 串口日志输出

### 不做

- [ ] NS4150B 功放 + 喇叭播放（等语音回复功能时再做）
- [ ] 配网（WiFi 硬编码）
- [ ] OTA
- [ ] 电池 / 低功耗
- [ ] 屏幕

## 10. 自测方法

逐模块验证顺序：

```
1. 串口输出 "Hello  PressVox " + 芯片信息 (ESP_LOG)
2. I2C 总线扫描 → 确认 ES8311 在 0x18 可读写
3. ES8311 寄存器 dump → 确认采样率/位深配置生效
4. I2S DMA 采集 → dump 一段 PCM 到串口，用 Python 转 WAV 听音质
5. WiFi 连接 → ping 服务端 IP
6. WS 连接 → 发送手工 JSON 测试 start/stop
7. 按键中断 → 串口打印 press/release 事件 + 时长
8. LED → 依次测试各模式
9. 全链路：按键启动 → 录音 → 服务端转写 → 确认文字出现在 VS Code
```

服务端启动命令：
```bash
cd server && python -m server.main
# 服务: ws://0.0.0.0:8765/ws
# 健康: curl http://localhost:8765/health
```

## 11. 风险

| 风险 | 严重度 | 缓解 |
|------|--------|------|
| GPIO0 按键冲突（strapping pin） | 高 | 确保上电时不按按键；按键仅使用 GPIO 中断，不改变 GPIO0 电平配置 |
| ES8311 引脚与原理图不一致 | 高 | **先看 oshwhub 原理图确认每根引脚**，不要盲写 |
| ES8311 驱动调试 | 中 | 参考小智开源项目的 `es8311_codec.c`，寄存器少、社区资料多 |
| 单键操作容易误触 | 中 | 500ms 双击窗口 + 2s 长按阈值，加消抖 |
| 无屏幕无反馈调试困难 | 低 | LED 状态指示 + 串口详细日志 |

## 12. 参考资料

- docs/ES8311 规格书（如已放入 docs 文件夹）
- docs/esp32-s3_technical_reference_manual_cn.pdf — I2S/WiFi/GPIO 章节
- docs/protocol.md — WebSocket 通信协议
- server/server/main.py — 服务端实际实现
- server/server/silence_detector.py — 静音检测参数
- 小智 ESP32 开源项目 ES8311 驱动: https://github.com/78/xiaozhi-esp32
- **本板 ES8311 驱动 + 引脚配置（直接参考）**: https://github.com/MoveCall/xiaozhi-esp32/tree/main/main/boards/movecall-moji-esp32s3
- 板级引脚定义 config.h: https://github.com/MoveCall/xiaozhi-esp32/blob/main/main/boards/movecall-moji-esp32s3/config.h
- oshwhub 原理图: https://oshwhub.com/movecall/moji-xiaozhi-ai-derivative-editi
