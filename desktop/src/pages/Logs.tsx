import { useState, useRef, useEffect } from "react";
import { cn } from "../lib/utils";
import { Copy, Trash2 } from "lucide-react";

interface LogEntry {
  ts: string;
  level: "INFO" | "WARN" | "ERROR";
  text: string;
}

const MOCK_LOGS: LogEntry[] = [
  { ts: "16:32:01", level: "INFO", text: "PressVox server ready, engine=mlx" },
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
