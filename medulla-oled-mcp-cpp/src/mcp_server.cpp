/*
 * mcp_server.cpp
 *
 * Implements the HTTP-based Model Context Protocol (MCP) server using
 * cpp-httplib and nlohmann::json. Handles Bearer token authentication,
 * JSON-RPC 2.0 parsing/validation, and tool dispatch to ReflexClient.
 */
#include "mcp_server.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <csignal>
#include <iostream>
#include <string>
#include <string_view>

namespace medulla {

namespace {

using json = nlohmann::json;

/*
 * Global pointer to the active httplib::Server instance so the OS signal
 * handler can call `stop()` on Ctrl+C (SIGINT) or termination (SIGTERM).
 */
httplib::Server* g_server = nullptr;

/*
 * Signal handler for SIGINT / SIGTERM: triggers a graceful server shutdown
 * if the server is currently running.
 */
void handle_signal(int /*sig*/) {
    if (g_server) {
        g_server->stop();
    }
}

/*
 * Build a standard JSON-RPC 2.0 error response object.
 * `id` is echoed back from the request (or `null` if unavailable).
 */
json make_jsonrpc_error(const json& id, int code, const std::string& message) {
    return json{
        {"jsonrpc", "2.0"},
        {"id", id.is_null() ? json(nullptr) : id},
        {"error", {
            {"code", code},
            {"message", message}
        }}
    };
}

/*
 * Build a standard JSON-RPC 2.0 success response object wrapping `result`.
 */
json make_jsonrpc_result(const json& id, const json& result) {
    return json{
        {"jsonrpc", "2.0"},
        {"id", id},
        {"result", result}
    };
}

/*
 * Build an MCP tool-call result payload containing a single text block and
 * an `isError` flag indicating whether the tool call failed.
 */
json make_tool_result(const std::string& text, bool is_error) {
    return json{
        {"content", json::array({
            json{
                {"type", "text"},
                {"text", text}
            }
        })},
        {"isError", is_error}
    };
}

/*
 * Return the JSON array of MCP tool definitions advertised by `tools/list`.
 * Each entry specifies a tool's name, description, and JSON Schema for its
 * input arguments.
 */
json tool_definitions() {
    return json::array({
        json{
            {"name", "oled_status"},
            {"description", "Query the current status of the Reflex SSD1306 OLED controller."},
            {"inputSchema", {
                {"type", "object"},
                {"properties", json::object()},
                {"additionalProperties", false}
            }}
        },
        json{
            {"name", "oled_clear"},
            {"description", "Clear the OLED display."},
            {"inputSchema", {
                {"type", "object"},
                {"properties", json::object()},
                {"additionalProperties", false}
            }}
        },
        json{
            {"name", "oled_test_pattern"},
            {"description", "Render a test pattern on the OLED display."},
            {"inputSchema", {
                {"type", "object"},
                {"properties", json::object()},
                {"additionalProperties", false}
            }}
        },
        json{
            {"name", "oled_show_text"},
            {"description", "Display lines of text on the OLED screen."},
            {"inputSchema", {
                {"type", "object"},
                {"properties", {
                    {"lines", {
                        {"type", "array"},
                        {"items", {{"type", "string"}}},
                        {"description", "Lines of text to render on the OLED."}
                    }},
                    {"title", {
                        {"type", "string"},
                        {"description", "Optional header/title line."}
                    }},
                    {"invert", {
                        {"type", "boolean"},
                        {"description", "Invert display colors (default false)."}
                    }}
                }},
                {"required", json::array({"lines"})},
                {"additionalProperties", false}
            }}
        },
        json{
            {"name", "oled_show_bitmap"},
            {"description", "Display a base64-encoded 1-bit MONO_HLSB bitmap on the OLED screen."},
            {"inputSchema", {
                {"type", "object"},
                {"properties", {
                    {"bitmap_b64", {
                        {"type", "string"},
                        {"description", "Base64-encoded 1-bit bitmap payload."}
                    }},
                    {"invert", {
                        {"type", "boolean"},
                        {"description", "Invert display colors (default false)."}
                    }}
                }},
                {"required", json::array({"bitmap_b64"})},
                {"additionalProperties", false}
            }}
        }
    });
}

/*
 * Convert a `ReflexResult` into an MCP tool result, falling back to default
 * messages when `error` or `body` is empty.
 */
json format_reflex_result(const ReflexResult& res) {
    if (!res.ok) {
        return make_tool_result(res.error.empty() ? "Reflex request failed" : res.error, true);
    }
    return make_tool_result(res.body.empty() ? "{\"ok\":true}" : res.body, false);
}

/*
 * Validate and execute a `tools/call` request by matching the tool `name`,
 * checking argument types, and calling the corresponding `ReflexClient` method.
 */
json dispatch_tool_call(const json& params, ReflexClient& reflex) {
    if (!params.is_object() || !params.contains("name") || !params["name"].is_string()) {
        return make_tool_result("Invalid params: missing tool name", true);
    }

    const std::string name = params["name"].get<std::string>();
    const json args = params.contains("arguments") && params["arguments"].is_object()
                          ? params["arguments"]
                          : json::object();

    if (name == "oled_status") {
        return format_reflex_result(reflex.get_status());
    }
    if (name == "oled_clear") {
        return format_reflex_result(reflex.clear());
    }
    if (name == "oled_test_pattern") {
        return format_reflex_result(reflex.test_pattern());
    }
    if (name == "oled_show_text") {
        if (!args.contains("lines") || !args["lines"].is_array()) {
            return make_tool_result("Invalid arguments: 'lines' must be an array of strings", true);
        }
        for (const auto& item : args["lines"]) {
            if (!item.is_string()) {
                return make_tool_result("Invalid arguments: every element in 'lines' must be a string", true);
            }
        }
        json payload = {{"lines", args["lines"]}};
        if (args.contains("title")) {
            if (!args["title"].is_string()) {
                return make_tool_result("Invalid arguments: 'title' must be a string", true);
            }
            payload["title"] = args["title"];
        }
        if (args.contains("invert")) {
            if (!args["invert"].is_boolean()) {
                return make_tool_result("Invalid arguments: 'invert' must be a boolean", true);
            }
            payload["invert"] = args["invert"];
        }
        return format_reflex_result(reflex.show_text(payload));
    }
    if (name == "oled_show_bitmap") {
        if (!args.contains("bitmap_b64") || !args["bitmap_b64"].is_string()) {
            return make_tool_result("Invalid arguments: 'bitmap_b64' must be a string", true);
        }
        json payload = {{"bitmap_b64", args["bitmap_b64"]}};
        if (args.contains("invert")) {
            if (!args["invert"].is_boolean()) {
                return make_tool_result("Invalid arguments: 'invert' must be a boolean", true);
            }
            payload["invert"] = args["invert"];
        }
        return format_reflex_result(reflex.show_bitmap(payload));
    }

    return make_tool_result("Unknown tool: " + name, true);
}

/*
 * Check HTTP Bearer token authentication on an incoming request:
 * 1. Ensure the "Authorization" header is present.
 * 2. Verify it begins with "Bearer " (case-insensitive) and has a non-empty token.
 * 3. Compare the extracted token against `expected_token` in constant time.
 */
bool authorize_request(const httplib::Request& req, std::string_view expected_token) {
    if (!req.has_header("Authorization")) {
        return false;
    }
    const std::string auth = req.get_header_value("Authorization");
    constexpr std::string_view prefix = "Bearer ";
    if (auth.size() <= prefix.size()) {
        return false;
    }
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(auth[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i]))) {
            return false;
        }
    }
    const std::string_view provided(auth.data() + prefix.size(), auth.size() - prefix.size());
    return constant_time_equals(provided, expected_token);
}

} // namespace

/*
 * Constant-time string comparison:
 * Iterates over all bytes up to `max(a.size(), b.size())` and accumulates any
 * XOR differences into a `volatile` byte so the compiler cannot short-circuit
 * early. This prevents timing side-channel attacks when checking tokens.
 */
bool constant_time_equals(std::string_view a, std::string_view b) {
    const size_t max_len = std::max(a.size(), b.size());
    volatile unsigned char diff = (a.size() != b.size()) ? 1 : 0;
    for (size_t i = 0; i < max_len; ++i) {
        const unsigned char ca = (i < a.size()) ? static_cast<unsigned char>(a[i]) : 0;
        const unsigned char cb = (i < b.size()) ? static_cast<unsigned char>(b[i]) : 0;
        diff = static_cast<unsigned char>(diff | static_cast<unsigned char>(ca ^ cb));
    }
    return diff == 0;
}

/*
 * Configure and run the HTTP MCP server.
 */
int run_mcp_server(const ServerConfig& config, ReflexClient& reflex) {
    httplib::Server svr;
    g_server = &svr;

    /* Register SIGINT and SIGTERM handlers for clean shutdown. */
    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    /* Unauthenticated liveness check endpoint. */
    svr.Get("/health", [](const httplib::Request&, httplib::Response& res) {
        res.set_content("{\"status\":\"ok\"}", "application/json");
    });

    /*
     * Main MCP JSON-RPC 2.0 endpoint (POST /mcp).
     * Every request must pass Bearer auth, parse as JSON, and conform to
     * JSON-RPC 2.0 before being routed to an MCP method handler.
     */
    svr.Post("/mcp", [&config, &reflex](const httplib::Request& req, httplib::Response& res) {
        /* Reject unauthenticated or invalid Bearer tokens with HTTP 401. */
        if (!authorize_request(req, config.mcp_token)) {
            res.status = 401;
            res.set_header("WWW-Authenticate", "Bearer");
            res.set_content(
                make_jsonrpc_error(nullptr, -32001, "Unauthorized").dump(),
                "application/json");
            return;
        }

        /* Parse the HTTP request body as JSON; return -32700 on syntax errors. */
        json msg;
        try {
            msg = json::parse(req.body);
        } catch (const json::parse_error& e) {
            res.status = 400;
            res.set_content(
                make_jsonrpc_error(nullptr, -32700, std::string("Parse error: ") + e.what()).dump(),
                "application/json");
            return;
        }

        /* Validate required JSON-RPC 2.0 envelope fields (`jsonrpc` and `method`). */
        if (!msg.is_object() ||
            !msg.contains("jsonrpc") || msg["jsonrpc"] != "2.0" ||
            !msg.contains("method") || !msg["method"].is_string()) {
            res.status = 400;
            res.set_content(
                make_jsonrpc_error(msg.is_object() && msg.contains("id") ? msg["id"] : json(nullptr),
                                   -32600,
                                   "Invalid Request").dump(),
                "application/json");
            return;
        }

        const std::string method = msg["method"].get<std::string>();
        const bool has_id = msg.contains("id") && !msg["id"].is_null();
        const json id = has_id ? msg["id"] : json(nullptr);

        /*
         * Handle JSON-RPC notifications (messages without an `id`, including
         * `notifications/initialized`): acknowledge with HTTP 202 and no body.
         */
        if (method == "notifications/initialized") {
            res.status = 202;
            return;
        }

        if (!has_id) {
            res.status = 202;
            return;
        }

        /* JSON-RPC handler: `initialize` — MCP capability handshake. */
        if (method == "initialize") {
            const json result = {
                {"protocolVersion", "2025-03-26"},
                {"capabilities", {
                    {"tools", {
                        {"listChanged", false}
                    }}
                }},
                {"serverInfo", {
                    {"name", "medulla-oled-mcp"},
                    {"version", "0.1.0"}
                }}
            };
            res.status = 200;
            res.set_content(make_jsonrpc_result(id, result).dump(), "application/json");
            return;
        }

        /* JSON-RPC handler: `ping` — returns an empty object to confirm liveness. */
        if (method == "ping") {
            res.status = 200;
            res.set_content(make_jsonrpc_result(id, json::object()).dump(), "application/json");
            return;
        }

        /* JSON-RPC handler: `tools/list` — returns all available OLED tools. */
        if (method == "tools/list") {
            const json result = {{"tools", tool_definitions()}};
            res.status = 200;
            res.set_content(make_jsonrpc_result(id, result).dump(), "application/json");
            return;
        }

        /* JSON-RPC handler: `tools/call` — executes the requested OLED tool. */
        if (method == "tools/call") {
            const json params = msg.contains("params") ? msg["params"] : json::object();
            const json result = dispatch_tool_call(params, reflex);
            res.status = 200;
            res.set_content(make_jsonrpc_result(id, result).dump(), "application/json");
            return;
        }

        /* Fallback for any unrecognized JSON-RPC method (-32601 Method not found). */
        res.status = 200;
        res.set_content(
            make_jsonrpc_error(id, -32601, "Method not found: " + method).dump(),
            "application/json");
    });

    /* Start the blocking HTTP server loop on the configured host and port. */
    std::cout << "medulla-oled-mcp listening on " << config.host << ":" << config.port << std::endl;
    if (!svr.listen(config.host, config.port)) {
        std::cerr << "Failed to bind " << config.host << ":" << config.port << std::endl;
        g_server = nullptr;
        return 1;
    }

    g_server = nullptr;
    return 0;
}

} // namespace medulla
