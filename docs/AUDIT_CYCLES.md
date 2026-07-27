# Audit Report: The 9 Circles of Inferno

> Implementation audit of the "9 Cercles de l'Enfer" development framework.

---

## Summary

| Circle | Name | Status | Key Deliverables | LOC |
|--------|------|--------|------------------|-----|
| 1 | Limbo | ✅ Complete | `Socket` class, RAII, move semantics | ~300 |
| 2 | Lust | ✅ Complete | `Packet` class, binary protocol, RFC-style docs | ~400 |
| 3 | Gluttony | ✅ Complete | Agent FSM, profiler, shell, keylogger | ~2000 |
| 4 | Avarice | ✅ Complete | Qt6 GUI dashboard, 10 panels, animations | ~2500 |
| 5 | Wrath | ✅ Complete | PostgreSQL/SQLite, hardware UUID, loot, intel | ~1500 |
| 6 | Heresy | ✅ Complete | Analysis engine, regex, Luhn, backspace filter | ~800 |
| 7 | Violence | ✅ Complete | Windows + Linux cross-platform, CI matrix | ~1500 |
| 8 | Deception | ✅ Complete | Stealth, wrapper, obfuscation, injection, persistence | ~3000 |
| 9 | Treachery | ✅ Complete | Propagation (dropper + lateral movement) | ~400 |

---

## Circle 1 — Limbo (Socket)

### Requirement
Create a client-server system in C++. Class `Socket` encapsulates network syscalls. No syscall outside this class. No thread or fork.

### Implementation
- **`common/src/Socket.cpp`**: Cross-platform TCP socket with POSIX/Winsock abstraction
- RAII with move semantics (move constructor/assignment)
- `connectTo()`, `sendData()`, `receiveData()`, `close()`, `setKeepAlive()`
- Malleable session key management: `setSessionKey()`, `hasSessionKey()`, `sendPacket()`, `receivePacket()`
- Greeting exchange for transport security negotiation
- TCP keepalive with configurable idle/probe intervals
- Receive timeout via `setsockopt(SO_RCVTIMEO)` / `SO_RCVTIMEO`

### Architecture
```
┌──────────────┐     ┌──────────────────┐     ┌──────────────┐
│   Server     │────▶│  Socket (RAII)   │◀────│   Client     │
│  (select()   │     │ POSIX / Winsock  │     │  (Agent FSM) │
│   epoll)     │     │  TLS greeting    │     │              │
└──────────────┘     └──────────────────┘     └──────────────┘
```

### Verification
- Unit tests: `socket_test.cpp` (loopback send/receive, legacy fallback, wrong key)
- Integration tests: `socket_integration_test.cpp` (greeting exchange, TCP fragmentation)

---

## Circle 2 — Lust (Binary Protocol)

### Requirement
Create an evolvable binary protocol. Class `Packet`. RFC-style documentation.

### Implementation
- **`common/src/Packet.cpp`**: Serialization/deserialization for legacy and malleable frames
- Legacy header: `[0xDEADBEEF:4][opcode:2][payload_size:4]`
- Malleable C2 framing: 3 rotating layout variants with per-packet XOR mask
- GCM-authenticated variant detection via AES-256-GCM tag
- Byte-level wire I/O for ARM compatibility (avoids unaligned packed struct access)
- Payload encryption: AES-256-GCM with 12-byte random IV, opcode as AAD

### Format Evolution
```
Legacy (Phase 1-4):
  [magic:4] [opcode:2] [len:4] [payload:var]

Malleable Phase 1 (Phase 5 P1):
  [variant:1] [header_body:9] [GCM_tag:16] [encrypted_payload:var]
   ├─ Variant A: [counter:4][masked_len:4][padding:1]
   ├─ Variant B: [counter:2][masked_len:2][reserved:5]
   └─ Variant C: [counter:6][masked_len:2][reserved:1]
```

### Verification
- Unit tests: `packet_test.cpp`, `malleable_packet_test.cpp`, `tcc_packet_test.cpp`
- Wire format tests: `wire_reflective_test.cpp`

---

## Circle 3 — Gluttony (Agent Features)

### Requirement
Transform client into agent capable of: system info, keylogger, process list, command execution. Everything defined in protocol.

### Implementation
- **System profiling**: `getHardwareUUID()`, `getSystemInfo()`, `getHostname()`, `getUsername()`, `getOSVersion()`
- **Keylogger**: macOS `CGEventTap`, Windows `WH_KEYBOARD_LL`, Linux `evdev` — all via `KeyLogger` class
- **Process list**: `ProcessProfiler` with 30-second cached snapshot
- **Shell execution**: `ShellExecutor` with 4096-byte chunked streaming output
- **Protocol integration**: All features map to specific opcodes

### Data Flow
```
Server                    Agent                         OS
  │                        │                            │
  ├─ SYS_REQ_INFO ────────▶│──▶ getHardwareUUID() ─────▶│ IOKit/Registry
  │                        │──▶ getSystemInfo() ────────▶│ uname/GetVersionEx
  │◀──── SYS_RES_INFO ─────┤                            │
  │                        │                            │
  ├─ CMD_EXEC ────────────▶│──▶ ShellExecutor ─────────▶│ popen()
  │◀── CMD_RES (chunked) ──┤                            │
  │                        │                            │
  ├─ KEYLOG_START ────────▶│──▶ CGEventTap/WH_KEYBOARD_LL
  │◀── KEYLOG_DATA (PONG)──┤                            │
  │                        │                            │
  ├─ PROC_LIST_REQ ───────▶│──▶ ProcessProfiler ───────▶│ libproc/Toolhelp32Snapshot
  │◀── PROC_LIST_RES ──────┤                            │
```

### Verification
- Tests: `shell_test.cpp`, `keylogger_test.cpp`, `keylogger_interactive_test.cpp`, `process_profiler_test.cpp`
- Shell scripts: `keylogger_test.sh`, `process_list_test.sh`, `remote_shell_test.sh`

---

## Circle 4 — Avarice (Qt6 GUI)

### Requirement
Create a Qt6-based GUI with agent list, IP display, command execution, disconnection.

### Implementation
- **MainWindow**: 569-line dashboard with agent list (QTableWidget), radar animation, tabbed panels
- **10 specialized panels**: TelemetryPanel, KeylogPanel, IntelligencePanel, InjectionPanel, PropagationPanel, MediaPanel, CommandDialog, AgentCardDialog, DataStreamWidget
- **Styling**: Dark theme via `StyleSheets.hpp` (QSS constants)
- **Asynchronous**: Signal/slot architecture, server runs in worker thread
- **Features**: Agent liveness tracking (online/offline), live keystroke streaming, smart silence filtering, media preview with save-to-loot

### Dashboard Layout
```
┌──────────────────────────────────────────────────────┐
│ [Agent List: UUID | IP | Hostname | OS | Status]     │
│ ┌─────┬──────┬──────┬──────┬──────┬──────┬─────────┐ │
│ │Tel. │Keylog│Intel │Inject│Prop. │Media │Command  │ │
│ │Panel│Panel │Panel │Panel │Panel │Panel │ Dialog  │ │
│ └─────┴──────┴──────┴──────┴──────┴──────┴─────────┘ │
│ Radar Animation ◉  Agents: N   Online: M              │
└──────────────────────────────────────────────────────┘
```

### Verification
- Tests: `server_test.cpp`, `database_test.cpp`
- Manual verification via UI interaction

---

## Circle 5 — Wrath (Database & Persistence)

### Requirement
Add database persistence and forensic processing. PostgreSQL 16, real-time display, hardware UUID fingerprinting.

### Implementation
- **`Inferno_Database`**: Singleton with PostgreSQL 16 / SQLite fallback
- **Schema**: 5 tables — `agents`, `telemetry`, `keylogs`, `loot`, `intelligence`
- **Agent registration**: UPSERT with driver-sanitized dynamic SQL (QPSQL portal bug workaround)
- **Hardware UUID**: Windows `MachineGuid` registry, macOS IOPlatformSerialNumber, Linux `/etc/machine-id`
- **Loot persistence**: Binary exfiltration via `BYTEA`/`BLOB`
- **Liveness tracking**: `setAgentOnlineStatus()` with heartbeat-based timeout
- **OPSEC**: `.env` loader anchored to binary path, fail-closed on DB failure

### Database Schema
```
agents
├── id (SERIAL PK)
├── uuid (UNIQUE, hardware fingerprint)
├── ip_address, hostname, os_info
├── first_seen, last_seen
└── is_online

telemetry        keylogs          loot            intelligence
├── id PK        ├── id PK        ├── id PK        ├── id PK
├── agent_uuid   ├── agent_id FK  ├── agent_id FK  ├── agent_uuid FK
├── type         ├── data (TEXT)  ├── filename     ├── data_type
├── content      └── timestamp    ├── file_type    ├── value (UNIQUE)
└── timestamp                     ├── content      ├── context
                                  │   (BYTEA/BLOB) └── timestamp
                                  └── timestamp
```

### Verification
- Tests: `database_test.cpp`
- CI: PostgreSQL service container, SQLite fallback testing

---

## Circle 6 — Heresy (Intelligence Analysis)

### Requirement
Real-time data analysis and forensic intelligence extraction from keystrokes.

### Implementation
- **Email capture**: RFC-compliant regex (`[a-zA-Z0-9._%+-]+@[a-zA-Z0-9.-]+\.[a-zA-Z]{2,}`)
- **Phone validation**: Dynamic with false-positive elimination (IPs, dates, timestamps)
- **Password detection**: Contextual heuristics, `[TAB]credential[ENTER]` sequence detection
- **Credit card validation**: Luhn algorithm with numeric filtering
- **Backspace filtering**: Chronological reconstruction applying `[BACKSPACE]` corrections retroactively
- **Substring deduplication**: Real-time merge of growing input sequences; discards shorter duplicates, updates to longer values
- **Analysis pipeline**: `IntelAnalysisService` singleton processes live keystroke buffers, notifies GUI on new intel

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
- Real-time pipeline: `IntelAnalysisService` processes live keylog buffers

---

## Circle 7 — Violence (Cross-Platform)

### Requirement
Cross-platform support for Windows + Linux. Interface + implementation per OS. Preprocessor-based dispatch.

### Implementation
- **Socket**: POSIX (`sys/socket.h`) / Winsock (`winsock2.h`) via `#ifdef _WIN32`
- **Keylogger**: macOS `CGEventTap` → Windows `WH_KEYBOARD_LL` → Linux `evdev`
- **Process enumeration**: macOS `libproc` → Windows `CreateToolhelp32Snapshot` → Linux `/proc`
- **Screenshot**: Windows `DXGI+BitBlt` → macOS `CGDisplayCreateImage` → Linux stub
- **Camera**: Windows `MediaFoundation` → macOS deferred → Linux deferred
- **Persistence**: macOS `launchd` → Windows `Registry + IFEO` → Linux `autostart .desktop`
- **Injection**: macOS `DYLD_INSERT_LIBRARIES` → Windows `3-tier (reflective→execution-only→NT API)`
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
Make the client discreet. Hide console, wrapper, discreet installation, auto-start, auto-reconnect.

### Implementation
*(Full audit in companion documents: [STEALTH_WINDOWS.md](STEALTH_WINDOWS.md) and [STEALTH_MACOS.md](STEALTH_MACOS.md))*

### Feature Coverage

| Feature | Windows | macOS | Linux |
|---------|---------|-------|-------|
| Console hiding | `FreeConsole()` | Double-fork | Double-fork |
| Wrapper dropper | PDF.exe disguise | .app bundle | Generic |
| Discreet path | Edge directory | .Spotlight/V100 | apt archives |
| XOR-encrypted binary | ✅ | ✅ | ✅ |
| String obfuscation | ✅ (Unlit) | ✅ (Unlit) | ✅ (Unlit) |
| Execution jitter | 5-15s Sleep | 5-15s sleep | 5-15s sleep |
| Self-delete | Batch script | fork+unlink | fork+unlink |
| Auto-start | Registry Run + IFEO | launchd + KeepAlive | .desktop autostart |
| Auto-reconnect | Exponential backoff | Exponential backoff | Exponential backoff |
| DLL/dylib injection | 3-tier chain | DYLD_INSERT + re-sign | N/A |
| Reflective loader | Full PE mapper | N/A | N/A |
| NT API evasion | NtXxx replacements | N/A | N/A |
| Process scanner | Toolhelp32Snapshot | codesign + TCC DB | N/A |
| TCC permission grant | N/A | TCC DB INSERT + tccd restart | N/A |
| Malleable C2 framing | ✅ | ✅ | ✅ |

### Verification
- Tests: `injector_test.cpp`, `inject_e2e_test.cpp`, `inject_e2e_macos_test.cpp`, `self_delete_test.cpp`, `windows_dll_test.cpp`, `embedded_dll_test.cpp`, `reflective_loader_test.cpp`, `wire_reflective_test.cpp`, `scanner_test.cpp`, `tcc_packet_test.cpp`

---

## Circle 9 — Treachery (Propagation)

### Requirement
Propagation (conceptual). Dropper + lateral movement.

### Implementation
*(Full audit in companion document: [PROPAGATION.md](PROPAGATION.md))*

- **Dropper**: Wrapper extracts decoy PDF to Downloads, opens it while silently installing agent
- **Lateral movement**: ARP-scan → SSH/SMB brute-force → SCP upload → SSH remote execution
- **Safety constraint**: Only Docker subnet `172.17.0.0/16` by default
- **Server panel**: PropagationPanel with SCAN/BRUTE/DEPLOY buttons and log output

### Verification
- Tests via propagation panel integration
- Protocol tests: packet serialization for PROPAGATE/PROPAGATE_RES opcodes

---

## Overall Metrics

| Metric | Value |
|--------|-------|
| Total source files | ~65 |
| Total lines of code | ~12,000 |
| Test files | 26 |
| Git commits | ~200 |
| Pull requests | 46 |
| Opcodes defined | 18 |
| Platform targets | 3 (Windows, macOS, Linux) |
| Database backends | 2 (PostgreSQL 16, SQLite) |
| Encryption | AES-256-GCM + HMAC-SHA256 |
| CI jobs | Full matrix (MSVC, Clang, GCC) |
