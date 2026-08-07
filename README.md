# 🔥 Inferno — As A Service

> A cross-platform C2 (Command & Control) framework built through Dante's *Nine Circles of Hell* — from raw sockets (Limbo) to network propagation (Treachery).
>
> *“L'enfer est trop petit pour tout le monde.” — Claire de Lamirande*

> ## ⚠️ Authorized Use Only
>
> Inferno is an **offensive security research and education project**. It is designed
> to run exclusively in **isolated lab environments** (Docker networks, VMs, and
> explicitly authorized targets). The propagation subsystem is hard-constrained to
> the Docker bridge subnet `172.17.0.0/16`, and deployment is always operator-initiated.
> **Do not use this software against any system you do not own or have written
> permission to test.** Misuse of this software may violate local, national, or
> international law. The authors assume no liability for unlawful use.

---

## Table of Contents

- [Overview](#overview)
- [Capabilities](#capabilities)
- [Architecture](#architecture)
- [Tech Stack](#tech-stack)
- [Repository Layout](#repository-layout)
- [Getting Started](#getting-started)
- [Tests & CI](#tests--ci)
- [Protocol](#protocol)
- [Documentation](#documentation)
- [Roadmap](#roadmap)
- [License](#license)

---

## Overview

Inferno is a full-stack offensive agent framework developed iteratively through nine
project phases ("circles"), each adding a subsystem to a progressively more evasive
client and a richer server:

| Circle | Theme | Milestone |
|---|---|---|
| 1 | **Limbo** | Raw cross-platform `Socket` abstraction, multi-client server |
| 2 | **Lust** | Evolvable binary wire protocol (`Packet`) |
| 3 | **Gluttony** | Agent subsystems: system info, keylogger, process list, shell |
| 4 | **Greed** | Qt6 GUI with live client tracking and command dispatch |
| 5 | **Wrath** | PostgreSQL persistence, hardware UUID fingerprinting, auto-reconnect |
| 6 | **Heresy** | Real-time forensics: regex extraction, Luhn validation, keylog reconstruction |
| 7 | **Violence** | Cross-platform abstraction (macOS / Windows / Linux) |
| 8 | **Deceit** | Stealth: wrapper dropper, launchd/Run-key persistence, injection, evasion |
| 9 | **Treachery** | Lateral movement / network propagation |

---

## Capabilities

### Agent (client)

- **FSM-driven C2 lifecycle** — init → connect → listen → dispatch, with exponential reconnect backoff
- **System profiling** — hardware UUID, hostname, user, OS version
- **Keylogger** — stealth event tap with jitter and PONG piggybacking (macOS), low-level hooks (Windows)
- **Remote shell** — command execution over the encrypted C2 channel
- **Process discovery** — libproc / Toolhelp32 enumeration with target scoring
- **Screen capture & camera** — DXGI/GDI+ and `CGImage`; MediaFoundation camera (Windows), TCC-granted on macOS
- **Process injection**
  - macOS: `DYLD_INSERT_LIBRARIES` (`MachInjector`) + dylib agent
  - Windows: DLL injection via NT API (`NtAllocateVirtualMemory`, `NtCreateThreadEx`, …), reflective loader, execution-only injection, XOR-embedded DLL
- **Persistence** — launchd plist (macOS), Run key / IFEO (Windows), self-delete after injection
- **Propagation** — SCAN → BRUTE → DEPLOY lateral movement over SSH/SMB, scoped to the Docker bridge subnet
- **Transports** — raw TCP with malleable C2 framing, or TLS 1.3 + HTTP/2 with a Chrome 120+ fingerprint

### Server

- **Qt6 GUI** — live agent cards, telemetry, keylog, intelligence, injection, media, and propagation panels
- **Dual event loop** — TCP (malleable framing) + HTTP/2 (nghttp2), single process
- **PostgreSQL 16 storage** — agents, telemetry, keylogs, loot (BYTEA), extracted intelligence
- **Real-time forensics** — RFC-compliant email/phone extraction, Luhn card validation, chronological backspace-filtered keylog reconstruction

### Dropper (wrapper)

- Build-time embedding of the agent + decoy PDF via `bin2header.py`
- PDF-masquerade packaging (`.app` bundle on macOS, `invoice.pdf.exe` double-extension on Windows)
- **Custom PE packer** — LZ4 + per-build XOR section encryption, TLS-callback decryptor stub, anti-debug, PEB-walk API resolution, reloc fixups (Windows)
- Optional Authenticode signing via `signtool` (`INFERNO_CODE_SIGN=ON`)

---

## Architecture

```
                 ┌────────────────────────────────────────────────┐
                 │            C2 Server (Qt6 GUI)                 │
                 │  ┌───────────┐  ┌───────────────────────────┐  │
                 │  │  TCP loop │  │  HTTP/2 (nghttp2) :443    │  │
                 │  └───────────┘  └───────────────────────────┘  │
                 │           │             │                      │
                 │      AES-256-GCM + malleable C2 framing        │
                 │           │             │                      │
                 │  ┌─────────────────────────────────────────┐  │
                 │  │  PostgreSQL 16  ·  Analysis / Intel      │  │
                 │  └─────────────────────────────────────────┘  │
                 └───────────────┬────────────────────────────────┘
                                 │  TCP 4242 (TLS + HTTP/2)
                    ┌────────────┴────────────┐
                    ▼                         ▼
        ┌─────────────────────┐    ┌──────────────────────────┐
        │  Agent (standalone) │    │  Injected agent (dylib / │
        │  wrapper dropper    │    │  reflective DLL)         │
        │  keylog · shell ·   │    │  inherits host TCC /     │
        │  capture · inject · │    │  session trust           │
        │  propagate          │    └──────────────────────────┘
        └─────────────────────┘
```

- **Transport** `common/` → `inferno_common` static lib (Socket, Packet, CryptoContext, TlsTransport, C2Transport)
- **Protocol** — binary, structured, documented RFC-style (see `docs/PROTOCOL.md`)

---

## Tech Stack

| Layer | Technology |
|---|---|
| Language | C++17 (`-Wall -Wextra -Wpedantic -Werror` / MSVC `/W4 /WX`) |
| Build | CMake ≥ 3.15, Ninja / MSBuild |
| GUI | Qt6 (Widgets, Gui, Sql) |
| Database | PostgreSQL 16 |
| Crypto | OpenSSL 3 (AES-256-GCM, TLS 1.3) |
| HTTP/2 | nghttp2 (optional, `INFERNO_HAVE_NGHTTP2`) |
| Packaging | Python3, LZ4, NASM, `signtool` |
| CI | GitHub Actions (Linux / macOS / Windows matrix) |

---

## Repository Layout

```
├── client/          # Agent: FSM, subsystems, injectors, capture, propagation
├── server/          # C2 server: network loop, Qt6 UI, database, analysis
├── common/          # Shared lib: Socket, Packet, Crypto, TLS, C2 framing
├── wrapper/         # Dropper: PDF-disguise packaging, bin2header embedding
├── packer/          # PE packer: LZ4+XOR encryption, TLS-callback stub, ASM
├── tests/           # Unit, integration, and end-to-end test binaries
├── docs/            # Architecture, protocol, build/CI, stealth, media, roadmap
├── scripts/         # Tooling (e.g. test certificate generation)
├── secrets/         # Local dev certificates (gitignored)
├── CMakeLists.txt   # Single root build definition
└── docker-compose.yml  # PostgreSQL 16 for local development
```

---

## Getting Started

### Prerequisites

- CMake ≥ 3.15, a C++17 compiler (GCC/Clang/MSVC)
- **Qt6** (Core, Widgets, Gui, Sql)
- **OpenSSL 3**
- **PostgreSQL 16** (local or via Docker)
- *Optional:* **nghttp2** (`brew install nghttp2` / `apt install libnghttp2-dev`) for HTTP/2 transport
- *Optional (packer):* Python3 + `lz4`, NASM, Windows SDK `signtool`

### 1. Configure the database

```bash
cp .env.example .env   # then set INFERNO_DB_PASSWORD
docker compose up -d   # PostgreSQL 16
```

### 2. Build

```bash
cmake -B build -S .
cmake --build build
```

Key targets:

```bash
cmake --build build --target inferno_server   # C2 server + GUI
cmake --build build --target inferno_client   # standalone agent
cmake --build build --target inferno_wrapper  # PDF-disguised dropper
cmake --build build --target inferno_tests    # full TDD suite
```

### 3. Run (lab only)

```bash
# Terminal 1 — server (default port 4242)
./build/inferno_server

# Terminal 2 — agent pointing at the server
./build/inferno_client 127.0.0.1 4242
```

Transport selection (HTTP/2 vs TCP) is controlled via the environment — see `.env.example`.

---

## Tests & CI

A TDD suite runs locally before every commit via a pre-commit hook, and in CI across
all three platforms.

```bash
ctest --test-dir build                # all registered tests
INFERNO_TESTING=1 ./build/inferno_tests   # full suite (needs PostgreSQL)
```

Coverage includes: socket + end-to-end connectivity, packet serialization/endianness,
malleable framing, shell executor, keylogger lifecycle, database persistence, Luhn +
regex analysis, process profiler, TCC grant packets, injection round-trips, HTTP/2
transport, and self-delete behavior.

GitHub Actions matrix: `ubuntu-latest` (GCC), `macos-latest` (Apple Clang),
`windows-latest` (MSVC + Qt 6.7.3), plus a release-only signing job that produces a
signed `invoice.pdf.exe`.

---

## Protocol

The wire protocol is binary and extensible, carried over AES-256-GCM-encrypted
sessions with malleable framing (no static magic bytes). Core opcodes include:

| Opcode | Direction | Purpose |
|---|---|---|
| `HELLO` | Agent → Server | Registration + handshake |
| `SYS_REQ_INFO` | Server → Agent | System / process enumeration |
| `SHELL_EXEC` | Server → Agent | Remote command execution |
| `KEYLOG_*` | Server ↔ Agent | Keylogger control + data exfiltration |
| `SCREENSHOT_REQ` / `CAMERA_REQ` | Server → Agent | Media capture |
| `INJECT` / `INJECT_RES` | Server ↔ Agent | Process injection control |
| `TCC_GRANT` / `TCC_GRANT_RES` | Server ↔ Agent | macOS TCC permission grant |
| `PROPAGATE` / `PROPAGATE_RES` | Server ↔ Agent | Lateral movement (SCAN/BRUTE/DEPLOY) |

See [`docs/PROTOCOL.md`](docs/PROTOCOL.md) and [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md).

---

## Documentation

| Document | Contents |
|---|---|
| [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) | System architecture, component diagram, data flow |
| [`docs/PROTOCOL.md`](docs/PROTOCOL.md) | Wire protocol reference (RFC-style) |
| [`docs/BUILD_AND_CI.md`](docs/BUILD_AND_CI.md) | Build system, targets, CI/CD pipeline |
| [`docs/PROPAGATION.md`](docs/PROPAGATION.md) | Lateral movement subsystem |
| [`docs/MEDIA_CAPTURE.md`](docs/MEDIA_CAPTURE.md) | Screen / camera capture |
| [`docs/STEALTH_WINDOWS.md`](docs/STEALTH_WINDOWS.md) · [`STEALTH_MACOS.md`](docs/STEALTH_MACOS.md) | Evasion details |
| [`docs/HTTP2_TRANSPORT.md`](docs/HTTP2_TRANSPORT.md) | TLS 1.3 + HTTP/2 beaconing |
| [`docs/ROADMAP_FORWARD.md`](docs/ROADMAP_FORWARD.md) | Evasion-first development roadmap + 2026 audit |
| [`PROJECT.md`](PROJECT.md) | Original nine-circle project brief (French) |

---

## Roadmap

The current active workstream is **Phase 3 — custom PE/Mach-O packer**, which gates
downstream transport evasion, injection hardening, and evasive propagation. The full
evasion-first roadmap, dependency graph, and the 2026 audit with recovery plans are in
[`docs/ROADMAP_FORWARD.md`](docs/ROADMAP_FORWARD.md).

---

## License

This project is provided for **educational and authorized security research purposes
only**. Use it responsibly, within authorized environments, and in compliance with all
applicable laws.
