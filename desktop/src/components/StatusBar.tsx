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
