use rusqlite::Connection;
use serde::Serialize;

#[derive(Debug, Serialize, Clone)]
pub struct TokenUsage {
    pub session_total: u64,
    pub daily_total: u64,
}

pub fn read_token_usage(db_path: &str) -> TokenUsage {
    if db_path.is_empty() {
        return TokenUsage { session_total: 0, daily_total: 0 };
    }
    let conn = match Connection::open(db_path) {
        Ok(c) => c,
        Err(_) => return TokenUsage { session_total: 0, daily_total: 0 },
    };
    let session_total = conn
        .query_row(
            "SELECT COALESCE(SUM(input_tokens + output_tokens), 0)
             FROM usage_records
             WHERE session_id = (
                 SELECT id FROM sessions ORDER BY last_active_at DESC LIMIT 1
             )",
            [],
            |row| row.get::<_, u64>(0),
        )
        .unwrap_or(0);

    let daily_total = conn
        .query_row(
            "SELECT COALESCE(SUM(input_tokens + output_tokens), 0)
             FROM usage_records
             WHERE date(timestamp/1000, 'unixepoch') = date('now')",
            [],
            |row| row.get::<_, u64>(0),
        )
        .unwrap_or(0);

    TokenUsage { session_total, daily_total }
}
