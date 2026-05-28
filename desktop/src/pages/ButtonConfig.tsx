import { useState, useEffect } from "react";
import { useConfig, VoxaConfig } from "../hooks/useConfig";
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
    const updated: VoxaConfig = { ...config, button_map: local };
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
