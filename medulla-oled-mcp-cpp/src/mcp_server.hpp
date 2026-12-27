/*
 * mcp_server.hpp
 *
 * Declares the server configuration struct, constant-time token comparison
 * helper, and the main MCP HTTP server entry point.
 */
#pragma once

#include "reflex_client.hpp"

#include <string>
#include <string_view>

namespace medulla {

/*
 * ServerConfig holds the network binding and authentication settings for the
 * MCP HTTP server.
 */
struct ServerConfig {
    std::string host;
    int port = 8765;
    std::string mcp_token;
};

/*
 * Compare two strings in constant time (always inspecting every character up to
 * the longer string's length) so secret token checks do not leak timing clues.
 */
bool constant_time_equals(std::string_view a, std::string_view b);

/*
 * Start the HTTP MCP server on `config.host:config.port`, authenticating
 * incoming requests with `config.mcp_token` and forwarding OLED tool calls
 * to `reflex`. Blocks until the server stops; returns 0 on clean exit, 1 on error.
 */
int run_mcp_server(const ServerConfig& config, ReflexClient& reflex);

} // namespace medulla
