# Testing Strategy

## 1. Overview

The project uses a **custom TDD harness** — not Catch2, Google Test, or any third-party framework. Tests are plain `void test_*()` functions called sequentially from a central `main()`. Assertions use standard `assert()` or `std::exit(1)` with `[FAIL]` / `[PASS]` stdout markers.

### 1.1 Test Infrastructure

| Aspect | Implementation |
|---|---|
| **Framework** | Custom — `void test_*()` functions in `main_test.cpp` |
| **Assertions** | `assert()` + `std::exit(1)` with `[FAIL]`/`[PASS]` stdout |
| **Standalone binaries** | 5 test files with their own `main()` |
| **Shell test scripts** | 4 bash scripts orchestrating server + agent processes |
| **Database** | Real PostgreSQL 16 connection (requires running instance) |
| **Network** | Real loopback TCP on ephemeral ports |
| **Platform gating** | `#ifdef __APPLE__`, `#ifdef _WIN32`, `#ifdef __linux__` |
| **Testing-only APIs** | Gated by `#define INFERNO_TESTING` |
| **Crypto** | `CryptoContext::instance().initDefault()` — AES-256-GCM |

### 1.2 Test Execution

```bash
# Run the main test suite
./build/inferno_tests

# Run standalone test binaries
./build/inferno_malleable_test
./build/inferno_socket_integration_test
./build/inferno_http2_transport_test
./build/inferno_inject_e2e_macos_test
./build/inferno_macos_capture_test

# Run shell-based integration tests
bash tests/handshake_system_info_test.sh
bash tests/remote_shell_test.sh
bash tests/keylogger_test.sh
bash tests/process_list_test.sh

# Run via CTest
ctest --test-dir build
```

### 1.3 Required Environment

```bash
# Required for most tests (disables hardware-specific code paths)
export INFERNO_TESTING=1

# Required for database tests
export INFERNO_DB_HOST=localhost
export INFERNO_DB_PORT=5432
export INFERNO_DB_NAME=inferno_db
export INFERNO_DB_USER=operator
export INFERNO_DB_PASSWORD=password

# Required on Linux for headless Qt
export QT_PLUGIN_PATH=/usr/lib/x86_64-linux-gnu/qt6/plugins
```

---

## 2. Test Suite Architecture

### 2.1 Main Test Harness (`tests/main_test.cpp`)

The central test runner. It:

1. Registers a Qt message handler to redirect Qt messages to `std::cerr`
2. Creates a `QCoreApplication` instance (required by Qt components)
3. Calls `CryptoContext::instance().initDefault()` once at startup
4. Calls ~60+ test functions in sequence
5. Each function prints `[PASS]` on success or calls `exit(1)` on failure

```cpp
int main() {
    qInstallMessageHandler(qtMessageOutput);
    QCoreApplication app(argc, argv);
    CryptoContext::instance().initDefault();

    std::fprintf(stdout, "=== Inferno TDD Suite ===\n");

    test_socket_creation();
    test_end_to_end_connection();
    test_server_constructors();
    // ... 60+ more test functions ...

    std::fprintf(stdout, "=========================\n");
    return 0;
}
```

### 2.2 Standalone Test Binaries

| Binary | Source | Test Area | Own main() |
|---|---|---|---|
| `inferno_malleable_test` | `tests/malleable_packet_test.cpp` | Malleable C2 framing | Yes |
| `inferno_socket_integration_test` | `tests/socket_integration_test.cpp` | Socket + greeting exchange | Yes |
| `inferno_http2_transport_test` | `tests/http2_transport_test.cpp` | HTTP/2 transport | Yes |
| `inferno_inject_e2e_macos_test` | `tests/inject_e2e_macos_test.cpp` | macOS E2E dylib injection | Yes |
| `inferno_macos_capture_test` | `tests/macos_capture_test.mm` | macOS screenshot capture | Yes |

### 2.3 CTest Registration

```cmake
enable_testing()

add_test(NAME CoreNetworkingTests COMMAND inferno_tests)
add_test(NAME MalleablePacket COMMAND inferno_malleable_test)
add_test(NAME SocketIntegration COMMAND inferno_socket_integration_test)
set_tests_properties(SocketIntegration PROPERTIES TIMEOUT 30)

if(NGHTTP2_FOUND)
    add_test(NAME Http2Transport COMMAND inferno_http2_transport_test)
endif()

if(APPLE)
    add_test(NAME InjectE2EmacOS COMMAND inferno_inject_e2e_macos_test)
    add_test(NAME MacOSCapture COMMAND inferno_macos_capture_test)
endif()
```

---

## 3. Test Categories

### 3.1 Socket Tests (`tests/socket_test.cpp`)

| Test | What it verifies |
|---|---|
| `test_socket_creation` | Default socket has `fd == -1`, `isValid() == false` |
| `test_end_to_end_connection` | Bind → listen → connect → accept loopback round-trip |

Uses real loopback TCP connections on ephemeral ports. 9 assertions total.

### 3.2 Packet Tests (`tests/packet_test.cpp`)

| Test | What it verifies |
|---|---|
| `test_packet_serialization` | Packet serialises to correct wire size, opcode/payload preserved |
| `test_packet_deserialization` | Serialised packet round-trips via `Packet::deserialize()` |
| `test_packet_endianness` | Magic bytes `0xDEADBEEF` at offsets 0-3, opcode in big-endian |
| `test_packet_size_limit` | 1 GB payload claim is rejected (returns `nullopt`) |
| `test_fragmented_deserialization` | 3-part fragmented accumulation reassembles correctly |
| `test_empty_payload_encrypt_decrypt` | Empty string payload round-trips with correct opcode |
| `test_inject_packet_roundtrip` | `INJECT` opcode with app path round-trips |
| `test_inject_res_packet_roundtrip` | `INJECT_RES` opcode with result string round-trips |

### 3.3 Malleable Packet Tests (`tests/malleable_packet_test.cpp`)

| Test | What it verifies |
|---|---|
| `test_hmac_consistency` | Same key+data produces same HMAC, different counter produces different HMAC |
| `test_malleable_header_only_roundtrip` | 30 counters — PING with empty payload round-trips |
| `test_malleable_all_variants_roundtrip` | 30 counters — PING with payload round-trips across all 3 variants |
| `test_malleable_no_static_magic` | 100 counters — first 4 bytes differ every time (no static signature) |
| `test_malleable_wrong_key_rejected` | Packet encrypted with key A cannot be decrypted with key B |
| `test_malleable_legacy_fallback` | Legacy-format packet (null session key) still deserialises |

### 3.4 Socket Integration Tests (`tests/socket_integration_test.cpp`)

| Test | What it verifies |
|---|---|
| `test_socket_malleable_roundtrip` | Loopback pair with session key — PING payload round-trips |
| `test_socket_malleable_bidirectional` | Server sends PING, client sends PONG — both payloads correct |
| `test_socket_legacy_fallback` | Legacy-format packet over loopback — correct deserialisation |
| `test_socket_malleable_wrong_key` | Different receive key produces `nullopt` |
| `test_session_key_derivation` | DeriveSessionKey is deterministic, different greetings produce different keys |
| `test_greeting_exchange_full` | Full server → 64-byte greeting → client derives matching key → malleable PING round-trips |

### 3.5 Server Tests (`tests/server_test.cpp`)

| Test | What it verifies |
|---|---|
| `test_server_constructors` | Default server not running, port 0. `Server(4243)` has correct port. |
| `test_server_start` | `Server(0)` starts, `isRunning()`, `getPort() > 0`. Port conflict fails. |
| `test_server_disconnect_agent` | Server + client connect → client receives SYS_REQ_INFO → disconnectAgent → client sees EOF |

Uses `QThread` for the server event loop. `QThread::msleep(100)` for timing.

### 3.6 Shell Executor Tests (`tests/shell_test.cpp`)

| Test | What it verifies |
|---|---|
| `test_shell_executor_echo` | `echo hello` returns success with "hello" in output |
| `test_shell_executor_failure` | Non-existent command returns `success == false` with non-empty error |
| `test_shell_executor_stderr_redirect` | `ls /nonexistent` captures stderr via `2>&1` |
| `test_shell_executor_chunk_size` | `static_assert(CHUNK_SIZE == 4096)` |

### 3.7 Keylogger Tests (`tests/keylogger_test.cpp`)

| Test | What it verifies |
|---|---|
| `test_keylogger_init_state` | Initial state: `isRunning() == false`, `dump()` returns empty |
| `test_keylogger_start_stop` | `start()` → `isRunning()` true. `stop()` → `isRunning()` false. |
| `test_keylogger_dump_clears_buffer` | `injectKeystroke("ABC")` → dump returns "ABC" → second dump returns empty |
| `test_keylogger_capacity_limit` | MAX_BUFFER_SIZE + 10 keystrokes → dump size capped at MAX_BUFFER_SIZE |
| `test_keylogger_linux_backend_compiles` | Linux evdev backend compiles and lifecycle works |

Tests 3-4 require `INFERNO_TESTING` compile flag for the `injectKeystroke()` API.

### 3.8 Database Tests (`tests/database_test.cpp`)

| Test | What it verifies |
|---|---|
| `test_db_singleton` | `Inferno_Database::instance().initialize()` connects to PostgreSQL |
| `test_db_agent_registration` | UPSERT: register returns `id > 0`, re-register returns same id |
| `test_db_telemetry_history` | Log telemetry → `getTelemetryHistory()` contains the marker |
| `test_db_keylog_history` | Log keylog → `getKeylogHistory()` contains the marker (SQL JOIN) |
| `test_db_loot_persistence` | Log loot (screenshot with PNG magic bytes) → returns true |
| `test_db_multithreaded_read` | Worker thread reads telemetry history → returns non-empty |

Uses `QUuid` for unique test identifiers. Requires a running PostgreSQL instance with the `inferno_db` schema and a `.env` file.

### 3.9 Analysis Tests (`tests/analysis_test.cpp`)

| Test | What it verifies |
|---|---|
| `test_analysis_luhn_validation` | Valid: `49927398716`, `4111111111111111`, `378282246310005`. Invalid: bad checksum, random digits. |
| `test_analysis_data_extraction` | Email regex, phone validation with false-positive filtering, credit card extraction, password heuristics |
| `test_analysis_db_persistence` | `logIntelligence()` → `getIntelligence()` → substring merging → `clearIntelligence()` |
| `test_analysis_backspace_filtering` | 6 backspace reconstruction cases (leading, trailing, multi, tab-contained, empty) |
| `test_analysis_chronological_keylogs` | 3 fragments → chronological reconstruction → concatenated string |

### 3.10 Process Profiler Tests (`tests/process_profiler_test.cpp`)

| Test | What it verifies |
|---|---|
| `test_process_profiler_snapshot` | `getSnapshot()` returns non-empty list, every entry has a name, at least one PID > 0 |

Real OS process enumeration via `proc_listpids`/`Toolhelp32Snapshot`/`/proc`.

### 3.11 Scanner Tests (`tests/scanner_test.cpp`)

| Test | What it verifies |
|---|---|
| `test_scanner_classification` | `scanApplications()` returns non-empty on macOS/Windows, sorted by score descending |
| `test_scanner_empty_report` | `buildReport({})` returns report with empty candidates |

Real filesystem scanning on macOS/Windows. Returns empty on unsupported platforms.

### 3.12 Injection Tests

| Test | Source | What it verifies |
|---|---|---|
| `test_agent_dylib_loads` | `injector_test.cpp` | `dlopen("libinferno_agent.dylib")` succeeds, constructor ran |
| `test_shim_binary_exists` | `injector_test.cpp` | `inferno_shim` binary exists at `TEST_BINARY_DIR` |
| `test_inject_packet_roundtrip` | `packet_test.cpp` | `INJECT` opcode serialization round-trip |
| `test_inject_res_packet_roundtrip` | `packet_test.cpp` | `INJECT_RES` opcode serialization round-trip |
| `test_inject_e2e` | `inject_e2e_test.cpp` | Server → client SYS_REQ_INFO → SCAN_RESULT → INJECT command → INJECT_RES response |
| `inject_e2e_macos_test` | `inject_e2e_macos_test.cpp` | Real macOS injection into DBeaver.app with dylib copy, codesign, launch, cleanup |

### 3.13 Self-Delete & Persistence Tests (`tests/self_delete_test.cpp`)

| Test | What it verifies |
|---|---|
| `test_self_delete_flag_default_false` | Initial `wasSelfDeleteCalled()` is false |
| `test_self_delete_flag_set_on_call` | `selfDelete()` sets the flag to true |
| `test_self_delete_flag_resets` | `resetSelfDeleteFlag()` clears the flag |
| `test_self_delete_skipped_with_empty_binary_path` | Empty binary path + testing mode = flag still set |
| `test_injected_persistence_macos` (`__APPLE__`) | launchd plist written with correct env vars, temp HOME isolation |
| `test_reinject_config_roundtrip` (`_WIN32`) | Config file write/read round-trip |
| `test_persistence_windows_registry_key` (`_WIN32`) | IFEO Debugger registry key written with correct values |

### 3.14 TCC Grant Tests (`tests/tcc_packet_test.cpp`)

| Test | What it verifies |
|---|---|
| `test_tcc_grant_packet_roundtrip` | `TCC_GRANT` with `com.dbeaver.DBeaver` bundle ID round-trips |
| `test_tcc_grant_res_packet_roundtrip` | `TCC_GRANT_RES` with `com.dbeaver.DBeaver|1` round-trips |

### 3.15 HTTP/2 Transport Tests (`tests/http2_transport_test.cpp`)

| Test | What it verifies |
|---|---|
| `test_transport_type_enum` | `TCP == 0`, `HTTP2 == 1` |
| `test_tcp_transport_interface` | Socket default state, `type() == TCP` |
| `test_packet_regression` | Legacy packet serialization with raw byte payload |
| `test_tls_transport_default_state` | TlsTransport not connected, `isAlpnH2() == false`, `type() == HTTP2` |
| `test_tls_fingerprint_ciphers` | Chrome 120+ cipher order |
| `test_tls_fingerprint_groups` | Chrome 120+ supported groups (`X25519:P-256:P-384`) |
| `test_tls_fingerprint_sigalgs` | Chrome 120+ signature algorithms |
| `test_http2_client_default_state` | Http2Client not connected, `type() == HTTP2` |
| `test_http2_client_connect_failure` | Connecting to unreachable host returns false |
| `test_tls_certificate_validation` | TlsTransport context exists |
| `test_tls_alpn_negotiation` | ALPN contains "h2" and "http/1.1", total length 12 |
| `test_http2_settings_values` | Chrome 120+ SETTINGS: 6 entries with specific values |
| `test_http2_data_frame_payload` | `client.send()` returns -1 when not connected |
| `test_http2_roundtrip` | SKIP — "Requires live server fixture with trusted cert chain" |

### 3.16 macOS Capture Tests (`tests/macos_capture_test.mm`)

| Test | What it verifies |
|---|---|
| `test_cgimage_to_jpeg` | 8×8 synthetic red bitmap → JPEG via NSBitmapImageRep → non-empty → SOI marker `0xFF 0xD8` |
| `test_cgdisplay_create_image_resolved` | `dlsym(RTLD_DEFAULT, "CGDisplayCreateImage")` resolves at runtime |

### 3.17 Shell Integration Test Scripts

| Script | What it tests | How |
|---|---|---|
| `tests/handshake_system_info_test.sh` | Identity handshake (Circle 3) | Start server + agent, grep for "Specs: Host:" |
| `tests/remote_shell_test.sh` | Remote shell execution (Circle 3) | `INFERNO_BOOTSTRAP_CMD="whoami"`, grep for "Shell command...completed" |
| `tests/keylogger_test.sh` | Keylogger engine (Circle 3) | Two-stage: unit tests first, then grep for "KEYLOGGER DUMP" |
| `tests/process_list_test.sh` | Paged process list discovery | grep for "Discovery Complete" |

---

## 4. Platform-Specific Test Coverage

```
                              macOS    Windows    Linux
Socket creation                 ✅       ✅        ✅
Packet serialization            ✅       ✅        ✅
Malleable C2 framing            ✅       ✅        ✅
Server lifecycle                ✅       ✅        ✅
Shell execution                 ✅       ✅        ✅
Keylogger                       ✅       ✅        ✅
Database (Pg + SQLite)          ✅       ✅        ✅
Analysis (Luhn, regex, etc)     ✅       ✅        ✅
Process profiler                ✅       ✅        ✅
Application scanner             ✅       ✅        ⬜
Dylib/DLL injection             ✅       ✅        ⬜
Self-delete                     ✅       ✅        ✅
launchd persistence             ✅       ⬜        ⬜
Registry IFEO persistence       ⬜       ✅        ⬜
Desktop screenshot              ✅       stub      stub
Camera capture                  ⬜       ✅        ⬜
Reflective DLL loader           ⬜       ✅        ⬜
NT API                          ⬜       ✅        ⬜
HTTP/2 transport                ✅       ✅        ✅
TCC grant packets               ✅       ⬜        ⬜
Embedded DLL decryption         ⬜       ✅        ⬜
```

---

## 5. Testing-Only API Surface

When compiled with `INFERNO_TESTING`, additional testing APIs become available:

```cpp
void KeyLogger::injectKeystroke(char c);        // Bypasses CGEventTap, injects directly
void Agent::resetSelfDeleteFlag();               // Resets static flag between tests
bool Agent::wasSelfDeleteCalled();               // Checks if selfDelete() was invoked
```

These are guarded by `#ifdef INFERNO_TESTING` and are not present in release builds.

---

## 6. CI Integration

The pre-commit CI hook runs the full test suite:

```bash
=== Running Local Inferno CI ===
ninja: Entering directory `build'
...
=== Inferno TDD Suite ===
[PASS] test_socket_creation
[PASS] test_end_to_end_connection
...
[OK] Inferno built and tested successfully. Allowing commit.
```

The hook:
1. Incrementally builds all targets via Ninja
2. Runs `./build/inferno_tests` (the main suite)
3. If any `[FAIL]` or non-zero exit code, blocks the commit

CI jobs also run the test suite with the full environment:
- **Linux**: PostgreSQL 16 Docker service container + `inferno_tests`
- **macOS**: PostgreSQL 16 via Homebrew + `inferno_tests`
- **Windows**: `inferno_tests.exe` (no PostgreSQL service)

---

## 7. Test Output Format

```
=== Inferno TDD Suite ===
[PASS] test_socket_creation
[PASS] test_end_to_end_connection
[PASS] test_server_constructors
[PASS] test_server_start
...
[PASS] test_scanner_empty_report
[PASS] test_inject_packet_roundtrip
[PASS] test_inject_res_packet_roundtrip
[PASS] test_inject_e2e
=========================

[OK] Inferno built and tested successfully. Allowing commit.
```

Standalone binaries use a similar format:

```
[TEST] test_hmac_consistency...
[TEST] test_malleable_header_only_roundtrip...
PASS: test_malleable_all_variants_roundtrip
```

---

## 8. Test Data and Isolation

- **Database tests**: Use `QUuid::createUuid().toString()` to generate unique agent UUIDs per run, avoiding collisions between parallel test executions.
- **Network tests**: Bind to port `0` (OS-assigned ephemeral) to avoid port conflicts.
- **macOS persistence tests**: Set `HOME` to `/tmp/inferno_test_home_PID` to avoid modifying real user LaunchAgents.
- **Keylogger tests**: Use `injectKeystroke()` API to avoid requiring Accessibility permissions.
- **Injection E2E tests**: Validate packet round-trip only; actual injection is stub-returned in testing mode.
- **macOS E2E injection**: Requires DBeaver.app installed; skips gracefully if absent.
