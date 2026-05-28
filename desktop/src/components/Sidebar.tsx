import { LayoutDashboard, Gamepad2, ScrollText, Settings } from "lucide-react";
import { cn } from "../lib/utils";

type Page = "dashboard" | "buttons" | "logs" | "settings";

interface SidebarProps {
  active: Page;
  onNavigate: (page: Page) => void;
}

const items: { id: Page; icon: typeof LayoutDashboard; label: string }[] = [
  { id: "dashboard", icon: LayoutDashboard, label: "Dashboard" },
  { id: "buttons", icon: Gamepad2, label: "Buttons" },
  { id: "logs", icon: ScrollText, label: "Logs" },
  { id: "settings", icon: Settings, label: "Settings" },
];

export default function Sidebar({ active, onNavigate }: SidebarProps) {
  return (
    <nav className="w-14 flex flex-col items-center py-3 gap-1 border-r border-border bg-muted/30">
      {items.map(({ id, icon: Icon, label }) => (
        <button
          key={id}
          onClick={() => onNavigate(id)}
          className={cn(
            "w-10 h-10 rounded-lg flex items-center justify-center transition-colors",
            active === id
              ? "bg-accent text-foreground"
              : "text-muted-foreground hover:text-foreground hover:bg-accent/50"
          )}
          title={label}
        >
          <Icon size={20} />
        </button>
      ))}
    </nav>
  );
}
