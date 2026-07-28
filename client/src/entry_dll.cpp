#include "../include/Agent.hpp"
#include "../include/entry_dylib.hpp"
#include "../../common/include/CryptoContext.hpp"
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <atomic>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace inferno { namespace agent {

#ifdef INFERNO_TESTING
static bool& constructorRan() {
    static bool ran = false;
    return ran;
}
bool didAgentConstructorRun() { return constructorRan(); }
#endif

namespace {
    std::thread g_agent_thread;
    std::atomic<bool> g_shutdown{false};
}

bool isDylibShuttingDown() {
    return g_shutdown.load();
}

}} // namespace inferno::agent

#if defined(INFERNO_DLL) || defined(INFERNO_TESTING)

#ifdef _WIN32
#define EXPORT_SYMBOL __declspec(dllexport)
#else
#define EXPORT_SYMBOL
#endif

extern "C" {
    EXPORT_SYMBOL int inferno_agent_entry_ran = 0;
}

static void agentThreadFunc() {
    inferno_agent_entry_ran = 1;
#ifdef INFERNO_TESTING
    inferno::agent::constructorRan() = true;
    return;
#else
    inferno::CryptoContext::instance().initDefault();

    const char* env_ip = ::getenv("INFERNO_SERVER_IP");
    const char* env_port = ::getenv("INFERNO_SERVER_PORT");
    const char* env_transport = ::getenv("INFERNO_TRANSPORT");
    std::string ip = env_ip ? env_ip : "127.0.0.1";
    uint16_t port = 4242;
    if (env_port && *env_port) {
        char* end = nullptr;
        errno = 0;
        long parsed = std::strtol(env_port, &end, 10);
        if (errno == 0 && end && *end == '\0' && parsed >= 1 && parsed <= 65535) {
            port = static_cast<uint16_t>(parsed);
        }
    }
    inferno::TransportType transport_type = inferno::TransportType::TCP;
    if (env_transport && std::strcmp(env_transport, "HTTP2") == 0) {
        transport_type = inferno::TransportType::HTTP2;
    }

    inferno::Agent agent(ip, port, "", transport_type);
    agent.run();
#endif
}

BOOL WINAPI DllMain(HINSTANCE, DWORD fdwReason, LPVOID) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        inferno::agent::g_agent_thread = std::thread(agentThreadFunc);
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        inferno::agent::g_shutdown.store(true);
        if (inferno::agent::g_agent_thread.joinable()) {
            inferno::agent::g_agent_thread.join();
        }
    }
    return TRUE;
}

#endif
