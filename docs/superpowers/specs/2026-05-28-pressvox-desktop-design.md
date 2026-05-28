# PressVox Desktop 上位机管理工具设计

版本：1.0 | 日期：2026-05-28 | 状态：已确认

---

## 1. 项目目标

为  PressVox AI 语音小键盘构建跨平台桌面管理工具（Tauri 上位机），提供按键自定义配置、Token 用量可视化、Server 生命周期管理、ESP32 遥测监控和实时日志查看。系统托盘常驻做轻量监控，展开后是完整管理窗口做深度配置。

## 2. 架构决策

### 2.1 Tauri 作为父进程管理 Server

```
┌──────────────────────────────────────────────────────────────────┐
│                   PressVox Desktop (Tauri)                           │
│                                                                  │
│  ┌─────────────────────────┐  ┌──────────────────────────────┐  │
│  │      Rust Backend        │  │      Web Frontend (React)     │  │
│  │                          │  │                              │  │
│  │  · 进程管理 (spawn/kill)  │◀─│  · 仪表盘（Token / 状态）     │  │
│  │  · SQLite 只读           │  │  · 按键映射配置面板           │  │
│  │  · config.yaml 读写       │  │  · 服务端日志查看器           │  │
│  │  · WebSocket 客户端       │  │  · 系统托盘菜单              │  │
│  │  · 系统托盘              │  │  · ESP32 遥测面板             │  │
│  └───────────┬─────────────┘  └──────────────────────────────┘  │
│              │                                                   │
└──────────────┼───────────────────────────────────────────────────┘
               │ 子进程 spawn
      ┌────────┴────────┐
      ▼                 ▼
┌───────────┐    ┌──────────────┐
│ Python    │    │  ccsswitch   │
│  PressVox     │    │  SQLite DB   │
│ Server    │    │  (只读)      │
│ (子进程)   │    └──────────────┘
└───────────┘
```

- Tauri 进程 spawn Python Server 子进程（`python3 -m server.main`）
- 通过 stdout/stderr 捕获日志
- 轮询 `/health` 检测 Server 存活，异常退出时自动重启（最多 3 次）
- 上位机关闭 → SIGTERM → 5s 后 SIGKILL
- 上位机最小化到托盘时 Server 继续运行

### 2.2 与方案 2（独立运行）的对比

| 维度 | 方案 1（父子进程，选定） | 方案 2（独立 + HTTP 桥接） |
|------|:--:|:--:|
| 用户体验 | 一键启动，零认知负担 | 需两步启动 |
| 部署复杂度 | 单 .app/.exe | 两个独立组件 |
| Server 升级 | 需重新打包 | git pull 即可 |
| 日志获取 | stdout/stderr 天然可控 | 需额外日志通道 |
| 生命周期绑定 | 关 GUI = 关 Server | 各自独立 |

选定方案 1，未来面向非技术用户发版时可考虑方案 2 作为高级选项。

## 3. 技术栈

| 层 | 技术 | 用途 |
|----|------|------|
| 桌面框架 | Tauri 2.x | 跨平台窗口 + 系统托盘 + 进程管理 |
| 前端 | React + TypeScript | UI 渲染 |
| UI 组件库 | shadcn/ui (Radix) | 组件（Dropdown、Switch、Dialog 等） |
| 样式 | Tailwind CSS | 主题（Light/Dark/System） |
| 前端图表 | Recharts | Token 用量趋势图 |
| Rust 后端 | tauri::api::process | subprocess spawn/kill |
| Rust DB | rusqlite | ccsswitch SQLite 只读访问 |
| Rust 配置 | serde_yaml | config.yaml 序列化/反序列化 |
| Rust IPC | Tauri invoke/event | Rust ↔ React 双向通信 |
| 打包 | Tauri bundler | .dmg / .msi + 内置 Python 运行时 |
| 设计 Skill | Anthropic frontend-design + UI UX Pro Max + Impeccable | UI 审美方向 + 后期打磨 |

## 4. 系统托盘

```
┌─────────────────────────┐
│  🔊  PressVox Running         │  ← 状态指示
│  ─────────────────────   │
│  📊 Dashboard            │  ← 打开主窗口
│  ⏸️  Stop Server          │  ← 停止 Server
│  ▶️  Start Server         │  ← 启动 Server
│  ─────────────────────   │
│  ⚙️  Preferences...       │  ← 打开设置面板
│  ❌ Quit PressVox            │  ← 完全退出（同时停止 Server）
└─────────────────────────┘
```

托盘图标颜色语义：

| 颜色 | 含义 |
|------|------|
| 绿色 | Server 正常运行 |
| 黄色 | 正在转写中 |
| 灰色 | Server 已停止 |
| 红色 | Server 异常/崩溃 |

## 5. 主窗口布局

```
┌──────────────────────────────────────────────────────────┐
│  ●  ●  ●   PressVox Desktop                          ─  □  × │
├────────────┬─────────────────────────────────────────────┤
│            │                                             │
│  📊 仪表盘  │    [右侧内容区，按左侧导航切换]                  │
│            │                                             │
│  🎛️  按键   │                                             │
│            │                                             │
│  📜 日志    │                                             │
│            │                                             │
│  ⚙️ 设置    │                                             │
│            │                                             │
├────────────┴─────────────────────────────────────────────┤
│  Server v1.0  ·  ESP32 v1.0  ·  macOS 15.0    状态栏     │
└──────────────────────────────────────────────────────────┘
```

- 窗口尺寸：680×460（可缩放，最小 520×380）
- 左侧导航栏 56px 宽，图标 + 标签
- 底部状态栏显示版本信息和运行状态
- 默认打开仪表盘页

## 6. 功能面板

### 6.1 仪表盘

```
┌─────────────────────────────────┐
│                                 │
│   Server:  ● Running   Engine: mlx │
│   会话: a1b2c3   Uptime: 2h 15m      │
│                                 │
│   ┌──────────┐ ┌──────────────┐│
│   │ Session  │ │  Daily Usage ││
│   │  125K    │ │ 450K / 1M    ││
│   │ tokens   │ │   █████░░ 45% ││
│   └──────────┘ └──────────────┘│
│                                 │
│   ┌─── ESP32 Status ──────────┐│
│   │  ● Online  🔋 85%  📶 -42 ││
│   │  FW: v1.0   IP: 192.168.1 ││
│   └───────────────────────────┘│
│                                 │
└─────────────────────────────────┘
```

**数据来源**：

| 指标 | 来源 | 频率 |
|------|------|------|
| Server 状态 | `/health` HTTP GET | 2s 轮询 |
| Engine 类型 | `/health` 响应 | 2s 轮询 |
| Session ID | Server stdout 解析 | 实时 |
| Uptime | Rust 后端计时 | 1s 更新 |
| Token 用量 | ccsswitch SQLite (rusqlite 只读) | 2s 轮询 |
| ESP32 在线 | Server stdout 解析（session connect/disconnect 事件） | 实时 |
| ESP32 电量/Wi-Fi/FW 版本 | —（依赖 ESP32 固件新增遥测帧，v2 实现） | — |

### 6.2 按键配置

```
┌──────────────────────────────────────────────────────────┐
│  🎛️  Button Configuration                                     │
│                                                               │
│  ┌──────────────────────────────────────────────────────────┐ │
│  │  Short Press                             ⚡ 最常用操作     │  │
│  │  ┌──────────────────────────────┐                        │  │
│  │  │  🔄 Toggle Recording      ▾ │                        │  │
│  │  └──────────────────────────────┘                        │  │
│  └──────────────────────────────────────────────────────────┘ │
│                                                               │
│  ┌──────────────────────────────────────────────────────────┐ │
│  │  Double Press                            📨 Agent 发送    │  │
│  │  ┌──────────────────────────────┐                        │  │
│  │  │  🤖 Agent + Enter          ▾ │                        │  │
│  │  └──────────────────────────────┘                        │  │
│  └──────────────────────────────────────────────────────────┘ │
│                                                               │
│  ┌──────────────────────────────────────────────────────────┐ │
│  │  Long Press (>2s)                        🚫 取消 & 丢弃   │  │
│  │  ┌──────────────────────────────┐                        │  │
│  │  │  ❌ Cancel Recording       ▾ │                        │  │
│  │  └──────────────────────────────┘                        │  │
│  └──────────────────────────────────────────────────────────┘ │
│                                                               │
│  ┌───────── Preview ───────────────────────────────────────┐  │
│  │  短按 → 切换录音  |  双击 → Agent发送  |  长按 → 取消      │  │
│  └──────────────────────────────────────────────────────────┘  │
│                                                               │
│                                         [ Reset to Default ]   │
└──────────────────────────────────────────────────────────┘
```

**可选动作列表**（Dropdown）：

| 动作值 | 标签 | 说明 |
|--------|------|------|
| `toggle_recording` | Toggle Recording | 未录→开始，录中→停止（默认短按） |
| `start_only` | Start Only | 仅开始录音 |
| `stop_only` | Stop Only | 仅停止录音，文字留输入框 |
| `agent_enter` | Agent + Enter | 转写后按 Enter 发送（默认双击） |
| `cancel` | Cancel Recording | 丢弃录音 + 重置状态（默认长按） |
| `custom_hotkey` | Custom Hotkey... | 自定义快捷键组合 |
| `none` | Do Nothing | 禁用此按法 |

MVP 阶段按键映射配置写入 `config.yaml`，变更后下次录音生效。Profile 系统和宏编排留作 v2 升级。

### 6.3 日志查看器

```
┌──────────────────────────────────────────────────────────┐
│  📜 Server Logs                              [ ⏸️ Pause ]    │
│                                                               │
│  [ All ▾ ] [________________🔍 Filter ] [ 📋 Copy ] [ 🗑️ Clear ]│
│                                                               │
│  16:32:01  INFO    PressVox server ready, engine=mlx               │
│  16:32:05  INFO   Session a1b2c3d4 started (streaming)        │
│  16:32:08  INFO   Typewrote 12 chars                          │
│  ...                                                           │
│                                                               │
│  ─────────────────────────────────────────────────────────    │
│  Auto-scroll: ON  ·  Buffer: 1,247 lines  ·  Filter: none      │
└──────────────────────────────────────────────────────────┘
```

- 日志来源：Server 子进程 stdout/stderr 实时管道捕获
- 级别筛选：All / INFO / WARN / ERROR + 关键字过滤
- 暂停冻结滚动，恢复自动跳底
- 缓冲上限 10,000 行，超出裁剪旧数据

### 6.4 设置面板

```
┌──────────────────────────────────────────────────────────┐
│  ⚙️  Settings                                                 │
│                                                               │
│  ── Daily Quota ──────────────────────────────────────────   │
│  Daily Token Limit  [  1,000,000  ]  (0 = unlimited)         │
│                                                               │
│  ── Server ───────────────────────────────────────────────   │
│  Port               [  8765      ]                            │
│  Whisper Engine     [ Auto ▾   ]  (mlx / faster / api)       │
│  Silence Threshold  [  300       ]                            │
│                                                               │
│  ── Startup ──────────────────────────────────────────────   │
│  [✓] Start server on app launch                               │
│  [✓] Minimize to tray on close                                │
│  [ ] Launch on system startup                                 │
│                                                               │
│  ── Appearance ────────────────────────────────────────────   │
│  Theme              [ System ▾ ]  (Light / Dark / System)     │
│                                                               │
│  ── Data ─────────────────────────────────────────────────   │
│  ccsswitch DB Path  [/Users/.../cc-switch.db    📂 Browse ]   │
│  Config File        [~/ PressVox /server/config.yaml      🔗 Open ]  │
│                                                               │
│                                         [ Save ] [ Cancel ]    │
└──────────────────────────────────────────────────────────┘
```

- Save 时写入 `config.yaml`
- 端口变更时弹出提示："Port 变更需重启 Server，是否立即重启？"

## 7. 配置文件格式

### 7.1 更新后的 config.yaml

```yaml
# PressVox Server 配置文件（PressVox Desktop 读写）

# ccsswitch SQLite 数据库路径
ccswitch_db: "/Users/xxx/Library/Application Support/com.ccswitch.app/cc-switch.db"

# 仪表盘
dashboard:
  daily_token_limit: 1000000
  window_poll_sec: 1
  db_poll_sec: 2

# 服务端参数
server:
  port: 8765
  whisper_engine: "auto"           # auto | mlx | faster-whisper | api
  silence_threshold: 300

# 按键映射（PressVox Desktop 写入）
button_map:
  short_press: "toggle_recording"   # toggle_recording | start_only | stop_only | agent_enter | cancel | custom_hotkey | none
  double_press: "agent_enter"
  long_press: "cancel"
  custom_hotkey: ""                 # 仅当 short_press=custom_hotkey 时使用，如 "Cmd+Shift+L"

# 上位机设置（仅 Tauri 端使用，Server 忽略）
desktop:
  start_server_on_launch: true
  minimize_to_tray_on_close: true
  launch_on_system_startup: false
  theme: "system"                   # light | dark | system
```

### 7.2 配置读写权限

| 键 | 写入者 | 读取者 |
|----|--------|--------|
| `ccswitch_db` | PressVox Desktop | PressVox Desktop + PressVox Server (DashboardCollector) |
| `dashboard.*` | PressVox Desktop | PressVox Server (DashboardCollector) |
| `server.*` | PressVox Desktop | PressVox Server (config.py 启动时读取) |
| `button_map.*` | PressVox Desktop | — (未来 ESP32 可通过 WebSocket 读取) |
| `desktop.*` | PressVox Desktop | PressVox Desktop (Server 忽略) |

## 8. 数据流

### 8.1 Server 生命周期管理

```
┌──────────────┐    spawn("python3 -m server.main")    ┌──────────────┐
│              │──────────────────────────────────────▶│              │
│  Rust 后端    │    stdout/stderr 管道读取             │  Python       │
│  (父进程)      │◀─────────────────────────────────────│  PressVox Server  │
│              │    health check (GET /health)         │  (子进程)      │
│              │──────────────────────────────────────▶│              │
│              │◀──── {"status":"ok","engine":"mlx"}   │              │
│              │                                       │              │
│              │    SIGTERM (退出时) / SIGKILL (5s后)    │              │
│              │──────────────────────────────────────▶│              │
└──────────────┘                                       └──────────────┘
```

### 8.2 Token 数据流

```
ccswitch SQLite DB
      │ rusqlite 只读 (2s 轮询)
      ▼
Rust Backend ──IPC──▶ React Frontend (仪表盘更新)
```

### 8.3 ESP32 状态检测

Desktop 通过解析 Server stdout 日志检测 ESP32 连接/断开事件（Session started/disconnected），在仪表盘中显示在线状态。

电量、Wi-Fi 信号强度、固件版本等遥测数据需要 ESP32 固件新增遥测帧支持，Server 扩展协议转发。此项列入 v2 升级范围，MVP 仪表盘中的 ESP32 卡片仅显示在线/离线 + IP（通过 stdout 日志提取）。

### 8.4 配置变更流

```
React Settings Page
      │ 用户点击 Save
      ▼
Rust Backend (serde_yaml 写入 config.yaml)
      │ config.yaml 变更
      ▼
Python Server (DashboardCollector + config.py 读取新值)
      │ 可选: SIGHUP 触发热重载 / 重启
      ▼
PressVox Server 应用新配置
```

## 9. 文件结构

```
PressVox /
├── desktop/                          # PressVox Desktop (Tauri) —— 新增
│   ├── src-tauri/
│   │   ├── Cargo.toml
│   │   └── src/
│   │       ├── main.rs               # Tauri 入口，系统托盘 + 窗口管理
│   │       ├── server_manager.rs     # Server 子进程 spawn/kill/health/重启
│   │       ├── config.rs             # config.yaml 读写 (serde_yaml)
│   │       ├── ccswitch.rs           # SQLite Token 查询 (rusqlite)
│   │       ├── tray.rs               # 系统托盘构建 + 状态更新
│   │       └── websocket.rs          # WebSocket 客户端 (ESP32 遥测)
│   ├── src/                          # React 前端
│   │   ├── App.tsx                   # 路由 + 布局
│   │   ├── pages/
│   │   │   ├── Dashboard.tsx         # 仪表盘
│   │   │   ├── ButtonConfig.tsx      # 按键配置
│   │   │   ├── Logs.tsx              # 日志查看器
│   │   │   └── Settings.tsx          # 设置
│   │   ├── components/               # 共享组件
│   │   │   ├── Sidebar.tsx           # 左侧导航
│   │   │   ├── StatusBar.tsx         # 底部状态栏
│   │   │   └── TokenCard.tsx         # Token 用量卡片
│   │   └── hooks/
│   │       ├── useServerStatus.ts    # Server 状态轮询
│   │       └── useConfig.ts          # 配置读写
│   ├── package.json
│   └── tailwind.config.js
├── server/                           # 已有，代码无需改动
│   ├── server/                       # (部分文件可能需读取新增 config 字段)
│   └── config.yaml                   # 格式扩展（兼容旧版）
└── docs/
    └── superpowers/
        └── specs/
            └── 2026-05-28-pressvox-desktop-design.md  # 本文档
```

## 10. Server 端配套改动

上位机需要 Server 做以下小改（约 15 行），全部向后兼容：

### 10.1 从 config.yaml 读取 Server 参数

当前 `server/config.py` 使用模块级常量（`WS_PORT = 8765`）。需新增 YAML 读取：
- 若 `config.yaml` 存在且含 `server.*` 键 → 优先使用
- 若不存在 → fallback 到现有常量默认值
- 端口变更 → 重启生效（上位机提示用户）

### 10.2 /health 端点扩展

```json
{"status": "ok", "engine": "mlx", "uptime_seconds": 3600}
```

新增 `uptime_seconds` 字段供上位机关闭自身计时器，展示更精确的 Server 运行时长。

### 10.3 无需改动

- `main.py`：Streaming 逻辑、WebSocket handler 不变
- `dashboard.py`：DashboardCollector 逻辑不变，config.yaml 字段纯新增
- 协议：WebSocket 消息格式不变，协议 v1.3 不动

## 11.  风险

| 风险 | 严重度 | 缓解 |
|------|--------|------|
| Python 运行时内置打包导致 .app 体积过大 | 中 | 提供"使用系统 Python"和"内置 Python"两种安装选项；MVP 先用系统 Python |
| Windows/macOS 进程管理差异（SIGTERM vs TerminateProcess） | 中 | Tauri `Command` API 已封装跨平台差异，`kill()` 带超时 fallback |
| Server stdout 日志解析不稳定 | 低 | 只做被动展示，不做结构化解析；异常行显示原始文本 |
| ccsswitch SQLite schema 变化 | 低 | rusqlite 查询失败返回 0，Try/Except 兜底 |
| 上位机开发的 Server 接口与现有 Server 不兼容 | 低 | Server 已暴露 `/health` + WebSocket，config.yaml 已被 dashboard.py 支持 |

## 12. 不做的（MVP 范围外，v2 升级参考）

- 按键 Profile 系统（多场景模式，前台应用自动切换）
- 宏编排（拖拽动作链：转写 → typewrite → Enter → 自定义前缀）
- 转写历史（保存历史录音和转写文本，搜索回放）
- 自定义快捷键录制（按一下键盘自动识别组合键）
- Audio 可视化（波形/频谱实时显示）
- Token 用量趋势图（Recharts 折线图，按小时/天/周聚合）
- 云端配置同步（跨设备 Profile 同步）
- 插件市场（第三方动作插件，类似 Stream Deck Marketplace）
- 固件 OTA 升级（通过 WebSocket 推送固件更新）
- 多 ESP32 设备管理
