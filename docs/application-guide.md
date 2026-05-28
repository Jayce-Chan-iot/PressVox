# PressVox Server 应用指南

如何在 macOS / Windows 上安装、配置、运行 PressVox PC 端服务。

## 环境要求

| 项目 | 最低版本 |
|------|----------|
| Python | 3.9+ |
| pip | 23.0+ |
| 操作系统 | macOS 14+ (Apple Silicon) 或 Windows 10+ |

macOS 需要授予终端 **辅助功能权限**（pyautogui 模拟键盘输入），路径：系统设置 → 隐私与安全性 → 辅助功能。

## 安装

```bash
# 1. 进入项目
cd PressVox

# 2. 安装通用依赖
pip3 install -r server/requirements.txt

# 3. 按平台安装 Whisper 引擎（二选一）

# macOS（Apple Silicon，推荐）
pip3 install 'mlx-whisper[mlx]'

# Windows（NVIDIA GPU，推荐）
pip3 install faster-whisper
```

## Whisper 引擎选择

服务端启动时自动探测引擎，优先级如下：

| 优先级 | 引擎 | 适用平台 | 模型 |
|--------|------|----------|------|
| 1 | mlx-whisper | macOS (Apple Silicon) | `mlx-community/distil-large-v3` |
| 2 | faster-whisper | Windows (CUDA) / 跨平台 | `large-v3` (CTranslate2, float16) |
| 3 | OpenAI API | 跨平台（兜底） | `whisper-1` |

**兜底方案**：如果本地引擎都不可用，设置 `OPENAI_API_KEY` 环境变量即可使用 OpenAI Whisper API。

```bash
export OPENAI_API_KEY="sk-..."
```

## 启动服务

```bash
python3 -m server.main
```

启动成功后输出：

```
INFO:pressvox:PressVox server ready, engine=mlx
```

服务监听：

| 端点 | 协议 | 地址 |
|------|------|------|
| WebSocket | ws:// | `0.0.0.0:8765/ws` |
| Health Check | HTTP GET | `http://0.0.0.0:8765/health` |

## 验证运行

```bash
# Health check
curl http://localhost:8765/health
# → {"status":"ok","engine":"mlx"}

# WebSocket 手动测试（需要 websocat）
echo '{"type":"start"}' | websocat ws://localhost:8765/ws
# → {"type":"status","state":"recording","session_id":"..."}
```

**没有 websocat？** pip 安装：

```bash
pip3 install websockets
python3 -c "
import asyncio, websockets, json
async def test():
    async with websockets.connect('ws://localhost:8765/ws') as ws:
        await ws.send(json.dumps({'type': 'start'}))
        print(await ws.recv())
asyncio.run(test())
"
# → {"type": "status", "state": "recording", "session_id": "..."}
```

## 配置调优

可调整的常量在 [server/config.py](../server/config.py)：

| 常量 | 默认值 | 说明 |
|------|--------|------|
| `WS_PORT` | 8765 | WebSocket 监听端口 |
| `SILENCE_THRESHOLD` | 300 | RMS 静音阈值，值越大判定越宽容（环境噪音大时可调高） |
| `MIN_SILENCE_FRAMES` | 25 | 连续静音帧数 (25 × 20ms = 500ms)，越大语句切分越慢 |
| `STREAMING_POLL_MS` | 100 | 流式轮询间隔，越小响应越快但 CPU 开销越大 |
| `TYPEWRITE_INTERVAL` | 0.01 | 逐字输入间隔 (秒) |
| `TRANSCRIBE_TIMEOUT` | 60 | 单次转写超时 (秒) |
| `AGENT_TIMEOUT` | 120 | Agent CLI 调用超时 (秒) |

## 运行测试

```bash
python3 -m pytest server/tests/ -v
```

当前 52 个测试全部通过。

## 常见问题

### macOS 提示辅助功能权限

pyautogui 需要辅助功能权限才能模拟键盘输入。如果 typewrite 没反应，检查：系统设置 → 隐私与安全性 → 辅助功能 → 确保终端.app 已勾选。

### 启动报 "No Whisper engine available"

安装对应平台的 Whisper 引擎，或设置 `OPENAI_API_KEY` 环境变量使用 API 兜底。

### faster-whisper 安装报错 (Windows)

确保已安装 CUDA 工具链。如果没有 GPU，可以只用 CPU 模式：

```bash
pip3 install faster-whisper
# faster-whisper 会自动使用 CPU 推理，速度较慢但可用
```

### 端口被占用

```bash
# 查看占用端口的进程
lsof -i :8765
# 或修改 config.py 中的 WS_PORT
```

## 与 ESP32 联调

1. PC 端启动服务：`python3 -m server.main`
2. 查看 PC 的局域网 IP：`ifconfig | grep "inet "` (macOS) 或 `ipconfig` (Windows)
3. ESP32 固件配置 WebSocket 地址为 `ws://<PC_IP>:8765/ws`
4. 按 ESP32 的 BTN_START 开始录音，服务端应收到 `{"type":"start"}` 并返回 `{"type":"status","state":"recording",...}`
5. 开始说话，ESP32 持续推送 binary PCM 帧
6. 服务端实时检测语句边界并输出 `partial_result`，文本自动输入到 PC 光标位置

协议详情见 [protocol.md](protocol.md) (v1.4)。系统架构见 [architecture.md](architecture.md)。

---

## ESP32 固件烧录

### 硬件要求

| 项目 | 规格 |
|------|------|
| 芯片 | ESP32-S3 (Moji 小智衍生版) |
| 音频 | ES8311 codec (I2C 0x18) |
| 按键 | GPIO0 (BOOT 按钮，外接上拉) |
| LED | GPIO21 (白色 LED，active high) |
| 显示屏 | GC9A01 240×240 圆屏 (SPI, 可选) |
| Flash | 16 MB |
| PSRAM | 8 MB (Octal) |

### 构建环境

需要 ESP-IDF v5.x + Python 3.9+：

```bash
# 安装 ESP-IDF（macOS）
brew install cmake ninja dfu-util
git clone --depth 1 --branch v5.4 https://github.com/espressif/esp-idf.git ~/esp/esp-idf
cd ~/esp/esp-idf && ./install.sh esp32s3

# 或参考官方指南：https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/get-started/
```

### 配置 Wi-Fi 和服务器地址

编辑 [firmware/main/app_config.h](../firmware/main/app_config.h)：

```c
#define WIFI_SSID           "你的WiFi名"
#define WIFI_PASSWORD       "你的WiFi密码"
#define WS_SERVER_IP        "你电脑的IP地址"   // PC 的局域网 IP
#define WS_SERVER_PORT      8765
```

### 编译与烧录

```bash
cd firmware

# 1. 激活 ESP-IDF 环境
source ~/esp/esp-idf/export.sh

# 2. 设置目标芯片
idf.py set-target esp32s3

# 3. 编译（首次需要下载依赖组件，约 3-5 分钟）
idf.py build

# 4. 烧录 + 串口监控（替换为实际串口）
idf.py -p /dev/cu.usbmodem* flash monitor
# Windows: idf.py -p COM3 flash monitor
```

成功启动后串口输出：

```
I (xxx) pressvox: === PressVox ESP32-S3 Firmware v1.0 ===
I (xxx) led: LED initialized on GPIO 21
I (xxx) wifi: WiFi STA init done, connecting to MyWiFi
I (xxx) wifi: Got IP: 192.168.1.42
I (xxx) es8311: I2S RX initialized: 16000 Hz, 16 bit, 1 ch
I (xxx) es8311: ES8311 codec device opened at I2C 0x18
I (xxx) button: Button initialized on GPIO 0
I (xxx) ws: Waiting for WiFi...
I (xxx) ws: WebSocket connected
I (xxx) lcd: LCD + LVGL ready
I (xxx) lcd_ui: UI widgets created
I (xxx) pressvox: All tasks started. Ready.
```

### 按键操作

| 操作 | 按法 | 功能 |
|------|------|------|
| 开始/停止录音 | 短按 (< 500ms) | 未录音时开始，录音中停止 |
| Agent 发送 | 双击 (< 500ms 间隔) | 停止录音 → 转写 → typewrite + Enter |
| 取消 | 长按 (> 2s) | 本地丢弃录音，不发送消息 |

### LED 状态说明

| LED 模式 | 含义 |
|----------|------|
| 快闪 (3Hz) | Wi-Fi 连接中 |
| 慢闪 (1Hz) | 空闲，等待操作 |
| 常亮 | 录音中 |
| 双闪 | 转写中 |
| 极快闪 ×5 | 出错（自动恢复） |
| 灭 2s 闪 1 次 | WebSocket 断线 |

### LCD 仪表盘（可选）

如果硬件有 GC9A01 圆屏，固件会自动驱动 LVGL 仪表盘显示：

- **顶部**：当前前台窗口名
- **中央**：当前会话 Token 用量
- **弧形进度条**：当日配额消耗百分比（绿→橙→红）
- **底部**：当日用量 / 配额上限

仪表盘数据由 Server 端通过 WebSocket 推送（`window_info` + `token_usage` 消息），无需 ESP32 额外配置。

### 遥测数据

固件每 5 秒自动发送一次遥测帧到 Server：

```json
{"type": "telemetry", "uptime_s": 3600, "wifi_rssi": -42, "fw_version": "v1.0"}
```

供上位机监控 ESP32 运行状态。Server 端遇到未知 type 仅记录日志，无需额外代码。

### 固件版本号

当前版本：**v1.0**（定义于 `app_config.h` 中的 `FW_VERSION` 常量）。后续升级只需修改此处。

### 故障排查

| 问题 | 检查项 |
|------|--------|
| ES8311 初始化失败 | I2C 扫描 `0x18` 是否有设备；检查 SDA/SCL 引脚焊接 |
| WiFi 连不上 | SSID/密码是否正确；2.4GHz only（ESP32 不支持 5GHz） |
| WS 连不上 | PC 防火墙是否放行 8765 端口；PC 和 ESP32 是否在同一网段 |
| 转写没文字 | 麦克风接线正常否；ES8311 增益值 `esp_codec_dev_set_in_gain(30.0)` |
| GPIO0 按键误触发 | 检查外接上拉电阻；启动时不要按按键（BOOT 模式） |
| 编译报 git submodule 错误 | 运行 `cd ~/esp/esp-idf && git submodule update --init --recursive` |
| 分区表太小 | 检查 `partitions.csv`，确保 factory 分区 ≥ 3MB |
