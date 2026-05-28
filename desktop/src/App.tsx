import { useState } from "react";
import Sidebar from "./components/Sidebar";
import StatusBar from "./components/StatusBar";
import Dashboard from "./pages/Dashboard";
import ButtonConfig from "./pages/ButtonConfig";
import Logs from "./pages/Logs";
import Settings from "./pages/Settings";

type Page = "dashboard" | "buttons" | "logs" | "settings";

export default function App() {
  const [page, setPage] = useState<Page>("dashboard");
  const [serverRunning, setServerRunning] = useState(false);
  const [esp32Online] = useState(false);

  return (
    <div className="h-screen flex flex-col bg-background text-foreground">
      <div className="flex flex-1 min-h-0">
        <Sidebar active={page} onNavigate={setPage} />
        <main className="flex-1 min-w-0 overflow-auto p-4">
          {page === "dashboard" && <Dashboard setServerRunning={setServerRunning} />}
          {page === "buttons" && <ButtonConfig />}
          {page === "logs" && <Logs />}
          {page === "settings" && <Settings />}
        </main>
      </div>
      <StatusBar serverRunning={serverRunning} esp32Online={esp32Online} />
    </div>
  );
}
