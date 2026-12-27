/*
 * main.cpp
 *
 * Application entry point for medulla-oled-mcp. Reads configuration from
 * environment variables, initializes libcurl globally, creates the Reflex
 * HTTP client, and starts the MCP HTTP server.
 */
#include "mcp_server.hpp"
#include "reflex_client.hpp"

#include <curl/curl.h>

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

/*
 * Read an environment variable by `name`. Returns `fallback` if the variable
 * is unset or empty.
 */
std::string get_env_or(const char* name, const std::string& fallback) {
    const char* val = std::getenv(name);
    if (!val || *val == '\0') {
        return fallback;
    }
    return std::string(val);
}

/*
 * Read a TCP port number from environment variable `name`. Returns `fallback`
 * if the variable is unset, empty, not a valid integer, or outside 1..65535.
 */
int get_env_port(const char* name, int fallback) {
    const char* val = std::getenv(name);
    if (!val || *val == '\0') {
        return fallback;
    }
    try {
        int port = std::stoi(val);
        if (port <= 0 || port > 65535) {
            return fallback;
        }
        return port;
    } catch (...) {
        return fallback;
    }
}

/*
 * RAII guard for libcurl's process-wide initialization and cleanup.
 * Calls `curl_global_init` on construction and `curl_global_cleanup` when
 * `main()` exits, before any ReflexClient objects are used or after they finish.
 */
struct CurlGlobalGuard {
    CurlGlobalGuard() {
        curl_global_init(CURL_GLOBAL_DEFAULT);
    }
    ~CurlGlobalGuard() {
        curl_global_cleanup();
    }
};

} // namespace

int main() {
    /* Require a non-empty MCP Bearer token so the server never starts unprotected. */
    const std::string mcp_token = get_env_or("OLED_MCP_TOKEN", "");
    if (mcp_token.empty()) {
        std::cerr << "Error: OLED_MCP_TOKEN must be set and non-empty." << std::endl;
        return 1;
    }

    /* Load MCP server host, port, and auth token from environment variables. */
    medulla::ServerConfig config;
    config.host = get_env_or("OLED_MCP_HOST", "127.0.0.1");
    config.port = get_env_port("OLED_MCP_PORT", 8765);
    config.mcp_token = mcp_token;

    /* Load Reflex OLED controller URL and optional Bearer token. */
    const std::string reflex_url = get_env_or("REFLEX_URL", "http://reflex.local:8080");
    const std::string reflex_token = get_env_or("REFLEX_TOKEN", "");

    /* Initialize libcurl globally, build the Reflex client, and run the server. */
    CurlGlobalGuard curl_guard;
    medulla::ReflexClient reflex(reflex_url, reflex_token);

    return medulla::run_mcp_server(config, reflex);
}
