import { open } from "node:fs/promises";
import { DatabaseSync } from "node:sqlite";

// One writer per world. Commit touched keys and their revision together before notifying observers.
export async function openWorldDatabase(file) {
  const handle = await open(file, "a", 0o600);
  await handle.close();
  const db = new DatabaseSync(file);
  try {
    db.exec(`PRAGMA journal_mode=WAL;
      PRAGMA synchronous=FULL;
      CREATE TABLE IF NOT EXISTS world_revision (id INTEGER PRIMARY KEY CHECK (id=1), revision INTEGER NOT NULL);
      INSERT OR IGNORE INTO world_revision VALUES (1, 0);
      CREATE TABLE IF NOT EXISTS world_values (key TEXT PRIMARY KEY, value TEXT NOT NULL) WITHOUT ROWID;`);
    const advance = db.prepare("UPDATE world_revision SET revision=? WHERE id=1 AND revision=?");
    const put = db.prepare("INSERT INTO world_values VALUES (?, ?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
    const del = db.prepare("DELETE FROM world_values WHERE key=?");
    db.exec("BEGIN");
    const { revision } = db.prepare("SELECT revision FROM world_revision WHERE id=1").get();
    const values = new Map();
    for (const row of db.prepare("SELECT key,value FROM world_values").iterate()) values.set(row.key, JSON.parse(row.value));
    db.exec("COMMIT");
    return { revision, values, close: () => db.close(), commit(change) {
      db.exec("BEGIN IMMEDIATE");
      try {
        if (advance.run(change.revision, change.revision - 1).changes !== 1) throw new Error("World already has another writer");
        for (const key of change.remove) del.run(key);
        for (const [key, value] of Object.entries(change.set)) put.run(key, JSON.stringify(value));
        db.exec("COMMIT");
      } catch (error) { db.exec("ROLLBACK"); throw error; }
    } };
  } catch (error) { db.close(); throw error; }
}
