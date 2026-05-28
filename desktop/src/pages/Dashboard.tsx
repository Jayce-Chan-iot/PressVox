import { useEffect, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { useServerStatus } from "../hooks/useServerStatus";
import { useConfig } from "../hooks/useConfig";
import TokenCard from "../components/TokenCard";
import { Server, Wifi } from "lucide-react";

interface Props {
  setServerRunning: (v: boolean) => void;
}

function formatDaily(n: number): string {
  if (n >= 1_000_000) return `${(n / 1_000_000).toFixed(1)}M`;
  if (n >= 1_000) return `${Math.round(n / 1_000)}K`;
  return String(n);
}

export default function Dashboard({ setServerRunning }: Props) {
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
