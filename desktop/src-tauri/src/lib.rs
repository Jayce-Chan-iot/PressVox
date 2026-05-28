mod ccswitch;
mod config;
mod server_manager;
mod tray;

use server_manager::ServerManager;
use std::sync::Arc;
use tauri::Emitter;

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
fn get_config() -> Result<config::VoxaConfig, String> {
    config::read_config()
}

#[tauri::command]
fn save_config(cfg: config::VoxaConfig) -> Result<(), String> {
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
