# System Architecture

## 1. Overview

Inferno is a distributed C2 (command & control) framework with a Qt-based server GUI, cross-platform agents, a malleable binary packet protocol, and multiple transport layers. The architecture is organized into these components under `CMakeLists.txt`:

| Component | Directory | Description |
|---|---|---|
| **Common library** | `common/` | Shared networking, packet serialization, cryptography, transport abstraction |
| **Server** | `server/` | Qt6 GUI + TCP/HTTP2 event loop + PostgreSQL persistence |
| **Client agent** | `client/` | Cross-platform agent binary + dylib for injection |
| **Wrapper/dropper** | `wrapper/` | Stub binary that extracts + injects the agent + opens a decoy PDF |
| **Packer** | `packer/` | Windows PE post-processor: LZ4+XOR encrypts sections, injects TLS callback |
| **Tests** | `tests/` | Catch2-based TDD suite + macOS E2E injection test |

```
┌──────────────────────────────────────────────────────┐
│                   Server (Qt6 GUI)                    │
│  ┌─────────┐ ┌──────────┐ ┌──────────┐ ┌─────────┐  │
│  │ MainWin │ │ Telemetry│ │ Keylog   │ │ Intel   │  │
│  │         │ │ Panel    │ │ Panel    │ │ Panel   │  │
│  ├─────────┤ ├──────────┤ ├──────────┤ ├─────────┤  │
│  │Injection│ │Propagation│ │  Media   │ │AgentCard│  │
│  │ Panel   │ │ Panel    │ │  Panel   │ │ Dialog  │  │
│  └────┬────┘ └────┬─────┘ └────┬─────┘ └────┬────┘  │
│       │           │            │            │        │
│  ┌────▼───────────▼────────────▼────────────▼────┐   │
│  │           Server (network event loop)         │   │
│  │  select() over TCP clients + HTTP/2 poll()    │   │
│  └────────────────────┬──────────────────────────┘   │
│                       │                               │
│  ┌────────────────────▼──────────────────────────┐   │
│  │          Inferno_Database (PostgreSQL)          │   │
│  │  agents | telemetry | keylogs | loot | intel   │   │
│  └────────────────────────────────────────────────┘   │
└──────────────────────┬───────────────────────────────┘
                       │ TCP / HTTP/2
┌──────────────────────▼───────────────────────────────┐
│                Agent (Client)                         │
│  ┌──────────┐ ┌──────────┐ ┌────────┐ ┌──────────┐  │
│  │C2Transport│ │ Mach-    │ │ Entitle│ │ Keylog   │  │
│  │(TCP/H2)  │ │ Injector │ │ Scanner│ │ + Jitter │  │
│  ├──────────┤ ├──────────┤ ├────────┤ ├──────────┤  │
│  │ Shell    │ │ Process  │ │Screen  │ │Propagator│  │
│  │Executor  │ │ Profiler │ │Capture │ │(SSH/SMB) │  │
│  └──────────┘ └──────────┘ └────────┘ └──────────┘  │
│                                                       │
│  Entry points: main.cpp (standalone) or entry_dylib   │
│  .cpp (constructor for DYLD_INSERT_LIBRARIES)         │
└──────────────────────┬───────────────────────────────┘
                       │
┌──────────────────────▼───────────────────────────────┐
│  Wrapper / Dropper (invoice.pdf / invoice.pdf.exe)    │
│  Extracts embedded agent + shim + decoy PDF           │
│  Tier 2: injects into TCC-authorized macOS apps       │
│  Tier 1: launches shim for guaranteed C2              │
│  Windows: PE-packed with LZ4+XOR + TLS callback       │
└──────────────────────────────────────────────────────┘
```

---

## 2. Transport Layer

### 2.1 ITransport Interface

All networking goes through the `ITransport` abstract interface (`common/include/Transport.hpp`):

```cpp
class ITransport {
public:
    virtual bool connect(const std::string& host, uint16_t port) = 0;
    virtual void disconnect() = 0;
    virtual bool isConnected() const = 0;
    virtual int send(const uint8_t* data, size_t len) = 0;
    virtual int recv(uint8_t* buffer, size_t len) = 0;
    virtual TransportType type() const = 0;
    virtual ~ITransport() = default;
};
```

Two implementations exist:

- **`Socket`** (`common/src/Socket.cpp`): Raw TCP using POSIX sockets, with `select()`-based multiplexing on the server side, blocking `recv()` on the agent side. Supports TCP keepalive (30s idle, 10s interval).

- **`Http2Client`** (`client/src/Http2Client.cpp`, `#ifdef INFERNO_HAVE_NGHTTP2`): Wraps nghttp2 in client mode. Only exists for the agent; the server has `Http2Server` in `server/src/network/Http2Server.cpp`.

### 2.2 C2Transport Wrapper

`C2Transport` (`common/src/C2Transport.cpp`) wraps any `ITransport` and adds:
- **Greeting exchange**: 64-byte server greeting → HMAC-SHA256 session key derivation
- **Malleable packet framing**: XOR-masked header with variant scattering
- **Send/receive counters**: Monotonically increasing per-direction counters used in mask derivation

```cpp
bool C2Transport::connect(const std::string& host, uint16_t port) {
    if (!m_transport->connect(host, port)) return false;
    if (!performGreetingExchange()) {
        m_transport->disconnect();
        return false;
    }
    return true;
}
```

### 2.3 HTTP/2 Transport

The HTTP/2 transport coexists with TCP on separate ports. The server listens on both. The agent negotiates transport via the `INFERNO_TRANSPORT` environment variable (`"TCP"` or `"HTTP2"`). HTTP/2 mode uses:
- Client-initiated streams only (server cannot initiate)
- Greeting exchange piggybacked on the first data frame
- `nghttp2` session for framing
- TLS for transport security

---

## 3. Server Architecture

### 3.1 Event Loop (`server/src/network/server.cpp`)

Single-threaded `select()` loop with 1-second timeout:

1. **Accept**: New TCP connections are accepted, sent a 64-byte random greeting, session key is derived, `SYS_REQ_INFO` is sent.
2. **Heartbeat**: Every 5 seconds, a `PING` is sent to every connected client.
3. **Read**: Clients with pending data are read into per-client `std::vector<uint8_t>` buffers.
4. **Process**: Complete packets are deserialized (malleable format with session key + counter) and dispatched.
5. **HTTP/2 poll**: `m_http2.poll()` processes pending HTTP/2 events.

### 3.2 Client Context

```cpp
struct ClientContext {
    Socket socket;
    std::vector<uint8_t> buffer;
};
```

### 3.3 Packet Dispatch (`processPacketBuffer`)

For each deserialized packet, the opcode is matched:

| Opcode | Action |
|---|---|
| `SYS_RES_INFO` | Emit `agentConnected` with UUID/host/OS info, request process list |
| `CMD_RES` | Emit `shellOutputReceived`, sanitize output |
| `PROC_LIST_RES` | Parse paged process entries, emit `processListReceived` |
| `PONG` | If payload present, emit `keylogReceived` (piggybacked keystrokes) |
| `KEYLOG_DATA` | Alternative path: emit `keylogReceived` |
| `PROPAGATE_RES` | Emit `propagationResultReceived` |
| `SCAN_RESULT` | Emit `scanResultReceived` |
| `INJECT_RES` | Emit `injectResultReceived` |
| `TCC_GRANT_RES` | Emit `tccGrantResultReceived` |
| `SCREENSHOT_RES` | Parse JPEG dimensions/data, emit `screenshotReceived` |

### 3.4 Command Sending

Commands are sent via IP-based lookup:

```cpp
static bool sendToTcpClient(std::vector<ClientContext>& clients,
                             const QString& ip, uint16_t opcode,
                             const std::string& payload) {
    for (auto& client : clients) {
        if (QString::fromStdString(client.socket.getIp()) == ip) {
            return client.socket.sendPacket(opcode, payload);
        }
    }
    return false;
}
```

If the TCP send fails (or the target is an HTTP/2 client), the HTTP/2 client list is searched. This gives TCP priority for command routing.

### 3.5 UI Tabs

The `MainWindow` organizes functionality into tabs:

| Tab | Panel(s) | Purpose |
|---|---|---|
| Surveillance & Controls | TelemetryPanel, KeylogPanel | Shell execution, process listing, keystroke stream |
| Intelligence Analysis | IntelligencePanel | Classified findings (emails, phones, CCs, passwords) |
| Injection Targets | InjectionPanel | Tier 2 app scanning, dylib injection, TCC grant |
| Network Propagation | PropagationPanel | SSH/SMB lateral movement |
| Media Capture | MediaPanel | Screenshot display, save to loot |

---

## 4. Client Architecture

### 4.1 Entry Points

| Binary | Source | Purpose |
|---|---|---|
| `inferno_client` | `client/src/main.cpp` | Standalone agent with daemonization, persistence install |
| `inferno_agent.dylib` | `client/src/entry_dylib.cpp` | `__attribute__((constructor))` — spawns agent thread on `dlopen` |
| `inferno_shim` | `client/src/shim.cpp` | Minimal binary that `dlopen`s the dylib + `pause()` — used when direct DYLD injection into GUI apps fails |

### 4.2 Agent FSM (`Agent::run()`)

```
INIT → CONNECTING → CONNECTED → LISTENING → (back to LISTENING)
  ↑                                      |
  └─────────── ERROR_STATE ──────────────┘
```

- **INIT**: Print banner, transition to CONNECTING.
- **CONNECTING**: `C2Transport::connect()` with exponential backoff (1s → 300s max, ±30% jitter).
- **CONNECTED**: Transition to LISTENING immediately.
- **LISTENING**: Blocking `recvRaw()` → accumulate buffer → deserialize packets → `handleDispatching()` for each → slide buffer.
- **ERROR_STATE**: Reset to INIT on terminal errors (transition happens inside `handleDispatching` indirectly via `m_transport.disconnect()` + state change).

### 4.3 Subsystems

| Subsystem | File | Implementation |
|---|---|---|
| ShellExecutor | `client/src/ShellExecutor.cpp` | `popen()` wrapper, 4096-byte chunked output, stderr merged |
| ProcessProfiler | `client/src/ProcessProfiler.cpp` | `proc_listpids`/`proc_name` (macOS), `/proc` (Linux), `CreateToolhelp32Snapshot` (Windows) |
| KeyLogger | `client/src/KeyLogger.cpp` | `CGEventTap` (macOS), `WH_KEYBOARD_LL` hook (Windows), `evdev` (Linux) |
| MachInjector | `client/src/MachInjector.cpp` | `DYLD_INSERT_LIBRARIES` launch with codesign manipulation |
| EntitlementScanner | `client/src/EntitlementScanner.cpp` | Scans /Applications for injectable targets, checks TCC db |
| ScreenCapture | `client/src/ScreenCapture.mm` | `CGDisplayCreateImage` → JPEG via `NSBitmapImageRep` |
| Propagator | `client/src/Propagator.cpp` | `arp-scan` + SSH brute force + SCP deploy |

---

## 5. Wrapper / Dropper

### 5.1 macOS Flow (`wrapper/src/main.cpp`)

The wrapper is compiled as `invoice.pdf` (macOS) / `invoice.pdf.exe` (Windows). It:

1. **Extracts decoy PDF** to `~/Downloads/invoice.pdf` and opens it.
2. **Extracts embedded agent dylib** and **shim binary** (XOR-decrypted from compile-time constants).
3. **Copies dylib** to `~/.cache/com.apple.amp.itmstransporter.dylib` for reboot survival.
4. **Tier 2 injection**: Scans `/Applications` via `EntitlementScanner`, selects the best target (filtered by `INFERNO_TARGET_APP` env var), calls `MachInjector::injectIntoTarget()`.
5. **Creates launchd plist** at `~/Library/LaunchAgents/com.inferno.agent.plist` for persistence, loads it via `launchctl load`.
6. **Tier 1 shim**: Always launches `inferno_shim` as a guaranteed C2 channel.
7. **Self-deletes** via `fork()` + `sleep(3)` + `unlink()`.

### 5.2 Windows Flow

On Windows, the wrapper binary is PE-packed (see `docs/packer.md`):
- Extracts the agent binary to a hidden path under `%APPDATA%\Microsoft\Edge\`
- Applies execution jitter (5-15s sleep) to break write-then-execute heuristics
- Launches the agent via `CreateProcess` with `DETACHED_PROCESS | CREATE_NO_WINDOW`
- Self-deletes via a `.bat` script

---

## 6. Security & Stealth

### 6.1 Malleable C2

The packet protocol never sends fixed magic bytes on the wire. The 10-byte header is XOR-masked with an HMAC-SHA256-derived mask, and the 6 meaningful bytes (opcode + payload_size) are scattered across 10 positions in one of 3 variant layouts. See `docs/PROTOCOL.md` for details.

### 6.2 Session Key Exchange

On TCP connect:
1. Server generates 64 random bytes (`RAND_bytes`)
2. Server sends them raw to the agent
3. Both sides derive `session_key = HMAC-SHA256(handshake_secret, greeting)[:16]`
4. All subsequent packets use malleable framing with this session key

### 6.3 Encryption

All payloads (both legacy and malleable) are encrypted with **AES-256-GCM**:
- Random 12-byte IV per packet
- 16-byte GCM authentication tag
- Opcode is used as AAD (authenticated but visible after header unmasking)
- Wire format: `[12 IV][ciphertext][16 tag]`

### 6.4 Anti-Debug (Packer Stub)

The PE packer's TLS callback stub checks:
- `PEB.BeingDebugged`
- `PEB.NtGlobalFlag`
- rdtsc timing (detect emulation)

### 6.5 Platform-Specific Stealth

- **macOS**: Injects into apps that already have TCC permissions (camera, microphone, screen recording), avoiding permission prompts
- **Windows**: PE-packed binary with per-build unique hash defeats static AV signatures
- **Linux**: No special stealth (operates as a regular process)
