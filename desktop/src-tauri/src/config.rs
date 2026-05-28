use serde::{Deserialize, Serialize};
use std::path::PathBuf;

fn config_path() -> PathBuf {
    let mut p = std::env::current_dir().unwrap_or_else(|_| PathBuf::from("."));
    p.push("server");
    p.push("config.yaml");
    p
}

#[derive(Debug, Serialize, Deserialize, Clone, Default)]
pub struct VoxaConfig {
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

pub fn read_config() -> Result<VoxaConfig, String> {
    let path = config_path();
    if !path.exists() {
        return Ok(VoxaConfig {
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

pub fn write_config(cfg: &VoxaConfig) -> Result<(), String> {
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
