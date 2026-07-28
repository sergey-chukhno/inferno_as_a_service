# Stealth & Evasion Audit: Windows

## Overview

All Windows-specific stealth and evasion features implemented across the wrapper, agent, and injector components.

---

## 1. Wrapper / Dropper Stealth

### 1.1 Disguised Executable (Double Extension)

The wrapper binary masquerades as a PDF document. The build system assigns it a PDF icon via `.rc` resource file. On Windows where known extensions are hidden by default, the user sees `invoice.pdf` with a matching icon.

```
invoice.pdf.exe  ← real filename
└── PDF icon ───→ user sees "invoice.pdf"
```

**Source**: `wrapper/resources/resource.rc`, `wrapper/resources/gen_ico.py`

### 1.2 Discreet Install Path

The agent is extracted to a path mimicking Microsoft Edge:

```
%LOCALAPPDATA%\Microsoft\Edge\Application\114.0.1823.58\msedge.exe
      ↑ real Edge directory tree         ↑ random version     ↑ plausible name
```

The version number is randomly generated to match real Edge version patterns (e.g., `major.minor.build.patch`).

**Source**: `wrapper/src/main.cpp:58-82` (`installPath()`)

### 1.3 XOR-Encrypted Binary Embedding

The agent binary and shim are XOR-encrypted at build time by `bin2header.py`, embedded as ciphertext arrays. The wrapper decrypts at runtime before writing to disk.

```
Build Time:
  agent.exe ──▶ bin2header.py ──▶ XOR(key) ──▶ agent_binary.h (ciphertext)

Runtime:
  wrapper decrypts: data[i] ^= XOR_KEY[i % XOR_KEY_LEN]
  writes decrypted agent to installPath()
```

**Source**: `wrapper/bin2header.py`, `wrapper/src/main.cpp:50-55` (`decryptInPlace()`), `wrapper/src/main.cpp:189-225` (`extractAgent()`)

### 1.4 Compile-Time String Obfuscation

All sensitive strings (paths, IPs, API names) are XOR-obfuscated at compile time via the `Unlit<N>` constexpr template. Ciphertext lives in `.rdata`, deobfuscated on first `get()` call.

```
UNLIT("C:\\path\\to\\edge.exe")
  ──▶ Unlit<N> struct with compile-time XOR
  ──▶ .rdata stores ciphertext
  ──▶ .get() returns plaintext at runtime
```

**Source**: `wrapper/include/unlit.hpp`

### 1.5 Execution Jitter

A random 5-15 second delay between file extraction and process spawn breaks write-then-execute heuristics used by Windows Defender / AV.

```
extractAgent() ──▶ Sleep(rand(5..15) * 1000) ──▶ runAgent()
```

**Source**: `wrapper/src/main.cpp:574-585`

### 1.6 Console Hiding

The wrapper launches the agent with `CREATE_NO_WINDOW | DETACHED_PROCESS` flags, ensuring no console window appears.

**Source**: `wrapper/src/main.cpp:237-238`

### 1.7 Self-Deletion

After successful extraction and launch, the wrapper spawns a detached batch script that waits 3 seconds then deletes the wrapper binary and itself.

```
┌──────────────┐     ┌──────────────────┐     ┌──────────────┐
│  Wrapper     │────▶│  del_inferno.bat │────▶│  Self-destruct │
│  extracts    │     │  ping 4s delay   │     │  del wrapper   │
│  agent       │     │                   │     │  del bat       │
└──────────────┘     └──────────────────┘     └──────────────┘
```

**Source**: `wrapper/src/main.cpp:324-348` (`selfDelete()`)

---

## 2. Agent Stealth

### 2.1 Console Hiding (Runtime)

The agent calls `FreeConsole()` at startup to detach from any parent console, running silently in the background.

```
main() ──▶ FreeConsole() ──▶ no console window
```

**Source**: `client/src/main.cpp:25`

### 2.2 Persistence — Registry Run Key

The agent installs itself into `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` for auto-start on user login.

```
HKCU\...\Run
  └── InfernoAgent = "\"C:\...\msedge.exe\" 127.0.0.1 4242"
```

**Source**: `client/src/Agent.cpp:867-877` (`installPersistence()`)

### 2.3 Persistence — IFEO Debugger (Injected Agent)

For injected agents, persistence uses Image File Execution Options (IFEO). When the target process (e.g., `explorer.exe`) is launched, Windows invokes the re-injector instead.

```
HKLM\...\Image File Execution Options\explorer.exe
  └── Debugger = "\"C:\...\edge_updater.exe\" --reinject"
```

The re-injector:
1. Reads its `.cfg` config (target, DLL path, server IP/port)
2. Injects the agent DLL into the target
3. Exits

**Source**: `client/src/Agent.cpp:1161-1221` (`persistInjectedAgent()` Windows)

### 2.4 Reconnect Backoff with Jitter

Exponential backoff from 1s to 300s (5 min) with ±30% jitter to avoid predictable reconnection patterns.

```
delay = min(delay * 2, 300)
jitter = delay ± rand(0..delay*0.3)
sleep(jitter)
```

**Source**: `client/src/Agent.cpp:157-176`

### 2.5 Shell Output Chunk Jitter

Command output chunks (4096 bytes) are interleaved with 50-250ms random delays to avoid signatured throughput patterns.

**Source**: `client/src/Agent.cpp:773-786`

### 2.6 Keylogger Jitter Thread

Keystroke data is accumulated in a buffer and piggybacked on PONG responses with timing jitter, avoiding a periodic fixed-rate exfiltration pattern.

**Source**: `client/src/Agent.cpp` (jitter thread)

---

## 3. Injection Stealth

### 3.1 Three-Tier Injection Chain

The Windows injector uses a fallback chain that progresses from the most stealthy to the most detectable technique:

```
Tier 1: Reflective DLL Loader (fileless, no PEB entry)
  │  Success? ──▶ Yes → Done
  ▼  No
Tier 2: Execution-Only (no VirtualAllocEx/WriteProcessMemory)
  │  Success? ──▶ Yes → Done
  ▼  No
Tier 3: NT API (NtOpenProcess → NtAllocateVirtualMemory → ...)
       ──▶ Always works
```

**Source**: `client/src/WindowsInjector.cpp`

### 3.2 Reflective DLL Loader (Tier 1)

A full PE mapper that loads the DLL entirely from memory without calling `LoadLibrary`, leaving no file artifact and no entry in the PEB module list.

```
┌───────────────────────────────────────────────────────────────┐
│                    Reflective Loader Pipeline                  │
│                                                               │
│  XOR-encrypted DLL bytes                                      │
│       │                                                       │
│       ▼                                                       │
│  decryptEmbeddedDll() ──▶ raw PE in memory                    │
│       │                                                       │
│       ▼                                                       │
│  NtAllocateVirtualMemory (target process)                     │
│       │                                                       │
│       ▼                                                       │
│  mapPESections() ──▶ Write headers + sections to target       │
│       │                                                       │
│       ▼                                                       │
│  resolveImports() ──▶ LoadLibrary/GetProcAddress from agent    │
│       │                                                       │
│       ▼                                                       │
│  applyRelocations() ──▶ Read delta, patch from agent memory   │
│       │                                                       │
│       ▼                                                       │
│  Write 35-byte shellcode ──▶ NtCreateThreadEx(shellcode)      │
│       │                                                       │
│       ▼                                                       │
│  Shellcode calls DllMain(DLL_PROCESS_ATTACH)                  │
└───────────────────────────────────────────────────────────────┘
```

**Key evasion properties**:
- No DLL file on disk
- No PEB entry (not visible in `CreateToolhelp32Snapshot` / `EnumProcessModules`)
- No `LoadLibrary` call

**Source**: `client/src/ReflectiveLoader.cpp`, `client/src/ReflectiveLdrShellcode.asm`

### 3.3 Execution-Only Injection (Tier 2)

Finds an existing `"0\0"` string in `ntdll.dll`'s `.rdata` section. Since ntdll is mapped at the same address in every process, the pointer is valid in the target. No `VirtualAllocEx` or `WriteProcessMemory` needed — just `NtCreateThreadEx(LoadLibraryA, &ntdll_string)`.

```
Requirement: DLL must be named 0.dll to match the existing string.

EDR Signature Reduction:
  ❌ VirtualAllocEx     ── eliminated
  ❌ WriteProcessMemory ── eliminated
  ✅ NtCreateThreadEx   ── still used
  ✅ LoadLibraryA       ── still used
```

**Source**: `client/src/WindowsInjector.cpp:288-392` (`injectExecutionOnly()`)

### 3.4 NT API Injection (Tier 3)

All Win32 APIs replaced with NT API equivalents resolved at runtime from `ntdll.dll`. No static imports — reduces import table footprint and bypasses kernel32.dll userland EDR hooks.

| Win32 API | NT API Replacement | Evasion |
|-----------|-------------------|---------|
| `OpenProcess` | `NtOpenProcess` | Bypass EDR hook on kernel32 |
| `VirtualAllocEx` | `NtAllocateVirtualMemory` | Same |
| `WriteProcessMemory` | `NtWriteVirtualMemory` | Same |
| `CreateRemoteThread` | `NtCreateThreadEx` | Same |
| `CloseHandle` | `NtClose` | Same |
| `VirtualFreeEx` | `NtFreeVirtualMemory` | Same |

**Source**: `client/src/NtApi.cpp`, `client/src/NtApi.hpp`

### 3.5 DLL Embedding (XOR-Encrypted)

The agent DLL is XOR-encrypted and embedded in the injector at build time via `dll2header.py`. Decrypted at runtime, used by reflective loader or extracted to disk as last resort.

```
Build:
  inferno_agent.dll ──▶ dll2header.py ──▶ embedded_dll.h (XOR ciphertext)

Runtime:
  decryptEmbeddedDll() ──▶ PE bytes → reflective loader
  extractEmbeddedDllTo() ──▶ disk (fallback for LoadLibraryA tiers)
```

**Source**: `client/include/EmbeddedDll.hpp`, `client/dll2header.py`

### 3.6 PEB Environment Variable Injection

The reflective loader patches the target process's PEB Environment block to inject `INFERNO_SERVER_IP` and `INFERNO_SERVER_PORT` without creating a new environment block or using `SetEnvironmentVariable`.

```
NtQueryInformationProcess → read PEB address
ReadProcessMemory → read RTL_USER_PROCESS_PARAMETERS
WriteProcessMemory → append env vars to Environment
```

**Source**: `client/src/ReflectiveLoader.cpp` (`setTargetEnv()`)

---

## 4. Media Capture Stealth

### 4.1 Screenshot — Idle Gate

Uses `GetLastInputInfo()` to skip capture if the user has been idle >5 minutes. Avoids capturing blank lock screens and reduces traffic.

```
GetLastInputInfo() ──▶ GetTickCount()
if (now - last_input > 300000) → skip capture
```

**Source**: `client/src/ScreenCapture.cpp:303-311`

### 4.2 Screenshot — Dual Capture Method

Tries DXGI (`IDXGIOutputDuplication`) first, falls back to GDI (`BitBlt`). DXGI is a legitimate D3D call used by screen-sharing apps — blends into normal GPU activity.

### 4.3 Camera — Browser Process Gate

Camera capture only triggers when the host process is a known browser (Chrome, Edge, Firefox, Opera, Brave, Vivaldi). This avoids the tell-tale webcam LED when the user isn't on a video call.

```
isBrowser = check exe name against known browsers
if (!isBrowser) → skip camera capture
```

**Source**: `client/src/CameraCapture.cpp`

### 4.4 Memory-Only Pipeline

Both screenshot and camera capture are entirely memory-based: GPU → RAM → JPEG encode → encrypt → send. Never touches disk.

---

## 5. Transport Stealth

### 5.1 Malleable C2 Framing

After greeting exchange, all packets use malleable framing with 3 rotating header layout variants. No static magic bytes (`0xDEADBEEF`) for signature-based detection.

```
On the wire, every packet looks different:
  Packet 1: Variant A layout
  Packet 2: Variant B layout
  Packet 3: Variant C layout
  Packet 4: Variant A (repeating cycle)
```

Each variant has a different byte layout and is XOR-masked with a per-packet key derived from `HMAC-SHA256(session_key, counter)`.

**Source**: `common/src/Packet.cpp` (malleable section)

### 5.2 AES-256-GCM Per-Packet Encryption

Every packet payload is encrypted with AES-256-GCM with a 12-byte random IV. Opcode is authenticated via GCM AAD — tampering causes decryption failure.

---

## Feature Matrix

| Feature | File | Lines | Detection Risk |
|---------|------|-------|----------------|
| Double extension disguise | `wrapper/resources/resource.rc` | ~10 | Low (user visibility) |
| Edge mimic install path | `wrapper/src/main.cpp:58-82` | 25 | Medium (known malware path) |
| XOR-encrypted binary | `wrapper/bin2header.py` | ~50 | Low (custom encryption) |
| String obfuscation (Unlit) | `wrapper/include/unlit.hpp` | ~60 | Low (compile-time) |
| Execution jitter | `wrapper/src/main.cpp:574-585` | 12 | Low (timing anomaly) |
| Console hiding | `client/src/main.cpp:25` | 1 | Low (one Win32 call) |
| Registry Run persistence | `client/src/Agent.cpp:867-877` | 11 | Medium (common AV detection) |
| IFEO persistence | `client/src/Agent.cpp:1208-1220` | 13 | Medium (IFEO monitored) |
| Reconnect backoff | `client/src/Agent.cpp:157-176` | 20 | Low |
| Reflective DLL loader | `client/src/ReflectiveLoader.cpp` | ~300 | Very Low (fileless) |
| Execution-only injection | `client/src/WindowsInjector.cpp:288-392` | 105 | Low (no alloc/write) |
| NT API injection | `client/src/NtApi.cpp` | ~80 | Medium (NT API monitored) |
| PEB env var injection | `client/src/ReflectiveLoader.cpp` | ~50 | Low (no new block) |
| DLL embedding | `client/dll2header.py` | ~40 | Low |
| Screenshot idle gate | `client/src/ScreenCapture.cpp:303-311` | 9 | Low |
| Camera browser gate | `client/src/CameraCapture.cpp` | ~30 | Low |
| Shell chunk jitter | `client/src/Agent.cpp:773-786` | 14 | Low |
| Self-delete | `client/src/Agent.cpp:679-728` | 50 | Low (post-execution) |
| Malleable C2 framing | `common/src/Packet.cpp` | ~200 | Very Low (no static sig) |
| AES-256-GCM | `common/src/CryptoContext.cpp` | ~150 | Very Low (strong crypto) |
