CREATE TABLE IF NOT EXISTS words (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  base TEXT NOT NULL,
  gender TEXT NOT NULL DEFAULT '',
  spanish TEXT NOT NULL,
  english TEXT NOT NULL,
  sentence TEXT NOT NULL DEFAULT '',
  misses INTEGER NOT NULL DEFAULT 1,
  first_missed TEXT NOT NULL,
  last_missed TEXT NOT NULL,
  UNIQUE (base, gender)
);
CREATE TABLE IF NOT EXISTS lessons (
  conversation_id TEXT PRIMARY KEY,
  notes TEXT NOT NULL,
  trouble TEXT NOT NULL DEFAULT '',
  created_at TEXT NOT NULL
);
