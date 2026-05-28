# ESP32 固件新增功能说明

版本：1.0 | 日期：2026-05-28 | 目标：对接 PressVox Desktop 上位机

---

## 1. 背景

PressVox Desktop 上位机即将开发（Tauri 桌面应用），需要 ESP32 固件配合新增少量功能，使上位机能展示硬件实时状态。改动量约 **30 行 C 代码 + 2 个新消息类型**，不影响现有语音输入核心流程。

## 2. 变更总览

| 优先级 | 功能 | 改动文件 | 工作量 |
|--------|------|---------|--------|
| **P0（必须）** | 长按发送 cancel 而非 stop | `ws_client.c` | 2 行 |
| **P0（必须）** | 新增 telemetry 遥测帧 | `ws_client.c` + `app_config.h` | ~20 行 |
| **P1（建议）** | 新增 fw_version 常量 | `app_config.h` | 1 行 |
| P2（v2，本次不做） | 电池电量 ADC 采集 | — | — |

---

## 3. P0：长按取消（cancel）

### 3.1 现状

当前固件长按（> 2s）发送 `{"type":"stop"}` 给服务端，触发转写剩余 + typewrite。这与协议规范 v1.3 不一致——规范要求长按 = 取消（ESP32 端本地处理，丢弃 buffer，不发送消息给 Server）。

### 3.2 所需改动

**文件**：`ws_client.c`，`ws_client_task()` 函数中的 `CMD_STOP` / `CMD_CANCEL` case。

改动逻辑：

1. 将 `BTN_EVT_LONG` 映射从 `CMD_STOP` 改为 `CMD_CANCEL`（在 `button.c`）
2. 在 `ws_client_task()` 中：`CMD_CANCEL` 不清空 ring buffer，不发送任何消息给 Server，仅设置 `s_recording = false` 并通知 LED 切换到 IDLE

### 3.3 参考实现

```c
// button.c — 改动：长按发送 CMD_CANCEL 而非 CMD_STOP
case BTN_EVT_LONG:
    cmd = CMD_CANCEL;  // 原来是 CMD_STOP
    break;

// ws_client.c — ws_client_task() 中 CMD_CANCEL 分支（当前已存在，确认行为正确即可）
case CMD_CANCEL:
    s_recording = false;
    led_event_t evt = LED_SET_IDLE;
    xQueueSend(s_led_queue, &evt, 0);
    break;
```

### 3.4 效果

- 长按 > 2s → ESP32 本地丢弃录音 → LED 回到 IDLE → 可直接短按开始新录音
- Server 端的 Session 保持不变（无消息到达），等下次 start 时创建新 Session
- Desktop 上位机不受影响（上位机通过日志检测 session 状态）

---

## 4. P0：遥测数据帧（telemetry）

### 4.1 目标

每 5 秒向 Server 发送一条遥测帧，供 Desktop 上位机显示 ESP32 硬件状态（在线/信号强度/固件版本/运行时长）。

### 4.2 协议新增

**消息方向**：ESP32 → Server

```json
{
  "type": "telemetry",
  "uptime_s": 3600,
  "wifi_rssi": -42,
  "fw_version": "v1.0"
}
```

| 字段 | 类型 | 说明 |
|------|------|------|
| `uptime_s` | int | 设备运行秒数（FreeRTOS tick 换算） |
| `wifi_rssi` | int | Wi-Fi 信号强度 (dBm)，`esp_wifi_get_rssi()` 获取 |
| `fw_version` | string | 固件版本号，编译时常量 |

### 4.3 所需改动

**文件**：`ws_client.c` + `app_config.h`

#### 4.3.1 新增常量（app_config.h）

```c
#define FW_VERSION      "v1.0"
#define TELEMETRY_MS    5000    // 遥测发送间隔 (ms)
```

#### 4.3.2 遥测发送逻辑（ws_client.c）

在 `ws_client_task()` 主循环中：

1. 新增 `TickType_t last_telemetry = 0;` 局部变量追踪上次发送时间
2. 每次循环检查：`(xTaskGetTickCount() - last_telemetry) * portTICK_PERIOD_MS >= TELEMETRY_MS`
3. 满足条件时：
   - `esp_wifi_get_rssi()` 获取 WiFi RSSI
   - 组装 JSON：`{"type":"telemetry","uptime_s":...,"wifi_rssi":...,"fw_version":"v1.0"}`
   - `esp_websocket_client_send_text()` 发送
   - 更新 `last_telemetry`

#### 4.3.3 uptime 计算

```c
int uptime_s = (int)(xTaskGetTickCount() * portTICK_PERIOD_MS / 1000);
```

不需要额外 FreeRTOS 软件定时器——直接复用 ws_client_task 已有的阻塞/非阻塞等待结构。

### 4.4 注意事项

- 仅在 WebSocket 已连接（`s_ws_connected == true`）时发送
- 发送失败不重试，跳过下一次间隔重发即可
- 发送动作不阻塞音频帧推送（send 操作放在音频帧推送之后）
- telemetry 帧不强制要求 Server 响应——Server 可选处理，Desktop 解析日志使用

---

## 5. P1：固件版本号（fw_version）

### 5.1 建议

在 `app_config.h` 中添加 `FW_VERSION "v1.0"` 常量，供 telemetry 帧引用。后续固件升级时只需修改此处。

```c
#define FW_VERSION  "v1.0"
```

> 如果使用 ESP-IDF 项目版本号（`PROJECT_VER` from `version.txt` 或 `idf_build_get_property`），也可从构建系统中提取，但编译时常量最简单。

---

## 6. Server 端配套

ESP32 新增的 telemetry 消息在 Server 端无需额外代码处理——当前 Server 的 `handle_text()` 遇到未知 type 仅记录日志，不会报错。Desktop 上位机通过解析 Server stdout 日志获取 `telemetry` 消息内容。

后续（v2）可在 Server 的 `/health` 端点中缓存最近一次 telemetry 数据，供上位机直接查询（无需解析日志）。

---

## 7. 不改的（MVP 范围外，v2 方案）

| 功能 | 说明 | 为什么不做 |
|------|------|-----------|
| 电池电量采集 | ESP32 ADC 读取电池电压分压，纳入 telemetry | 当前 board_pins.h 无 ADC 电池引脚定义，需硬件确认 |
| 按键映射接收 | ESP32 从 Server 接收 button_map 配置并调整按键行为 | 按键映射由 Server 端 config.yaml 管理，ESP32 始终发送相同消息，MVP 暂不需要 |
| OTA 固件升级 | 通过 WebSocket 推送固件更新包 | 需额外 HTTPS 下载 + esp_ota API，工作量较大 |
| LED 颜色/亮度配置 | 从上位机远程调整 LED 行为 | MVP LED 模式固定，优先级低 |

---

## 8. 改动文件清单

| 文件 | 改动 | 说明 |
|------|------|------|
| `firmware/main/app_config.h` | 新增 2 个常量 | `FW_VERSION` + `TELEMETRY_MS` |
| `firmware/main/ws_client.c` | 修改 ~20 行 | 长按→cancel + telemetry 发送逻辑 |
| `firmware/main/button.c` | 修改 1 行 | `BTN_EVT_LONG` 映射 `CMD_CANCEL` |

**总计**：3 个文件，约 25 行改动，无新增文件，无新增依赖。
