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
      const data = await invoke<{ status: string; engine?: string; uptime_seconds?: number }>("get_health");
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
