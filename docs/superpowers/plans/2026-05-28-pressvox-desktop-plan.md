# PressVox Desktop Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build a Tauri 2.x desktop app (React + TypeScript frontend, Rust backend) that manages PressVox Server lifecycle, visualizes Token usage, configures ESP32 button mapping, and displays real-time server logs — with system tray integration.

**Architecture:** Tauri 2.x app with 5 Rust modules (main, server_manager, config, ccswitch, tray) and 4 React pages (Dashboard, ButtonConfig, Logs, Settings) connected via Tauri invoke commands. The Rust backend spawns Python Server as a child process, reads ccsswitch SQLite for Token data, and reads/writes config.yaml for settings + button mapping.

**Tech Stack:** Tauri 2.x, React 18 + TypeScript, shadcn/ui (Radix), Tailwind CSS 3, Recharts, Rust (rusqlite, serde_yaml, reqwest), pnpm

---

### Task 1: Tauri 2.x Project Scaffold

**Files:**
- Create: `desktop/` (entire Tauri project via `pnpm create tauri-app`)

- [ ] **Step 1: Scaffold Tauri project**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox 
pnpm create tauri-app@latest desktop --template react-ts --manager pnpm
```

Choose: React + TypeScript template, pnpm package manager.

- [ ] **Step 2: Verify scaffold**

```bash
cd desktop && pnpm install && pnpm tauri dev
```

Expected: Empty Tauri window opens, then close it (Ctrl+C).

- [ ] **Step 3: Verify Cargo builds**

```bash
cd desktop/src-tauri && cargo check
```

Expected: `Finished dev [unoptimized + debuginfo]` with no errors.

- [ ] **Step 4: Commit**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox 
git add desktop/
git commit -m "feat: scaffold Tauri 2.x + React + TypeScript project"
```

---

### Task 2: Frontend Dependencies

**Files:**
- Create: `desktop/tailwind.config.js`
- Modify: `desktop/src/index.css`, `desktop/package.json`, `desktop/tsconfig.json`

- [ ] **Step 1: Install Tailwind CSS, shadcn/ui init, Recharts**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop
pnpm add tailwindcss @tailwindcss/vite recharts
pnpm add @radix-ui/react-slot @radix-ui/react-dropdown-menu @radix-ui/react-select @radix-ui/react-switch @radix-ui/react-dialog @radix-ui/react-tooltip class-variance-authority clsx tailwind-merge lucide-react
```

- [ ] **Step 2: Configure Tailwind via Vite plugin**

Edit `desktop/vite.config.ts`:

```typescript
import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";
import tailwindcss from "@tailwindcss/vite";

const host = process.env.TAURI_DEV_HOST;

export default defineConfig(async () => ({
  plugins: [react(), tailwindcss()],
  clearScreen: false,
  server: {
    port: 1420,
    strictPort: true,
    host: host || false,
    hmr: host ? { protocol: "ws", host, port: 1421 } : undefined,
    watch: { ignored: ["**/src-tauri/**"] },
  },
}));
```

- [ ] **Step 3: Add Tailwind directives**

Write `desktop/src/index.css`:

```css
@import "tailwindcss";

:root {
  --background: 0 0% 100%;
  --foreground: 240 10% 3.9%;
  --muted: 240 4.8% 95.9%;
  --muted-foreground: 240 3.8% 46.1%;
  --border: 240 5.9% 90%;
  --accent: 240 4.8% 95.9%;
  --radius: 0.5rem;
}

.dark {
  --background: 240 10% 3.9%;
  --foreground: 0 0% 98%;
  --muted: 240 3.7% 15.9%;
  --muted-foreground: 240 5% 64.9%;
  --border: 240 3.7% 15.9%;
  --accent: 240 3.7% 15.9%;
}

body {
  background-color: hsl(var(--background));
  color: hsl(var(--foreground));
  font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
}
```

- [ ] **Step 4: Create utility function**

Write `desktop/src/lib/utils.ts`:

```typescript
import { type ClassValue, clsx } from "clsx";
import { twMerge } from "tailwind-merge";

export function cn(...inputs: ClassValue[]) {
  return twMerge(clsx(inputs));
}
```

- [ ] **Step 5: Verify build**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop && pnpm build
```

Expected: No errors.

- [ ] **Step 6: Commit**

```bash
git add desktop/package.json desktop/pnpm-lock.yaml desktop/vite.config.ts desktop/src/index.css desktop/src/lib/ desktop/tailwind.config.js desktop/tsconfig.json
git commit -m "feat: add Tailwind CSS, shadcn/ui deps, and utility lib"
```

---

### Task 3: Rust — Server Manager Module

**Files:**
- Create: `desktop/src-tauri/src/server_manager.rs`

This module manages the Python PressVox Server child process: spawn, health-check, log capture, graceful shutdown.

- [ ] **Step 1: Add Cargo dependencies**

Edit `desktop/src-tauri/Cargo.toml`, add under `[dependencies]`:

```toml
reqwest = { version = "0.12", features = ["json"] }
tokio = { version = "1", features = ["process", "sync", "time"] }
```

- [ ] **Step 2: Write server_manager.rs**

Write `desktop/src-tauri/src/server_manager.rs`:

```rust
use std::process::Stdio;
use std::sync::Arc;
use tokio::process::{Child, Command};
use tokio::sync::Mutex;

pub struct ServerManager {
    child: Arc<Mutex<Option<Child>>>,
    restart_count: Arc<Mutex<u32>>,
}

impl ServerManager {
    pub fn new() -> Self {
        Self {
            child: Arc::new(Mutex::new(None)),
            restart_count: Arc::new(Mutex::new(0)),
        }
    }

    pub async fn start(&self) -> Result<(), String> {
        let mut guard = self.child.lock().await;
        if guard.is_some() {
            return Err("Server already running".into());
        }
        let child = Command::new("python3")
            .arg("-m")
            .arg("server.main")
            .current_dir(
                std::env::current_dir()
                    .unwrap_or_else(|_| std::path::PathBuf::from(".")),
            )
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .kill_on_drop(true)
            .spawn()
            .map_err(|e| format!("Failed to spawn server: {}", e))?;
        *guard = Some(child);
        *self.restart_count.lock().await = 0;
        Ok(())
    }

    pub async fn stop(&self) -> Result<(), String> {
        let mut guard = self.child.lock().await;
        if let Some(mut child) = guard.take() {
            child
                .kill()
                .await
                .map_err(|e| format!("Failed to stop server: {}", e))?;
        }
        Ok(())
    }

    pub async fn health_check(&self) -> Result<serde_json::Value, String> {
        let port = crate::config::read_server_port().unwrap_or(8765);
        let url = format!("http://127.0.0.1:{}/health", port);
        let resp = reqwest::get(&url)
            .await
            .map_err(|e| format!("Health check failed: {}", e))?;
        let json: serde_json::Value = resp
            .json()
            .await
            .map_err(|e| format!("Invalid health response: {}", e))?;
        Ok(json)
    }

    pub async fn is_running(&self) -> bool {
        let guard = self.child.lock().await;
        guard.is_some()
    }
}
```

- [ ] **Step 3: Verify Cargo build**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop/src-tauri && cargo check
```

Expected: No errors (may warn about unused code — ignore for now).

- [ ] **Step 4: Commit**

```bash
git add desktop/src-tauri/Cargo.toml desktop/src-tauri/src/server_manager.rs
git commit -m "feat: add ServerManager — spawn, health-check, stop Python Server"
```

---

### Task 4: Rust — Config Module

**Files:**
- Create: `desktop/src-tauri/src/config.rs`

Reads and writes `server/config.yaml`. Exposes typed config structs.

- [ ] **Step 1: Add serde dependencies**

Edit `desktop/src-tauri/Cargo.toml`, add under `[dependencies]`:

```toml
serde = { version = "1", features = ["derive"] }
serde_yaml = "0.9"
serde_json = "1"
```

- [ ] **Step 2: Write config.rs**

Write `desktop/src-tauri/src/config.rs`:

```rust
use serde::{Deserialize, Serialize};
use std::path::PathBuf;

fn config_path() -> PathBuf {
    let mut p = std::env::current_dir().unwrap_or_else(|_| PathBuf::from("."));
    p.push("server");
    p.push("config.yaml");
    p
}

#[derive(Debug, Serialize, Deserialize, Clone)]
pub struct  PressVox Config {
    #[serde(default)]
    pub ccswitch_db: String,
    #[serde(default)]
    pub dashboard: DashboardConfig,
    #[serde(default)]
    pub server: ServerConfig,
    #[serde(default)]
    pub button_map: ButtonMapConfig,
    #[serde(default)]
    pub desktop: DesktopConfig,
}

#[derive(Debug, Serialize, Deserialize, Clone, Default)]
pub struct DashboardConfig {
    #[serde(default = "default_daily_limit")]
    pub daily_token_limit: u64,
    #[serde(default = "default_window_poll")]
    pub window_poll_sec: f64,
    #[serde(default = "default_db_poll")]
    pub db_poll_sec: f64,
}

#[derive(Debug, Serialize, Deserialize, Clone)]
pub struct ServerConfig {
    #[serde(default = "default_port")]
    pub port: u16,
    #[serde(default = "default_whisper_engine")]
    pub whisper_engine: String,
    #[serde(default = "default_silence_threshold")]
    pub silence_threshold: u32,
}

#[derive(Debug, Serialize, Deserialize, Clone)]
pub struct ButtonMapConfig {
    #[serde(default = "default_short")]
    pub short_press: String,
    #[serde(default = "default_double")]
    pub double_press: String,
    #[serde(default = "default_long")]
    pub long_press: String,
    #[serde(default)]
    pub custom_hotkey: String,
}

#[derive(Debug, Serialize, Deserialize, Clone, Default)]
pub struct DesktopConfig {
    #[serde(default = "default_true")]
    pub start_server_on_launch: bool,
    #[serde(default = "default_true")]
    pub minimize_to_tray_on_close: bool,
    #[serde(default)]
    pub launch_on_system_startup: bool,
    #[serde(default = "default_theme")]
    pub theme: String,
}

// --- defaults ---
fn default_daily_limit() -> u64 { 1_000_000 }
fn default_window_poll() -> f64 { 1.0 }
fn default_db_poll() -> f64 { 2.0 }
fn default_port() -> u16 { 8765 }
fn default_whisper_engine() -> String { "auto".into() }
fn default_silence_threshold() -> u32 { 300 }
fn default_short() -> String { "toggle_recording".into() }
fn default_double() -> String { "agent_enter".into() }
fn default_long() -> String { "cancel".into() }
fn default_true() -> bool { true }
fn default_theme() -> String { "system".into() }

impl Default for ServerConfig {
    fn default() -> Self {
        Self {
            port: default_port(),
            whisper_engine: default_whisper_engine(),
            silence_threshold: default_silence_threshold(),
        }
    }
}

impl Default for ButtonMapConfig {
    fn default() -> Self {
        Self {
            short_press: default_short(),
            double_press: default_double(),
            long_press: default_long(),
            custom_hotkey: String::new(),
        }
    }
}

pub fn read_config() -> Result< PressVox Config, String> {
    let path = config_path();
    if !path.exists() {
        return Ok( PressVox Config {
            ccswitch_db: String::new(),
            dashboard: DashboardConfig::default(),
            server: ServerConfig::default(),
            button_map: ButtonMapConfig::default(),
            desktop: DesktopConfig::default(),
        });
    }
    let content =
        std::fs::read_to_string(&path).map_err(|e| format!("Read config: {}", e))?;
    serde_yaml::from_str(&content).map_err(|e| format!("Parse config: {}", e))
}

pub fn write_config(cfg: & PressVox Config) -> Result<(), String> {
    let path = config_path();
    if let Some(parent) = path.parent() {
        std::fs::create_dir_all(parent).ok();
    }
    let yaml = serde_yaml::to_string(cfg).map_err(|e| format!("Serialize config: {}", e))?;
    std::fs::write(&path, yaml).map_err(|e| format!("Write config: {}", e))
}

pub fn read_server_port() -> Option<u16> {
    read_config().ok().map(|c| c.server.port)
}
```

- [ ] **Step 3: Verify Cargo build**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop/src-tauri && cargo check
```

Expected: No errors.

- [ ] **Step 4: Commit**

```bash
git add desktop/src-tauri/Cargo.toml desktop/src-tauri/src/config.rs
git commit -m "feat: add Config module — typed config.yaml read/write"
```

---

### Task 5: Rust — ccsswitch SQLite Module

**Files:**
- Create: `desktop/src-tauri/src/ccswitch.rs`

Reads Token usage from ccsswitch's SQLite database (session total, daily total).

- [ ] **Step 1: Add rusqlite dependency**

Edit `desktop/src-tauri/Cargo.toml`, add under `[dependencies]`:

```toml
rusqlite = { version = "0.31", features = ["bundled"] }
```

- [ ] **Step 2: Write ccswitch.rs**

Write `desktop/src-tauri/src/ccswitch.rs`:

```rust
use rusqlite::Connection;

pub struct TokenUsage {
    pub session_total: u64,
    pub daily_total: u64,
}

pub fn read_token_usage(db_path: &str) -> TokenUsage {
    if db_path.is_empty() {
        return TokenUsage { session_total: 0, daily_total: 0 };
    }
    let conn = match Connection::open(db_path) {
        Ok(c) => c,
        Err(_) => return TokenUsage { session_total: 0, daily_total: 0 },
    };
    let session_total = conn
        .query_row(
            "SELECT COALESCE(SUM(input_tokens + output_tokens), 0)
             FROM usage_records
             WHERE session_id = (
                 SELECT id FROM sessions ORDER BY last_active_at DESC LIMIT 1
             )",
            [],
            |row| row.get::<_, u64>(0),
        )
        .unwrap_or(0);

    let daily_total = conn
        .query_row(
            "SELECT COALESCE(SUM(input_tokens + output_tokens), 0)
             FROM usage_records
             WHERE date(timestamp/1000, 'unixepoch') = date('now')",
            [],
            |row| row.get::<_, u64>(0),
        )
        .unwrap_or(0);

    TokenUsage { session_total, daily_total }
}
```

- [ ] **Step 3: Verify Cargo build**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop/src-tauri && cargo check
```

Expected: No errors.

- [ ] **Step 4: Commit**

```bash
git add desktop/src-tauri/Cargo.toml desktop/src-tauri/src/ccswitch.rs
git commit -m "feat: add ccswitch module — read Token usage from SQLite"
```

---

### Task 6: Rust — System Tray

**Files:**
- Create: `desktop/src-tauri/src/tray.rs`

System tray icon with context menu (Dashboard, Start/Stop Server, Preferences, Quit).

- [ ] **Step 1: Write tray.rs**

Write `desktop/src-tauri/src/tray.rs`:

```rust
use tauri::{
    menu::{MenuBuilder, MenuItemBuilder},
    tray::{MouseButton, MouseButtonState, TrayIconBuilder, TrayIconEvent},
    AppHandle, Manager, Runtime,
};

pub fn build_tray<R: Runtime>(app: &AppHandle<R>) -> tauri::Result<()> {
    let dashboard = MenuItemBuilder::with_id("dashboard", "Dashboard").build(app)?;
    let stop_server = MenuItemBuilder::with_id("stop_server", "Stop Server").build(app)?;
    let start_server = MenuItemBuilder::with_id("start_server", "Start Server").build(app)?;
    let separator = tauri::menu::PredefinedMenuItem::separator(app)?;
    let preferences = MenuItemBuilder::with_id("preferences", "Preferences...").build(app)?;
    let quit = MenuItemBuilder::with_id("quit", "Quit PressVox ").build(app)?;

    let menu = MenuBuilder::new(app)
        .item(&dashboard)
        .separator()
        .item(&stop_server)
        .item(&start_server)
        .separator()
        .item(&preferences)
        .item(&quit)
        .build()?;

    let _tray = TrayIconBuilder::with_id("pressvox-tray")
        .menu(&menu)
        .tooltip("PressVox Desktop")
        .on_menu_event(move |app, event| match event.id().as_ref() {
            "dashboard" => {
                if let Some(window) = app.get_webview_window("main") {
                    let _ = window.show();
                    let _ = window.set_focus();
                }
            }
            "stop_server" => {
                let _ = app.emit("server-stop", ());
            }
            "start_server" => {
                let _ = app.emit("server-start", ());
            }
            "preferences" => {
                if let Some(window) = app.get_webview_window("main") {
                    let _ = window.show();
                    let _ = window.set_focus();
                    let _ = window.emit("navigate", "settings");
                }
            }
            "quit" => {
                let _ = app.emit("server-stop", ());
                std::process::exit(0);
            }
            _ => {}
        })
        .on_tray_icon_event(|tray, event| {
            if let TrayIconEvent::Click {
                button: MouseButton::Left,
                button_state: MouseButtonState::Up,
                ..
            } = event
            {
                let app = tray.app_handle();
                if let Some(window) = app.get_webview_window("main") {
                    let _ = window.show();
                    let _ = window.set_focus();
                }
            }
        })
        .build(app)?;

    Ok(())
}
```

- [ ] **Step 2: Verify Cargo build**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop/src-tauri && cargo check
```

Expected: No errors.

- [ ] **Step 3: Commit**

```bash
git add desktop/src-tauri/src/tray.rs
git commit -m "feat: add system tray with Dashboard/Start/Stop/Preferences/Quit"
```

---

### Task 7: Rust — main.rs Wiring

**Files:**
- Modify: `desktop/src-tauri/src/main.rs`
- Modify: `desktop/src-tauri/Cargo.toml` (add `tauri-plugin-shell` if needed)
- Create: `desktop/src-tauri/src/lib.rs`

Wire up all Rust modules, register Tauri commands, start Server on launch.

- [ ] **Step 1: Write lib.rs**

Write `desktop/src-tauri/src/lib.rs`:

```rust
mod ccswitch;
mod config;
mod server_manager;
mod tray;

use server_manager::ServerManager;
use std::sync::Arc;
use tauri::Manager;
use tokio::sync::Mutex;

pub struct AppState {
    pub server: ServerManager,
}

#[tauri::command]
async fn get_health(state: tauri::State<'_, Arc<AppState>>) -> Result<serde_json::Value, String> {
    state.server.health_check().await
}

#[tauri::command]
async fn start_server(state: tauri::State<'_, Arc<AppState>>) -> Result<(), String> {
    state.server.start().await
}

#[tauri::command]
async fn stop_server(state: tauri::State<'_, Arc<AppState>>) -> Result<(), String> {
    state.server.stop().await
}

#[tauri::command]
async fn is_server_running(state: tauri::State<'_, Arc<AppState>>) -> Result<bool, String> {
    Ok(state.server.is_running().await)
}

#[tauri::command]
fn get_config() -> Result<config:: PressVox Config, String> {
    config::read_config()
}

#[tauri::command]
fn save_config(cfg: config:: PressVox Config) -> Result<(), String> {
    config::write_config(&cfg)
}

#[tauri::command]
fn get_token_usage(db_path: String) -> ccswitch::TokenUsage {
    ccswitch::read_token_usage(&db_path)
}

#[cfg_attr(mobile, tauri::mobile_entry_point)]
pub fn run() {
    let state = Arc::new(AppState {
        server: ServerManager::new(),
    });

    tauri::Builder::default()
        .plugin(tauri_plugin_shell::init())
        .manage(state.clone())
        .invoke_handler(tauri::generate_handler![
            get_health,
            start_server,
            stop_server,
            is_server_running,
            get_config,
            save_config,
            get_token_usage,
        ])
        .setup(move |app| {
            tray::build_tray(&app.handle())?;
            let state_clone = state.clone();
            let handle = app.handle().clone();
            tauri::async_runtime::spawn(async move {
                let config = config::read_config().unwrap_or_default();
                if config.desktop.start_server_on_launch {
                    let _ = state_clone.server.start().await;
                    let _ = handle.emit("server-status-change", "running");
                }
            });
            Ok(())
        })
        .run(tauri::generate_context!())
        .expect("error while running tauri application");
}
```

- [ ] **Step 2: Rewrite main.rs**

Write `desktop/src-tauri/src/main.rs`:

```rust
#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

fn main() {
    pressvox_desktop::run();
}
```

- [ ] **Step 3: Add tauri-plugin-shell to Cargo.toml**

Edit `desktop/src-tauri/Cargo.toml`, add:

```toml
tauri-plugin-shell = "2"
```

And add a `[lib]` section and rename the package:

```toml
[package]
name = "pressvox-desktop"
# ... keep existing fields ...

[lib]
name = "pressvox_desktop"
crate-type = ["staticlib", "cdylib", "rlib"]
```

- [ ] **Step 4: Verify Cargo build**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop/src-tauri && cargo check
```

Expected: No errors.

- [ ] **Step 5: Commit**

```bash
git add desktop/src-tauri/src/main.rs desktop/src-tauri/src/lib.rs desktop/src-tauri/Cargo.toml
git commit -m "feat: wire up Rust backend — Tauri commands, tray, auto-start Server"
```

---

### Task 8: React — Layout Shell

**Files:**
- Modify: `desktop/src/App.tsx`
- Create: `desktop/src/components/Sidebar.tsx`
- Create: `desktop/src/components/StatusBar.tsx`
- Create: `desktop/src/App.css` (remove if exists)

Replace the scaffold App with sidebar + content area layout.

- [ ] **Step 1: Write Sidebar.tsx**

Write `desktop/src/components/Sidebar.tsx`:

```tsx
import { LayoutDashboard, Gamepad2, ScrollText, Settings } from "lucide-react";
import { cn } from "../lib/utils";

type Page = "dashboard" | "buttons" | "logs" | "settings";

interface SidebarProps {
  active: Page;
  onNavigate: (page: Page) => void;
}

const items: { id: Page; icon: typeof LayoutDashboard; label: string }[] = [
  { id: "dashboard", icon: LayoutDashboard, label: "Dashboard" },
  { id: "buttons", icon: Gamepad2, label: "Buttons" },
  { id: "logs", icon: ScrollText, label: "Logs" },
  { id: "settings", icon: Settings, label: "Settings" },
];

export default function Sidebar({ active, onNavigate }: SidebarProps) {
  return (
    <nav className="w-14 flex flex-col items-center py-3 gap-1 border-r border-border bg-muted/30">
      {items.map(({ id, icon: Icon, label }) => (
        <button
          key={id}
          onClick={() => onNavigate(id)}
          className={cn(
            "w-10 h-10 rounded-lg flex items-center justify-center transition-colors tooltip",
            active === id
              ? "bg-accent text-foreground"
              : "text-muted-foreground hover:text-foreground hover:bg-accent/50"
          )}
          title={label}
        >
          <Icon size={20} />
        </button>
      ))}
    </nav>
  );
}
```

- [ ] **Step 2: Write StatusBar.tsx**

Write `desktop/src/components/StatusBar.tsx`:

```tsx
interface StatusBarProps {
  serverRunning: boolean;
  esp32Online: boolean;
}

export default function StatusBar({ serverRunning, esp32Online }: StatusBarProps) {
  return (
    <footer className="h-7 px-3 flex items-center gap-4 text-xs text-muted-foreground border-t border-border bg-muted/30 select-none">
      <span className="flex items-center gap-1.5">
        <span className={`w-2 h-2 rounded-full ${serverRunning ? "bg-green-500" : "bg-gray-400"}`} />
        Server {serverRunning ? "v1.0" : "stopped"}
      </span>
      <span>·</span>
      <span className="flex items-center gap-1.5">
        <span className={`w-2 h-2 rounded-full ${esp32Online ? "bg-green-500" : "bg-gray-400"}`} />
        ESP32 {esp32Online ? "online" : "offline"}
      </span>
      <span className="ml-auto">{navigator.platform}</span>
    </footer>
  );
}
```

- [ ] **Step 3: Rewrite App.tsx**

Write `desktop/src/App.tsx`:

```tsx
import { useState } from "react";
import Sidebar from "./components/Sidebar";
import StatusBar from "./components/StatusBar";
import Dashboard from "./pages/Dashboard";
import ButtonConfig from "./pages/ButtonConfig";
import Logs from "./pages/Logs";
import Settings from "./pages/Settings";

type Page = "dashboard" | "buttons" | "logs" | "settings";

export default function App() {
  const [page, setPage] = useState<Page>("dashboard");
  const [serverRunning, setServerRunning] = useState(false);
  const [esp32Online, setEsp32Online] = useState(false);

  return (
    <div className="h-screen flex flex-col bg-background text-foreground">
      <div className="flex flex-1 min-h-0">
        <Sidebar active={page} onNavigate={setPage} />
        <main className="flex-1 min-w-0 overflow-auto p-4">
          {page === "dashboard" && <Dashboard serverRunning={serverRunning} setServerRunning={setServerRunning} />}
          {page === "buttons" && <ButtonConfig />}
          {page === "logs" && <Logs />}
          {page === "settings" && <Settings />}
        </main>
      </div>
      <StatusBar serverRunning={serverRunning} esp32Online={esp32Online} />
    </div>
  );
}
```

- [ ] **Step 4: Verify build**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop && pnpm build
```

Expected: No TypeScript errors. (pages may not exist yet — create empty placeholder files)

- [ ] **Step 5: Commit**

```bash
git add desktop/src/App.tsx desktop/src/components/
git commit -m "feat: add layout shell — Sidebar, StatusBar, page routing"
```

---

### Task 9: React — useServerStatus Hook

**Files:**
- Create: `desktop/src/hooks/useServerStatus.ts`

Polls `/health` via Tauri invoke every 2 seconds, tracks server running state.

- [ ] **Step 1: Write useServerStatus.ts**

Write `desktop/src/hooks/useServerStatus.ts`:

```ts
import { useState, useEffect, useCallback } from "react";
import { invoke } from "@tauri-apps/api/core";

interface ServerStatus {
  running: boolean;
  engine: string;
  uptime: number;
}

export function useServerStatus() {
  const [status, setStatus] = useState<ServerStatus>({
    running: false,
    engine: "",
    uptime: 0,
  });

  const check = useCallback(async () => {
    try {
      const data = await invoke<any>("get_health");
      setStatus({
        running: data.status === "ok",
        engine: data.engine || "",
        uptime: data.uptime_seconds || 0,
      });
    } catch {
      setStatus((prev) => ({ ...prev, running: false }));
    }
  }, []);

  useEffect(() => {
    check();
    const interval = setInterval(check, 2000);
    return () => clearInterval(interval);
  }, [check]);

  return status;
}
```

- [ ] **Step 2: Verify build**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop && pnpm build
```

Expected: No errors.

- [ ] **Step 3: Commit**

```bash
git add desktop/src/hooks/useServerStatus.ts
git commit -m "feat: add useServerStatus hook — 2s /health polling via Tauri invoke"
```

---

### Task 10: React — useConfig Hook

**Files:**
- Create: `desktop/src/hooks/useConfig.ts`

Reads/writes config via Tauri invoke. Types for config shape.

- [ ] **Step 1: Write useConfig.ts**

Write `desktop/src/hooks/useConfig.ts`:

```ts
import { useState, useEffect, useCallback } from "react";
import { invoke } from "@tauri-apps/api/core";

export interface ButtonMapConfig {
  short_press: string;
  double_press: string;
  long_press: string;
  custom_hotkey: string;
}

export interface  PressVox Config {
  ccswitch_db: string;
  dashboard: {
    daily_token_limit: number;
    window_poll_sec: number;
    db_poll_sec: number;
  };
  server: {
    port: number;
    whisper_engine: string;
    silence_threshold: number;
  };
  button_map: ButtonMapConfig;
  desktop: {
    start_server_on_launch: boolean;
    minimize_to_tray_on_close: boolean;
    launch_on_system_startup: boolean;
    theme: string;
  };
}

const defaultConfig:  PressVox Config = {
  ccswitch_db: "",
  dashboard: { daily_token_limit: 1000000, window_poll_sec: 1, db_poll_sec: 2 },
  server: { port: 8765, whisper_engine: "auto", silence_threshold: 300 },
  button_map: { short_press: "toggle_recording", double_press: "agent_enter", long_press: "cancel", custom_hotkey: "" },
  desktop: { start_server_on_launch: true, minimize_to_tray_on_close: true, launch_on_system_startup: false, theme: "system" },
};

export function useConfig() {
  const [config, setConfig] = useState< PressVox Config>(defaultConfig);
  const [loading, setLoading] = useState(true);

  useEffect(() => {
    invoke< PressVox Config>("get_config")
      .then(setConfig)
      .catch(() => setConfig(defaultConfig))
      .finally(() => setLoading(false));
  }, []);

  const save = useCallback(async (cfg:  PressVox Config) => {
    await invoke("save_config", { cfg });
    setConfig(cfg);
  }, []);

  return { config, setConfig, save, loading };
}
```

- [ ] **Step 2: Verify build**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop && pnpm build
```

Expected: No errors.

- [ ] **Step 3: Commit**

```bash
git add desktop/src/hooks/useConfig.ts
git commit -m "feat: add useConfig hook — typed config read/write via Tauri invoke"
```

---

### Task 11: Frontend — Dashboard Page

**Files:**
- Create: `desktop/src/pages/Dashboard.tsx`
- Create: `desktop/src/components/TokenCard.tsx`

Server status indicators, Token usage cards, ESP32 status placeholder.

- [ ] **Step 1: Write TokenCard.tsx**

Write `desktop/src/components/TokenCard.tsx`:

```tsx
function formatTokens(n: number): string {
  if (n >= 1_000_000) return `${(n / 1_000_000).toFixed(1)}M`;
  if (n >= 1_000) return `${Math.round(n / 1_000)}K`;
  return String(n);
}

interface TokenCardProps {
  title: string;
  tokens: number;
  subtitle?: string;
  progress?: number; // 0-100
}

export default function TokenCard({ title, tokens, subtitle, progress }: TokenCardProps) {
  return (
    <div className="flex-1 rounded-xl border border-border bg-muted/20 p-4">
      <p className="text-xs text-muted-foreground uppercase tracking-wide">{title}</p>
      <p className="text-2xl font-bold mt-1">{formatTokens(tokens)}</p>
      <p className="text-xs text-muted-foreground mt-0.5">tokens</p>
      {progress !== undefined && (
        <div className="mt-3 h-1.5 rounded-full bg-muted">
          <div
            className={`h-full rounded-full transition-all ${
              progress > 90 ? "bg-red-500" : progress > 70 ? "bg-orange-500" : "bg-green-500"
            }`}
            style={{ width: `${Math.min(progress, 100)}%` }}
          />
        </div>
      )}
      {subtitle && <p className="text-xs text-muted-foreground mt-1.5">{subtitle}</p>}
    </div>
  );
}
```

- [ ] **Step 2: Write Dashboard.tsx**

Write `desktop/src/pages/Dashboard.tsx`:

```tsx
import { useEffect, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { useServerStatus } from "../hooks/useServerStatus";
import { useConfig } from "../hooks/useConfig";
import TokenCard from "../components/TokenCard";
import { Server, Cpu, Wifi, Battery } from "lucide-react";

interface Props {
  serverRunning: boolean;
  setServerRunning: (v: boolean) => void;
}

export default function Dashboard({ serverRunning, setServerRunning }: Props) {
  const status = useServerStatus();
  const { config } = useConfig();
  const [tokenUsage, setTokenUsage] = useState({ session: 0, daily: 0 });

  useEffect(() => {
    setServerRunning(status.running);
  }, [status.running, setServerRunning]);

  useEffect(() => {
    const interval = setInterval(async () => {
      if (config.ccswitch_db) {
        try {
          const data = await invoke<{ session_total: number; daily_total: number }>(
            "get_token_usage",
            { dbPath: config.ccswitch_db }
          );
          setTokenUsage({ session: data.session_total, daily: data.daily_total });
        } catch { /* ccsswitch not available */ }
      }
    }, 2000);
    return () => clearInterval(interval);
  }, [config.ccswitch_db]);

  const dailyLimit = config.dashboard.daily_token_limit;
  const dailyPct = dailyLimit > 0 ? (tokenUsage.daily / dailyLimit) * 100 : 0;

  const uptimeMin = Math.floor(status.uptime / 60);
  const uptimeStr = uptimeMin >= 60
    ? `${Math.floor(uptimeMin / 60)}h ${uptimeMin % 60}m`
    : `${uptimeMin}m`;

  return (
    <div className="space-y-4">
      <h2 className="text-lg font-semibold">Dashboard</h2>

      <div className="flex items-center gap-3 p-3 rounded-xl border border-border bg-muted/20">
        <Server size={18} className={status.running ? "text-green-500" : "text-gray-400"} />
        <div>
          <p className="text-sm font-medium">
            Server:{" "}
            <span className={status.running ? "text-green-500" : "text-gray-400"}>
              {status.running ? "Running" : "Stopped"}
            </span>
          </p>
          <p className="text-xs text-muted-foreground">
            Engine: {status.engine || "—"} · Uptime: {status.running ? uptimeStr : "—"}
          </p>
        </div>
      </div>

      <div className="flex gap-3">
        <TokenCard title="Session" tokens={tokenUsage.session} />
        <TokenCard
          title="Daily Usage"
          tokens={tokenUsage.daily}
          subtitle={dailyLimit > 0 ? `${formatDaily(tokenUsage.daily)} / ${formatDaily(dailyLimit)}` : undefined}
          progress={dailyPct}
        />
      </div>

      <div className="flex items-center gap-3 p-3 rounded-xl border border-border bg-muted/20">
        <Wifi size={18} className="text-gray-400" />
        <div>
          <p className="text-sm font-medium text-muted-foreground">ESP32 Status</p>
          <p className="text-xs text-muted-foreground">Telemetry available in v2</p>
        </div>
      </div>
    </div>
  );
}

function formatDaily(n: number): string {
  if (n >= 1_000_000) return `${(n / 1_000_000).toFixed(1)}M`;
  if (n >= 1_000) return `${Math.round(n / 1_000)}K`;
  return String(n);
}
```

- [ ] **Step 3: Verify build**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop && pnpm build
```

Expected: No errors.

- [ ] **Step 4: Commit**

```bash
git add desktop/src/pages/Dashboard.tsx desktop/src/components/TokenCard.tsx
git commit -m "feat: add Dashboard page — server status, token cards, ESP32 placeholder"
```

---

### Task 12: Frontend — ButtonConfig Page

**Files:**
- Create: `desktop/src/pages/ButtonConfig.tsx`

Three dropdowns for button press mapping, preview bar, save + reset.

- [ ] **Step 1: Write ButtonConfig.tsx**

Write `desktop/src/pages/ButtonConfig.tsx`:

```tsx
import { useState, useEffect } from "react";
import { useConfig,  PressVox Config } from "../hooks/useConfig";
import { cn } from "../lib/utils";
import { Zap, Send, Ban } from "lucide-react";

const ACTIONS: { value: string; label: string }[] = [
  { value: "toggle_recording", label: "Toggle Recording" },
  { value: "start_only", label: "Start Only" },
  { value: "stop_only", label: "Stop Only (no Enter)" },
  { value: "agent_enter", label: "Agent + Enter" },
  { value: "cancel", label: "Cancel Recording" },
  { value: "custom_hotkey", label: "Custom Hotkey..." },
  { value: "none", label: "Do Nothing" },
];

const LABELS: Record<string, string> = Object.fromEntries(ACTIONS.map((a) => [a.value, a.label]));

interface PressRowProps {
  press: "short_press" | "double_press" | "long_press";
  icon: typeof Zap;
  tag: string;
  value: string;
  onChange: (v: string) => void;
}

function PressRow({ press, icon: Icon, tag, value, onChange }: PressRowProps) {
  return (
    <div className="rounded-xl border border-border bg-muted/20 p-4">
      <div className="flex items-center gap-2 mb-2">
        <Icon size={16} className="text-muted-foreground" />
        <span className="text-sm font-medium capitalize">{press.replace("_", " ")}</span>
        <span className="text-xs px-1.5 py-0.5 rounded bg-accent text-muted-foreground">{tag}</span>
      </div>
      <select
        value={value}
        onChange={(e) => onChange(e.target.value)}
        className="w-full rounded-lg border border-border bg-background px-3 py-2 text-sm focus:outline-none focus:ring-2 focus:ring-accent"
      >
        {ACTIONS.map((a) => (
          <option key={a.value} value={a.value}>{a.label}</option>
        ))}
      </select>
    </div>
  );
}

export default function ButtonConfig() {
  const { config, save } = useConfig();
  const [local, setLocal] = useState(config.button_map);
  const [saved, setSaved] = useState(false);

  useEffect(() => {
    setLocal(config.button_map);
  }, [config.button_map]);

  const handleSave = async () => {
    const updated:  PressVox Config = { ...config, button_map: local };
    await save(updated);
    setSaved(true);
    setTimeout(() => setSaved(false), 2000);
  };

  const handleReset = async () => {
    const defaults = { short_press: "toggle_recording", double_press: "agent_enter", long_press: "cancel", custom_hotkey: "" };
    setLocal(defaults);
    await save({ ...config, button_map: defaults });
  };

  return (
    <div className="space-y-4">
      <h2 className="text-lg font-semibold">Button Configuration</h2>

      <PressRow
        press="short_press"
        icon={Zap}
        tag="Most Used"
        value={local.short_press}
        onChange={(v) => setLocal({ ...local, short_press: v })}
      />
      <PressRow
        press="double_press"
        icon={Send}
        tag="Agent Send"
        value={local.double_press}
        onChange={(v) => setLocal({ ...local, double_press: v })}
      />
      <PressRow
        press="long_press"
        icon={Ban}
        tag="Cancel & Discard"
        value={local.long_press}
        onChange={(v) => setLocal({ ...local, long_press: v })}
      />

      <div className="rounded-xl border border-border bg-muted/30 p-3 text-sm text-muted-foreground">
        Press → {LABELS[local.short_press] || local.short_press}
        {" | "}
        Double → {LABELS[local.double_press] || local.double_press}
        {" | "}
        Long → {LABELS[local.long_press] || local.long_press}
      </div>

      <div className="flex gap-2">
        <button
          onClick={handleSave}
          className={cn(
            "px-4 py-2 rounded-lg text-sm font-medium transition-colors",
            saved ? "bg-green-500 text-white" : "bg-foreground text-background hover:opacity-90"
          )}
        >
          {saved ? "Saved!" : "Save"}
        </button>
        <button
          onClick={handleReset}
          className="px-4 py-2 rounded-lg text-sm border border-border hover:bg-accent transition-colors"
        >
          Reset to Default
        </button>
      </div>
    </div>
  );
}
```

- [ ] **Step 2: Verify build**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop && pnpm build
```

Expected: No errors.

- [ ] **Step 3: Commit**

```bash
git add desktop/src/pages/ButtonConfig.tsx
git commit -m "feat: add ButtonConfig page — dropdown mapping, preview, save/reset"
```

---

### Task 13: Frontend — Logs Page

**Files:**
- Create: `desktop/src/pages/Logs.tsx`

Filterable log viewer. For MVP, the logs come from a simple Rust command that returns captured stderr/stdout lines, or from a frontend buffer populated by Tauri events.

- [ ] **Step 1: Write Logs.tsx**

```tsx
import { useState, useRef, useEffect, useCallback } from "react";
import { cn } from "../lib/utils";
import { Pause, Copy, Trash2 } from "lucide-react";

interface LogEntry {
  ts: string;
  level: "INFO" | "WARN" | "ERROR";
  text: string;
}

const MOCK_LOGS: LogEntry[] = [
  { ts: "16:32:01", level: "INFO", text: " PressVox server ready, engine=mlx" },
  { ts: "16:32:05", level: "INFO", text: "Session a1b2c3d4 started (streaming)" },
  { ts: "16:32:08", level: "INFO", text: "Typewrote 12 chars" },
  { ts: "16:32:12", level: "WARN", text: "Binary frame too short: 2 bytes" },
];

export default function Logs() {
  const [logs] = useState<LogEntry[]>(MOCK_LOGS);
  const [filter, setFilter] = useState<"ALL" | "INFO" | "WARN" | "ERROR">("ALL");
  const [paused, setPaused] = useState(false);
  const [search, setSearch] = useState("");
  const bottomRef = useRef<HTMLDivElement>(null);

  const filtered = logs.filter((l) => {
    if (filter !== "ALL" && l.level !== filter) return false;
    if (search && !l.text.toLowerCase().includes(search.toLowerCase())) return false;
    return true;
  });

  useEffect(() => {
    if (!paused) bottomRef.current?.scrollIntoView({ behavior: "smooth" });
  }, [filtered, paused]);

  const levelColor = (level: LogEntry["level"]) =>
    level === "ERROR" ? "text-red-500" : level === "WARN" ? "text-yellow-500" : "text-blue-400";

  return (
    <div className="space-y-3 h-full flex flex-col min-h-0">
      <div className="flex items-center justify-between">
        <h2 className="text-lg font-semibold">Server Logs</h2>
        <button
          onClick={() => setPaused(!paused)}
          className={cn("px-3 py-1 rounded text-xs", paused ? "bg-yellow-500/20 text-yellow-500" : "bg-muted")}
        >
          {paused ? "Paused" : "Live"}
        </button>
      </div>

      <div className="flex gap-2">
        {(["ALL", "INFO", "WARN", "ERROR"] as const).map((l) => (
          <button
            key={l}
            onClick={() => setFilter(l)}
            className={cn("px-2 py-1 rounded text-xs", filter === l ? "bg-accent" : "hover:bg-accent/50")}
          >
            {l}
          </button>
        ))}
        <input
          placeholder="Filter..."
          value={search}
          onChange={(e) => setSearch(e.target.value)}
          className="ml-auto px-2 py-1 rounded border border-border bg-background text-xs w-40"
        />
        <button className="p-1 rounded hover:bg-accent" title="Copy"><Copy size={14} /></button>
        <button className="p-1 rounded hover:bg-accent" title="Clear"><Trash2 size={14} /></button>
      </div>

      <div className="flex-1 min-h-0 overflow-auto rounded-lg border border-border bg-black/90 p-2 font-mono text-xs leading-relaxed">
        {filtered.map((l, i) => (
          <div key={i} className="flex gap-2">
            <span className="text-gray-500 shrink-0">{l.ts}</span>
            <span className={cn("shrink-0 w-10", levelColor(l.level))}>{l.level}</span>
            <span className="text-gray-300">{l.text}</span>
          </div>
        ))}
        <div ref={bottomRef} />
      </div>
    </div>
  );
}
```

- [ ] **Step 2: Verify build**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop && pnpm build
```

Expected: No errors.

- [ ] **Step 3: Commit**

```bash
git add desktop/src/pages/Logs.tsx
git commit -m "feat: add Logs page — filterable log viewer with pause/copy/clear"
```

---

### Task 14: Frontend — Settings Page

**Files:**
- Create: `desktop/src/pages/Settings.tsx`

Daily quota, Server config, Startup toggles, Appearance, Data paths.

- [ ] **Step 1: Write Settings.tsx**

Write `desktop/src/pages/Settings.tsx`:

```tsx
import { useState, useEffect } from "react";
import { useConfig,  PressVox Config } from "../hooks/useConfig";
import { cn } from "../lib/utils";

export default function Settings() {
  const { config, save } = useConfig();
  const [local, setLocal] = useState< PressVox Config>(config);
  const [saved, setSaved] = useState(false);
  const [portChanged, setPortChanged] = useState(false);

  useEffect(() => { setLocal(config); }, [config]);

  const update = <K extends keyof  PressVox Config>(section: K, key: string, value: unknown) => {
    setLocal((prev) => ({
      ...prev,
      [section]: { ...(prev[section] as Record<string, unknown>), [key]: value },
    }));
  };

  const handleSave = async () => {
    await save(local);
    setSaved(true);
    if (portChanged) {
      alert("Port changed. Restart server for the new port to take effect.");
      setPortChanged(false);
    }
    setTimeout(() => setSaved(false), 2000);
  };

  if (!config) return null;

  return (
    <div className="space-y-6">
      <h2 className="text-lg font-semibold">Settings</h2>

      <Section title="Daily Quota">
        <Field label="Daily Token Limit">
          <input
            type="number"
            value={local.dashboard.daily_token_limit}
            onChange={(e) => update("dashboard", "daily_token_limit", Number(e.target.value))}
            className="input"
          />
          <span className="text-xs text-muted-foreground">0 = unlimited</span>
        </Field>
      </Section>

      <Section title="Server">
        <Field label="Port">
          <input
            type="number"
            value={local.server.port}
            onChange={(e) => {
              update("server", "port", Number(e.target.value));
              setPortChanged(true);
            }}
            className="input"
          />
        </Field>
        <Field label="Whisper Engine">
          <select
            value={local.server.whisper_engine}
            onChange={(e) => update("server", "whisper_engine", e.target.value)}
            className="input"
          >
            <option value="auto">Auto</option>
            <option value="mlx">mlx-whisper</option>
            <option value="faster-whisper">faster-whisper</option>
            <option value="api">OpenAI API</option>
          </select>
        </Field>
        <Field label="Silence Threshold">
          <input
            type="number"
            value={local.server.silence_threshold}
            onChange={(e) => update("server", "silence_threshold", Number(e.target.value))}
            className="input"
          />
        </Field>
      </Section>

      <Section title="Startup">
        <Toggle label="Start server on app launch" checked={local.desktop.start_server_on_launch} onChange={(v) => update("desktop", "start_server_on_launch", v)} />
        <Toggle label="Minimize to tray on close" checked={local.desktop.minimize_to_tray_on_close} onChange={(v) => update("desktop", "minimize_to_tray_on_close", v)} />
        <Toggle label="Launch on system startup" checked={local.desktop.launch_on_system_startup} onChange={(v) => update("desktop", "launch_on_system_startup", v)} />
      </Section>

      <Section title="Appearance">
        <Field label="Theme">
          <select
            value={local.desktop.theme}
            onChange={(e) => update("desktop", "theme", e.target.value)}
            className="input"
          >
            <option value="system">System</option>
            <option value="light">Light</option>
            <option value="dark">Dark</option>
          </select>
        </Field>
      </Section>

      <div className="flex gap-2">
        <button onClick={handleSave} className={cn("px-4 py-2 rounded-lg text-sm font-medium", saved ? "bg-green-500 text-white" : "bg-foreground text-background")}>
          {saved ? "Saved!" : "Save"}
        </button>
      </div>
    </div>
  );
}

function Section({ title, children }: { title: string; children: React.ReactNode }) {
  return (
    <div className="space-y-3">
      <h3 className="text-xs font-semibold uppercase tracking-wider text-muted-foreground">{title}</h3>
      <div className="space-y-2">{children}</div>
    </div>
  );
}

function Field({ label, children }: { label: string; children: React.ReactNode }) {
  return (
    <div className="flex items-center gap-3">
      <label className="w-36 text-sm text-muted-foreground shrink-0">{label}</label>
      <div className="flex items-center gap-2">{children}</div>
    </div>
  );
}

function Toggle({ label, checked, onChange }: { label: string; checked: boolean; onChange: (v: boolean) => void }) {
  return (
    <div className="flex items-center gap-3">
      <label className="w-36 text-sm text-muted-foreground shrink-0">{label}</label>
      <button
        onClick={() => onChange(!checked)}
        className={cn("w-9 h-5 rounded-full transition-colors relative", checked ? "bg-green-500" : "bg-gray-600")}
      >
        <span className={cn("absolute top-0.5 w-4 h-4 rounded-full bg-white transition-all", checked ? "left-4" : "left-0.5")} />
      </button>
    </div>
  );
}
```

Define `.input` CSS class. Add to `desktop/src/index.css`:

```css
.input {
  @apply rounded-lg border border-border bg-background px-3 py-1.5 text-sm
         focus:outline-none focus:ring-2 focus:ring-accent w-32;
}
```

- [ ] **Step 2: Verify build**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop && pnpm build
```

Expected: No errors.

- [ ] **Step 3: Commit**

```bash
git add desktop/src/pages/Settings.tsx desktop/src/index.css
git commit -m "feat: add Settings page — quota, server, startup, theme config"
```

---

### Task 15: Frontend — Create Empty Placeholder Pages

**Files:**
- Create: `desktop/src/pages/ButtonConfig.tsx` (if not already created)
- Create: `desktop/src/pages/Logs.tsx` (if not already created)
- Create: `desktop/src/pages/Settings.tsx` (if not already created)

All pages are already created in Tasks 11-14. This task is a no-op checkpoint.

- [ ] **Step 1: Verify full TypeScript build**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop && pnpm build
```

Expected: Full build succeeds, no TypeScript errors.

- [ ] **Step 2: Verify Cargo build**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop/src-tauri && cargo check
```

Expected: No errors.

- [ ] **Step 3: Commit any remaining changes**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox 
git add desktop/
git status
```

---

### Task 16: Tauri — Configure Window & Permissions

**Files:**
- Modify: `desktop/src-tauri/tauri.conf.json`
- Modify: `desktop/src-tauri/capabilities/default.json`

Set window size, title, and required permissions.

- [ ] **Step 1: Update tauri.conf.json window config**

Edit `desktop/src-tauri/tauri.conf.json`, update the `windows` array:

```json
{
  "windows": [
    {
      "label": "main",
      "title": "PressVox Desktop",
      "width": 680,
      "height": 460,
      "minWidth": 520,
      "minHeight": 380,
      "resizable": true,
      "decorations": true,
      "center": true
    }
  ]
}
```

- [ ] **Step 2: Update capabilities**

Edit `desktop/src-tauri/capabilities/default.json`, ensure these permissions exist:

```json
{
  "identifier": "default",
  "description": "Capability for the main window",
  "windows": ["main"],
  "permissions": [
    "core:default",
    "shell:allow-open"
  ]
}
```

- [ ] **Step 3: Full build check**

```bash
cd /Users/chenyanyan/Claudecode-project/ PressVox /desktop && pnpm tauri build
```

Expected: Build output in `desktop/src-tauri/target/release/bundle/` (may fail if Python not bundled — the binary `pressvox-desktop` should exist in `target/release/`)

- [ ] **Step 4: Commit**

```bash
git add desktop/src-tauri/tauri.conf.json desktop/src-tauri/capabilities/
git commit -m "feat: configure Tauri window (680x460, min 520x380) and permissions"
```

---

### Task 17: Documentation & Final Integration

**Files:**
- Modify: `README.md` ( PressVox project)
- Modify: `CLAUDE.md` ( PressVox project)
- No server code changes needed (already done)

- [ ] **Step 1: Update CLAUDE.md project structure**

Add `desktop/` to the project tree in CLAUDE.md, add pointer to desktop design spec.

- [ ] **Step 2: Update README.md**

Add a "Desktop App" section: how to run, build, key screenshots/description.

- [ ] **Step 3: Final commit**

```bash
git add README.md CLAUDE.md
git commit -m "docs: add PressVox Desktop to project documentation"
```
