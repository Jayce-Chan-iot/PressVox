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
