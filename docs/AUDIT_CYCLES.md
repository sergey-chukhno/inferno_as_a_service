# Audit Report: The 9 Circles of Inferno

> Implementation audit of the "9 Cercles de l'Enfer" development framework.

---

## Summary

| Circle | Name | Status | Key Deliverables | LOC |
|--------|------|--------|------------------|-----|
| 1 | Limbo | ✅ Complete | `Socket` class, RAII, move semantics, `C2Transport`, `CryptoContext` | ~500 |
| 2 | Lust | ✅ Complete | `Packet` class, legacy + malleable framing, AES-256-GCM | ~600 |
| 3 | Gluttony | ✅ Complete | Agent FSM, profiler, shell, keylogger, propagator, screen capture | ~2500 |
| 4 | Avarice | ✅ Complete | Qt6 GUI dashboard, 7 panels, 2 dialogs, radar animation | ~3000 |
| 5 | Wrath | ✅ Complete | PostgreSQL/SQLite, hardware UUID, loot, intel, substring dedup | ~1500 |
| 6 | Heresy | ✅ Complete | Analysis engine, regex, Luhn, backspace filter | ~800 |
| 7 | Violence | ✅ Complete | Windows + macOS + Linux cross-platform, CI matrix, NT API, reflective loader | ~2000 |
| 8 | Deception | ✅ Complete | Stealth, wrapper, PE packer, injection, persistence, Unlit macros | ~4000 |
| 9 | Treachery | ✅ Complete | Propagation (SSH/SMB brute + SCP deploy), scanner | ~500 |

---

## Circle 1 — Limbo (Socket & Transport)

### Requirement
Create a client-server system in C++. Class `Socket` encapsulates network syscalls. No syscall outside this class. No thread or fork for connection handling.

### Implementation
- **`common/src/Socket.cpp`**: Cross-platform TCP socket with POSIX/Winsock abstraction
- RAII with move semantics (move constructor/assignment)
- `connectTo()`, `sendData()`, `receiveData()`, `close()`, `setKeepAlive()`
- Malleable session key management: `setSessionKey()`, `hasSessionKey()`, `sendPacket()`, `receivePacket()`
- Greeting exchange via 64 random bytes → HMAC-SHA256 session key derivation
- TCP keepalive with configurable idle/probe intervals (30s idle, 10s interval)
- `ITransport` abstract interface allowing both `Socket` (TCP) and `Http2Client` (HTTP/2) implementations
- **`C2Transport`** wrapper: adds greeting exchange + malleable packet framing on top of any `ITransport`
- **`CryptoContext`**: AES-256-GCM singleton with `encrypt()`/`decrypt()`, HMAC-SHA256, session key derivation

### Architecture

```
┌──────────────┐     ┌──────────────────┐     ┌──────────────┐
│   Server     │────▶│  Socket (RAII)   │◀────│   Client     │
│  (select()   │     │ POSIX / Winsock  │     │  (Agent FSM) │
│   worker     │     │  C2Transport     │     │              │
│   thread)    │     │  ITransport      │     │              │
└──────────────┘     └──────────────────┘     └──────────────┘
```

### Verification
- Unit tests: `socket_test.cpp` (loopback send/receive, legacy fallback, wrong key)
- Integration tests: `socket_integration_test.cpp` (greeting exchange, TCP fragmentation)
- Malleable tests: `malleable_packet_test.cpp`, `tcc_packet_test.cpp`

---

## Circle 2 — Lust (Binary Protocol)

### Requirement
Create an evolvable binary protocol. Class `Packet`. RFC-style documentation.

### Implementation
- **`common/src/Packet.cpp`**: Serialization/deserialization for two framing formats
- **Legacy header** (fallback): `[0xDEADBEEF:4][opcode:2][payload_size:4]`, all big-endian
- **Malleable C2 framing** (all new connections):
  - 10-byte header with **no magic bytes** — opcode (2) + payload_size (4) scattered across 3 variant layouts, remaining bytes zeroed (reserved)
  - Entire header XOR-masked with `HMAC-SHA256(session_key, packet_counter)[:10]`
  - Variant selected by `mask[0] % 3`:
    - `VAR_0`: `[size(4)] [opcode(2)] [reserved(4)]`
    - `VAR_1`: `[opcode(2)] [reserved(2)] [size_hi(2)] [size_lo(2)]`
    - `VAR_2`: `[res(1)] [size_hi(2)] [opcode(2)] [size_lo(2)] [res(3)]`
  - Correct variant identified by successful AES-256-GCM authentication tag validation
- **Encryption**: All payloads encrypted with AES-256-GCM (12-byte random IV, 16-byte tag, opcode as AAD)
- Byte-level wire I/O for ARM compatibility (avoids unaligned packed struct access)
- Max payload: 10 MiB plaintext, 10 MiB + 28 bytes wire

### Wire Format

```
Legacy (fallback):
  [magic:4(0xDEADBEEF)] [opcode:2] [payload_size:4] [IV:12] [ciphertext:var] [tag:16]

Malleable:
  [10-byte XOR-masked header] [IV:12] [ciphertext:var] [tag:16]
   ├─ mask = HMAC-SHA256(session_key, counter)[:10]
   ├─ variant = mask[0] % 3 → one of 3 layouts
   └─ unmasked: [scattered opcode(2)+size(4)] [reserved(4)]
```

### Verification
- Unit tests: `packet_test.cpp`, `malleable_packet_test.cpp`, `tcc_packet_test.cpp`
- Wire format tests: `wire_reflective_test.cpp`

---

## Circle 3 — Gluttony (Agent Features)

### Requirement
Transform client into agent capable of: system info, keylogger, process list, command execution, screen capture, propagation, injection. Everything defined in protocol.

### Implementation
- **System profiling**: `getHardwareUUID()` (IOPlatformSerialNumber/MachineGuid/machine-id), `getSystemInfo()`, `getHostname()`, `getUsername()`, `getOSVersion()`
- **Keylogger**: macOS `CGEventTap`, Windows `WH_KEYBOARD_LL`, Linux `evdev` — all via `KeyLogger` class with jitter thread + PONG piggybacking
- **Process list**: `ProcessProfiler` with 30-second cached snapshot (`proc_listpids`/`Toolhelp32Snapshot`/`proc`)
- **Shell execution**: `ShellExecutor` via `popen()` with 4096-byte chunked streaming output + inter-chunk jitter (50-250ms)
- **Screen capture**: macOS `CGDisplayCreateImage` → JPEG via `NSBitmapImageRep` (Objective-C++)
- **Propagation**: SSH/SMB brute-force + SCP deploy via `Propagator`
- **Injection**: `MachInjector` — `DYLD_INSERT_LIBRARIES` with codesign manipulation, `EntitlementScanner` for target discovery
- **Persistence**: launchd plist (macOS), Registry Run key (Windows), autostart .desktop (Linux)
- **Protocol integration**: All features map to specific opcodes, responses piggybacked on PONG where possible

### Data Flow

```
Server                    Agent                         OS
  │                        │                            │
  ├─ SYS_REQ_INFO ────────▶│──▶ getHardwareUUID() ─────▶│ IOKit/Registry/machine-id
  │                        │──▶ getSystemInfo() ────────▶│ uname/GetVersionEx
  │◀──── SYS_RES_INFO ─────┤                            │
  │                        │                            │
  ├─ CMD_EXEC ────────────▶│──▶ ShellExecutor ─────────▶│ popen()
  │◀── CMD_RES (chunked) ──┤                            │
  │                        │                            │
  ├─ KEYLOG_START ────────▶│──▶ CGEventTap/WH_KEYBOARD_LL
  │◀── PONG (piggybacked) ─┤── keystrokes inside PONG   │
  │                        │                            │
  ├─ PROC_LIST_REQ ───────▶│──▶ ProcessProfiler ───────▶│ libproc/Toolhelp32Snapshot
  │◀── PROC_LIST_RES ──────┤                            │
  │                        │                            │
  ├─ PROPAGATE ───────────▶│──▶ Propagator ────────────▶│ arp-scan/sshpass/scp
  │◀── PROPAGATE_RES ──────┤                            │
  │                        │                            │
  ├─ SCREENSHOT_REQ ──────▶│──▶ ScreenCapture ────────▶│ CGDisplayCreateImage
  │◀── SCREENSHOT_RES ─────┤                            │
  │                        │                            │
  ├─ INJECT ──────────────▶│──▶ MachInjector ──────────▶│ DYLD_INSERT + codesign
  │◀── INJECT_RES ─────────┤                            │
  │                        │                            │
  ├─ TCC_GRANT ───────────▶│──▶ TCC DB INSERT ─────────▶│ sqlite3 + killall tccd
  │◀── TCC_GRANT_RES ──────┤                            │
```

### Verification
- Tests: `shell_test.cpp`, `keylogger_test.cpp`, `keylogger_interactive_test.cpp`, `keylogger_test.sh`, `process_profiler_test.cpp`, `process_list_test.sh`, `remote_shell_test.sh`, `scanner_test.cpp`, `injector_test.cpp`, `inject_e2e_test.cpp`, `inject_e2e_macos_test.cpp`, `screencapture_test.cpp`, `macos_capture_test.mm`, `tcc_packet_test.cpp`

---

## Circle 4 — Avarice (Qt6 GUI)

### Requirement
Create a Qt6-based GUI with agent list, IP display, command execution, disconnection, intelligence analysis, and media display.

### Implementation
- **`MainWindow`**: 588-line dashboard with `QListWidget` agent list, radar animation, tabbed panels
- **`Server` runs in a `QThread` worker thread** — `Server::run()` is invoked via `QThread::started` signal after `server.moveToThread(&workerThread)`. Main thread runs the Qt event loop.
- **7 specialized panels + 2 dialogs**:
  - `TelemetryPanel` — shell command output, process list display, history loading
  - `KeylogPanel` — keystroke stream with search/filter, eye toggle button, DB history reload
  - `IntelligencePanel` — classified findings (emails, phones, credit cards, passwords), force-scan button
  - `InjectionPanel` — Tier 2 app list, inject button, TCC grant, scan result display
  - `PropagationPanel` — SCAN/BRUTE/DEPLOY buttons per target with result log
  - `MediaPanel` — screenshot display, save-to-loot, camera (Windows)
  - `DataStreamWidget` — footer aesthetic data stream animation
  - `CommandDialog` — shell command input modal
  - `AgentCardDialog` — agent profile (UUID, hostname, IP, OS, status, timestamps)
- **Styling**: Dark theme via `StyleSheets.hpp` (QSS constants file)
- **Architecture**: Signal/slot bridge between server thread and GUI thread (Qt::QueuedConnection for cross-thread safety)
- **Agent reconnection tracking**: `m_agentConnectionCount` per UUID prevents false red status when multiple TCP connections (shim + injected) share the same UUID

### Dashboard Layout

```
┌─────────────────────────────────────────────────────────┐
│ Toolbar: [Title] [Spacer] [Branding Skull]              │
├──────────────┬──────────────────────────────────────────┤
│ Agent List   │ Tab Widget                               │
│ (QListWidget)│ ┌──────────────────────────────────────┐ │
│              │ │ Surveillance & Controls              │ │
│ [127.0.0.1]  │ │ ┌──────────┐ ┌──────────┐           │ │
│  (DBeaver)   │ │ │ Telemetry│ │ Keylog   │           │ │
│   🟢         │ │ │ Panel    │ │ Panel    │           │ │
│              │ │ └──────────┘ └──────────┘           │ │
│ [127.0.0.1]  │ ├──────────────────────────────────────┤ │
│  (shim)      │ │ Intelligence Analysis                │ │
│   🟢         │ ├──────────────────────────────────────┤ │
│              │ │ Injection Targets                    │ │
│              │ ├──────────────────────────────────────┤ │
│              │ │ Network Propagation                  │ │
│              │ ├──────────────────────────────────────┤ │
│              │ │ Media Capture                        │ │
│              │ └──────────────────────────────────────┘ │
├──────────────┴──────────────────────────────────────────┤
│ Status Bar + DataStreamWidget (footer)                  │
└─────────────────────────────────────────────────────────┘
```

### Verification
- Tests: `server_test.cpp`, `database_test.cpp`
- Manual verification via UI interaction

---

## Circle 5 — Wrath (Database & Persistence)

### Requirement
Add database persistence and forensic processing. PostgreSQL 16, real-time display, hardware UUID fingerprinting.

### Implementation
- **`Inferno_Database`**: Singleton with PostgreSQL 16 (QPSQL) / SQLite (QSQLITE) fallback
- **Schema**: 5 tables — `agents`, `telemetry`, `keylogs`, `loot`, `intelligence`
- **Agent registration**: UPSERT with `ON CONFLICT(uuid) DO UPDATE SET ...`
- **Hardware UUID**: Windows `MachineGuid` registry, macOS IOPlatformSerialNumber (`kIOPlatformSerialNumberKey`), Linux `/etc/machine-id`
- **Key reference**: `keylogs` and `loot` tables use `agent_id` (FK to `agents.id`), while `telemetry` and `intelligence` use `agent_uuid` (direct string FK)
- **Loot persistence**: Binary exfiltration via `BYTEA` (PostgreSQL) / `BLOB` (SQLite)
- **Liveness tracking**: `setAgentOnlineStatus()` called on connect/disconnect from the GUI (driven by server's TCP connection lifecycle, not PONG timeout)
- **Substring deduplication** in `logIntelligence()`: discards substrings, extends to longer values, unique constraint catches true duplicates
- **OPSEC**: `.env` variables for credentials, PostgreSQL bound to 127.0.0.1

### Database Schema

```
agents
├── id (SERIAL PK)
├── uuid (UNIQUE, hardware fingerprint)
├── ip_address, hostname, os_info
├── first_seen, last_seen
└── is_online

telemetry         keylogs           loot             intelligence
├── id PK         ├── id PK         ├── id PK         ├── id PK
├── agent_uuid    ├── agent_id FK   ├── agent_id FK   ├── agent_uuid FK
├── type          ├── data (TEXT)   ├── filename      ├── data_type
├── content       └── timestamp     ├── file_type     ├── value (UNIQUE)
└── timestamp                      ├── content       ├── context
                                    │  (BYTEA/BLOB)  └── timestamp
                                    └── timestamp
```

### Verification
- Tests: `database_test.cpp`
- CI: PostgreSQL service container, SQLite fallback testing

---

## Circle 6 — Heresy (Intelligence Analysis)

### Requirement
Real-time data analysis and forensic intelligence extraction from keystrokes and telemetry.

### Implementation
- **Email capture**: RFC-compliant regex (`[a-zA-Z0-9._%+-]+@[a-zA-Z0-9.-]+\.[a-zA-Z]{2,}`)
- **Phone validation**: Dynamic with false-positive elimination (IPs, dates, timestamps)
- **Password detection**: Contextual heuristics, `[TAB]credential[ENTER]` sequence detection
- **Credit card validation**: Luhn algorithm with numeric filtering
- **Backspace filtering**: Chronological reconstruction applying `[BACKSPACE]` corrections retroactively
- **Substring deduplication**: Real-time merge of growing input sequences; discards shorter duplicates, updates to longer values
- **Analysis pipeline**: `IntelAnalysisService` singleton processes live keystroke buffers via Qt signals, notifies `IntelligencePanel` on new intel

### Pipeline

```
Keylog Data ──▶ Backspace Filter ──▶ Regex Extractors ──▶ Luhn Validate ──▶ Deduplicate ──▶ Intel DB
                    │                     │                      │
                    │            ┌────────┴────────┐             │
                    │            │ Email Regex     │             │
                    │            │ Phone Regex     │             │
                    │            │ Password Heur.  │             │
                    │            │ Credit Card Regex            │
                    │            └─────────────────┘             │
                    │                                           │
                    ▼                                           ▼
           Reconstructed text                           Validated entries
```

### Verification
- Tests: `analysis_test.cpp`
- Real-time pipeline: `IntelAnalysisService` processes live keylog buffers and emits `intelligenceUpdated` signal

---

## Circle 7 — Violence (Cross-Platform)

### Requirement
Cross-platform support for Windows + macOS + Linux. Interface + implementation per OS. Preprocessor-based dispatch.

### Implementation
- **Socket**: POSIX (`sys/socket.h`) / Winsock (`winsock2.h`) via `#ifdef _WIN32`
- **Keylogger**: macOS `CGEventTap` (CGEventTapCreate, CFRunLoop) → Windows `WH_KEYBOARD_LL` hook → Linux `evdev` polling
- **Process enumeration**: macOS `libproc` (`proc_listpids`/`proc_name`) → Windows `CreateToolhelp32Snapshot` → Linux `/proc/[pid]/comm`
- **Screenshot**: macOS `CGDisplayCreateImage` + `NSBitmapImageRep` → Windows stub (not yet implemented) → Linux stub (not yet implemented)
- **Camera**: Windows `MediaFoundation` (IMFSourceReader, MFCreateSourceReaderFromMediaSource) → macOS deferred → Linux deferred
- **Persistence**: macOS launchd plist → Windows Registry `Run` key + IFEO Debugger → Linux autostart `.desktop`
- **Injection**: macOS `DYLD_INSERT_LIBRARIES` with codesign manipulation → Windows 3-tier (execution-only → reflective DLL loader → NT API direct injection)
- **NT API**: `NtOpenProcess`, `NtAllocateVirtualMemory`, `NtWriteVirtualMemory`, `NtCreateThreadEx`, `NtClose` — resolved from ntdll.dll at runtime
- **Reflective loader**: Standalone PE mapper that loads a DLL from memory without touching disk
- **Self-delete**: macOS/Linux `fork()` + `sleep(2)` + `unlink()` → Windows batch script with `ping` delay
- **CI matrix**: Windows (MSVC), macOS (Clang), Linux (GCC) — all via GitHub Actions

### Platform Dispatch Pattern

```
            ┌──────────────────────┐
            │   Cross-Platform      │
            │   Interface (header)  │
            └──────┬───────┬───────┘
                   │       │
         ┌─────────▼─┐ ┌───▼──────────┐
         │ platform  │ │ platform     │
         │ _WIN32    │ │ __APPLE__    │
         │ impl      │ │ / __linux__  │
         └───────────┘ └──────────────┘
```

### Verification
- Tests for each platform-specific component
- CI: 3-platform build matrix with cross-compilation guards
- Conditional compilation via `#ifdef _WIN32`, `#ifdef __APPLE__`, `#ifdef __linux__`

---

## Circle 8 — Deception (Stealth & Evasion)

### Requirement
Make the client discreet. Hide console, wrapper, discreet installation, auto-start, auto-reconnect, signature evasion.

### Implementation
*(Full audit in companion documents: [STEALTH_WINDOWS.md](STEALTH_WINDOWS.md) and [STEALTH_MACOS.md](STEALTH_MACOS.md),
and [packer.md](packer.md) for Windows PE packing)*

### Feature Coverage

| Feature | Windows | macOS | Linux |
|---------|---------|-------|-------|
| Console hiding | `FreeConsole()` | Double-fork | Double-fork |
| Wrapper dropper | PDF.exe disguise, PE-packed | .app bundle + codesign | Generic |
| Discreet path | Edge directory (`%APPDATA%\Microsoft\Edge\`) | `~/.cache/com.apple.amp.itmstransporter.dylib` | apt archives |
| XOR-encrypted embedded binary | ✅ (wrapper) | ✅ (wrapper) | ✅ (wrapper) |
| String obfuscation | ✅ (Unlit macro) | ✅ (Unlit macro) | ✅ (Unlit macro) |
| Execution jitter | 5-15s Sleep | 5-15s sleep | 5-15s sleep |
| Self-delete | Batch script with ping delay | fork+unlink | fork+unlink |
| Auto-start | Registry Run + IFEO Debugger | launchd + KeepAlive | .desktop autostart |
| Auto-reconnect | Exponential backoff (1s→300s) | Exponential backoff | Exponential backoff |
| DLL/dylib injection | 3-tier (execution → reflective → NT API) | DYLD_INSERT + codesign re-sign | N/A |
| Reflective loader | Full PE mapper (PIC shellcode) | N/A | N/A |
| NT API evasion | NtOpenProcess/NtAllocateVirtualMemory/NtCreateThreadEx | N/A | N/A |
| Process scanner | Toolhelp32Snapshot (denylist) | codesign + TCC DB | N/A |
| TCC permission grant | N/A | TCC DB INSERT OR REPLACE + killall tccd | N/A |
| Malleable C2 framing | ✅ (all platforms) | ✅ | ✅ |
| PE packing (LZ4+XOR+TLS callback) | ✅ (packer.py + stub.asm) | N/A | N/A |

### Verification
- Tests: `injector_test.cpp`, `inject_e2e_test.cpp`, `inject_e2e_macos_test.cpp`, `self_delete_test.cpp`, `windows_dll_test.cpp`, `embedded_dll_test.cpp`, `reflective_loader_test.cpp`, `wire_reflective_test.cpp`, `scanner_test.cpp`, `tcc_packet_test.cpp`

---

## Circle 9 — Treachery (Propagation)

### Requirement
Propagation (conceptual). Dropper + lateral movement.

### Implementation
*(Full audit in companion document: [PROPAGATION.md](PROPAGATION.md))*

- **Dropper**: Wrapper extracts decoy PDF to `~/Downloads/invoice.pdf`, opens it while silently:
  - Extracting embedded agent dylib from XOR-encrypted constants
  - Copying dylib to persistent cache path (`~/.cache/com.apple.amp.itmstransporter.dylib`)
  - Injecting into TCC-authorized target app (Tier 2)
  - Creating launchd plist for reboot persistence
  - Launching shim for guaranteed C2 connection (Tier 1)
  - Self-deleting the wrapper binary
- **Lateral movement**: ARP-scan (`arp-scan`/`nmap`/`ping`) → SSH/SMB brute-force (6 default credential pairs) → SCP upload → SSH remote execution with `nohup`
- **Commands**: `SCAN` (network discovery), `BRUTE` (credential guessing), `DEPLOY` (agent upload + execute)
- **Safety constraint**: Only Docker subnet `172.17.0.0/16` by default
- **Server panel**: `PropagationPanel` with SCAN/BRUTE/DEPLOY buttons and result log

### Verification
- Tests via propagation panel integration
- Protocol tests: packet serialization for PROPAGATE/PROPAGATE_RES opcodes

---

## Overall Metrics

| Metric | Value |
|--------|-------|
| Total source files (`.cpp`/`.hpp`/`.mm`) | ~65 |
| Total lines of code | ~15,000 |
| Test files | 26 (25 `.cpp` + 1 `.mm`) |
| Git commits | 469 |
| Opcodes defined | 24 |
| Platform targets | 3 (Windows, macOS, Linux) |
| Database backends | 2 (PostgreSQL 16, SQLite) |
| Encryption | AES-256-GCM + HMAC-SHA256 |
| CI jobs | Full matrix (MSVC, Clang, GCC) |
| Transport modes | TCP (select), HTTP/2 (nghttp2) |
