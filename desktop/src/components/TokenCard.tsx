function formatTokens(n: number): string {
  if (n >= 1_000_000) return `${(n / 1_000_000).toFixed(1)}M`;
  if (n >= 1_000) return `${Math.round(n / 1_000)}K`;
  return String(n);
}

interface TokenCardProps {
  title: string;
  tokens: number;
  subtitle?: string;
  progress?: number;
}

export default function TokenCard({ title, tokens, subtitle, progress }: TokenCardProps) {
  return (
    <div className="flex-1 rounded-xl border border-border bg-muted/20 p-4">
      <p className="text-xs text-muted-foreground uppercase tracking-wide">{title}</p>
      <p className="text-2xl font-bold mt-1">{formatTokens(tokens)}</p>
      <p className="text-xs text-muted-foreground mt-0.5">tokens</p>
      {progress !== undefined && (
        <div className="mt-3 h-1.5 rounded-full bg-muted">
          <div
            className={`h-full rounded-full transition-all ${
              progress > 90 ? "bg-red-500" : progress > 70 ? "bg-orange-500" : "bg-green-500"
            }`}
            style={{ width: `${Math.min(progress, 100)}%` }}
          />
        </div>
      )}
      {subtitle && <p className="text-xs text-muted-foreground mt-1.5">{subtitle}</p>}
    </div>
  );
}
