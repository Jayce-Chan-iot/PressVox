import { useState, useEffect, useCallback } from "react";
import { invoke } from "@tauri-apps/api/core";

export interface ButtonMapConfig {
  short_press: string;
  double_press: string;
  long_press: string;
  custom_hotkey: string;
}

export interface VoxaConfig {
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

const defaultConfig: VoxaConfig = {
  ccswitch_db: "",
  dashboard: { daily_token_limit: 1000000, window_poll_sec: 1, db_poll_sec: 2 },
  server: { port: 8765, whisper_engine: "auto", silence_threshold: 300 },
  button_map: { short_press: "toggle_recording", double_press: "agent_enter", long_press: "cancel", custom_hotkey: "" },
  desktop: { start_server_on_launch: true, minimize_to_tray_on_close: true, launch_on_system_startup: false, theme: "system" },
};

export function useConfig() {
  const [config, setConfig] = useState<VoxaConfig>(defaultConfig);
  const [loading, setLoading] = useState(true);

  useEffect(() => {
    invoke<VoxaConfig>("get_config")
      .then(setConfig)
      .catch(() => setConfig(defaultConfig))
      .finally(() => setLoading(false));
  }, []);

  const save = useCallback(async (cfg: VoxaConfig) => {
    await invoke("save_config", { cfg });
    setConfig(cfg);
  }, []);

  return { config, setConfig, save, loading };
}
