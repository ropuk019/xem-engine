#pragma once
#include "core/Json.h"
#include "runtime/Engine.h"

namespace xem {

// Agent protocol + HTTP editor server. One dispatch path serves JSONL stdio,
// JSON-RPC and HTTP /rpc, so external agents and the editor use the exact
// same validated tools.
class AgentServer {
public:
    // Handles one request object (our {tool,params,id} envelope or JSON-RPC).
    static JVal dispatch(Engine& engine, const JVal& request);

    // JSON-lines stdin/stdout loop (`xem agent`). Returns process exit code.
    static int runJsonl(Engine& engine, std::istream& in, std::ostream& out);

    // Blocking HTTP server for the web editor + /rpc + /frame.png.
    static int serveHttp(Engine& engine, int port, const std::string& webRoot = "");

    // Encodes an image to PNG bytes (used by HTTP frame endpoint).
    static std::vector<u8> encodePng(const Image& img);
};

} // namespace xem
