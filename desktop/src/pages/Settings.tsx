import { useState, useEffect } from "react";
import { useConfig, VoxaConfig } from "../hooks/useConfig";
import { cn } from "../lib/utils";

export default function Settings() {
  const { config, save } = useConfig();
  const [local, setLocal] = useState<VoxaConfig>(config);
  const [saved, setSaved] = useState(false);
  const [portChanged, setPortChanged] = useState(false);

  useEffect(() => { setLocal(config); }, [config]);

  const update = <K extends keyof VoxaConfig>(section: K, key: string, value: unknown) => {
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
