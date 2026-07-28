# Database Architecture

## 1. Overview

Inferno uses **PostgreSQL 16** for production and falls back to **SQLite (QSQLITE)** in CI/test environments. The database layer is encapsulated in the `Inferno_Database` singleton (`server/src/database/Inferno_Database.cpp`). All credentials are resolved via environment variables (`INFERNO_DB_*`).

### Connection Management

```cpp
// Attempt PostgreSQL first, fall back to SQLite
m_db = QSqlDatabase::addDatabase("QPSQL");  // or "QSQLITE"
m_db.setHostName(qEnvironmentVariable("INFERNO_DB_HOST", "127.0.0.1"));
m_db.setPort(qEnvironmentVariable("INFERNO_DB_PORT", "5432").toUShort());
m_db.setDatabaseName(qEnvironmentVariable("INFERNO_DB_NAME", "inferno"));
m_db.setUserName(qEnvironmentVariable("INFERNO_DB_USER", "inferno"));
m_db.setPassword(qEnvironmentVariable("INFERNO_DB_PASS", ""));
```

PostgreSQL is bound to `127.0.0.1` to prevent remote exposure.

---

## 2. Schema (PostgreSQL)

### `agents` — Agent Identity & Session Tracking

```sql
CREATE TABLE IF NOT EXISTS agents (
    id          SERIAL PRIMARY KEY,
    uuid        VARCHAR(64) UNIQUE,
    ip_address  VARCHAR(45),
    hostname    TEXT,
    os_info     TEXT,
    first_seen  TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    last_seen   TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    is_online   BOOLEAN DEFAULT TRUE
);
```

| Column | Purpose |
|---|---|
| `uuid` | Hardware-derived persistent fingerprint (`MAC-<serial>`, `LINUX-<machine-id>`, `WIN-<MachineGuid>`) |
| `ip_address` | Volatile last-seen IP (updated on every reconnect) |
| `hostname` | Machine hostname |
| `os_info` | OS version string (e.g., `Darwin 24.6.0 (arm64)`) |
| `is_online` | Toggled by `setAgentOnlineStatus()` on connect/disconnect |

**Registration UPSERT** (called from `MainWindow::onAgentConnected`):

```sql
INSERT INTO agents (uuid, ip_address, hostname, os_info, last_seen, is_online)
VALUES ($1, $2, $3, $4, CURRENT_TIMESTAMP, TRUE)
ON CONFLICT (uuid) DO UPDATE SET
    ip_address = EXCLUDED.ip_address,
    hostname = EXCLUDED.hostname,
    os_info = EXCLUDED.os_info,
    last_seen = EXCLUDED.last_seen,
    is_online = EXCLUDED.is_online
```

The `id` is retrieved via `SELECT id FROM agents WHERE uuid = $1` after the UPSERT.

### `telemetry` — Shell Output & Process Lists

```sql
CREATE TABLE IF NOT EXISTS telemetry (
    id          SERIAL PRIMARY KEY,
    agent_uuid  VARCHAR(64) REFERENCES agents(uuid),
    type        VARCHAR(32),
    content     TEXT,
    timestamp   TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);
```

| `type` values | Source |
|---|---|
| `SHELL` | `CMD_RES` — shell command output |
| `PROC` | `PROC_LIST_RES` — process snapshot |

### `keylogs` — Keystroke Captures

```sql
CREATE TABLE IF NOT EXISTS keylogs (
    id          SERIAL PRIMARY KEY,
    agent_id    INTEGER REFERENCES agents(id),
    data        TEXT,
    timestamp   TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);
```

`logKeylog()` inserts a row for each keylog dump event. The `getKeylogHistory()` method retrieves all rows for a given UUID joined via agents.

### `loot` — Binary Exfiltration (Screenshots, Files)

```sql
CREATE TABLE IF NOT EXISTS loot (
    id          SERIAL PRIMARY KEY,
    agent_id    INTEGER REFERENCES agents(id),
    filename    TEXT,
    file_type   VARCHAR(32),
    content     BYTEA,
    timestamp   TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);
```

Used currently for screenshots saved via `MediaPanel → saveToLootRequested`.

### `intelligence` — Classified Findings

```sql
CREATE TABLE IF NOT EXISTS intelligence (
    id          SERIAL PRIMARY KEY,
    agent_uuid  VARCHAR(64) REFERENCES agents(uuid) ON DELETE CASCADE,
    data_type   VARCHAR(32) NOT NULL,
    value       TEXT NOT NULL,
    context     TEXT,
    timestamp   TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    CONSTRAINT unique_intel UNIQUE (agent_uuid, data_type, value)
);
```

| `data_type` values | Description |
|---|---|
| `EMAIL` | Extracted email addresses |
| `PHONE` | Phone numbers |
| `CREDIT_CARD` | Credit card numbers (Luhn-validated) |
| `PASSWORD` | Potential passwords found in keystroke/telemetry data |

**Uniqueness constraint**: `(agent_uuid, data_type, value)` prevents duplicate entries.

**Substring merging**: `logIntelligence()` implements deduplication:
- If the new value is a substring of an existing value → discard
- If an existing value is a substring of the new value → update existing to the longer value
- Otherwise → insert (with unique constraint catching true duplicates)

---

## 3. Query Methods

| Method | Signature | Description |
|---|---|---|
| `registerAgent` | `int registerAgent(uuid, ip, hostname, osInfo)` | UPSERT, returns agent id |
| `logTelemetry` | `bool logTelemetry(uuid, type, data)` | Insert telemetry row |
| `logKeylog` | `bool logKeylog(uuid, data)` | Insert keylog row (joined via agents table) |
| `logLoot` | `bool logLoot(uuid, filename, fileType, content)` | Insert binary loot |
| `logIntelligence` | `bool logIntelligence(uuid, type, value, context)` | Insert with substring dedup |
| `getIntelligence` | `QList<IntelEntry> getIntelligence(uuid, typeFilter)` | Fetch classified findings |
| `clearIntelligence` | `bool clearIntelligence(uuid)` | Delete all intel for a UUID |
| `setAgentOnlineStatus` | `void setAgentOnlineStatus(uuid, online)` | Update `is_online` + `last_seen` |
| `getAgentProfile` | `AgentProfile getAgentProfile(uuid)` | Fetch single agent row |
| `getTelemetryHistory` | `QStringList getTelemetryHistory(uuid, type, limit)` | Fetch telemetry rows |
| `getKeylogHistory` | `QStringList getKeylogHistory(uuid, limit)` | Fetch keylog rows |
| `getRawKeylogsChronological` | `QString getRawKeylogsChronological(uuid)` | Concatenated chronological keystrokes |

---

## 4. Return Types

```cpp
struct AgentProfile {
    QString uuid;
    QString ip;
    QString hostname;
    QString osInfo;
    QDateTime firstSeen;
    QDateTime lastSeen;
    bool isOnline = false;
};

struct LootEntry {
    int id = 0;
    QString agentUuid;
    QString filename;
    QString fileType;
    QByteArray content;
    QString timestamp;
};

struct IntelEntry {
    int id = 0;
    QString agentUuid;
    QString dataType;
    QString value;
    QString context;
    QString timestamp;
};
```

---

## 5. Online Status Tracking

`setAgentOnlineStatus(uuid, true)` is called from `MainWindow::onAgentConnected` for every new TCP connection from an agent. `setAgentOnlineStatus(uuid, false)` is called only when the **last** TCP connection for that UUID drops (tracked by `m_agentConnectionCount`).

The `AgentCardDialog` reads `isOnline` from the database to display `🟢 ONLINE` or `🔴 OFFLINE`.

---

## 6. Cross-Platform Resilience

- **PostgreSQL (QPSQL)**: Production driver, requires PostgreSQL 16 running locally
- **SQLite (QSQLITE)**: Automatic fallback when PostgreSQL is unavailable (CI, test environments)
- **Named placeholders**: Both drivers use `:name` style placeholders. `QPSQL` uses `$1, $2, ...` on the wire via the Qt abstraction layer
- **Schema parity**: Both databases use identical `CREATE TABLE` syntax (PostgreSQL types like `SERIAL`/`BYTEA` are adapted to `INTEGER PRIMARY KEY AUTOINCREMENT`/`BLOB` for SQLite)
