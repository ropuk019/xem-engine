#include "agent/AgentServer.h"
#include "agent/Tools.h"
#include "editor/EmbeddedAssets.h"
#include "core/Fs.h"
#include "core/Log.h"

#include "stb_image_write.h"

#include <sstream>
#include <cstdlib>
#include <csignal>

#if defined(_WIN32)
  #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
  #endif
  #include <winsock2.h>
  #include <ws2tcpip.h>
  using socklen_t = int;
  using ssize_t = int;
  static void sockClose(int s) { closesocket(s); }
  static void sockInit() { static bool once = [] { WSADATA d; WSAStartup(MAKEWORD(2, 2), &d); return true; }(); (void)once; }
#else
  #include <sys/socket.h>
  #include <netinet/in.h>
  #include <arpa/inet.h>
  #include <unistd.h>
  static void sockClose(int s) { ::close(s); }
  static void sockInit() {}
#endif

namespace xem {

// ---------------------------------------------------------------------------
// Dispatch (our envelope + JSON-RPC 2.0)
// ---------------------------------------------------------------------------
JVal AgentServer::dispatch(Engine& engine, const JVal& req) {
    auto& registry = ToolRegistry::instance();
    if (!registry.names().size()) registry.registerDefaults();

    // JSON-RPC 2.0
    if (req.find("jsonrpc") || (req.find("method") && !req.find("tool"))) {
        std::string method = req.find("method") ? req.find("method")->asString() : "";
        JVal id = req.find("id") ? *req.find("id") : JVal();
        JVal response = JVal::object();
        response.set("jsonrpc", "2.0");
        response.set("id", id);

        if (method == "initialize") {
            JVal result = JVal::object();
            result.set("protocolVersion", "2025-03-26");
            JVal info = JVal::object();
            info.set("name", "xem-engine");
            info.set("version", ProjectManifest::ENGINE_VERSION);
            result.set("serverInfo", info);
            JVal caps = JVal::object();
            caps.set("tools", JVal::object());
            result.set("capabilities", caps);
            response.set("result", std::move(result));
            return response;
        }
        if (method == "tools/list") {
            JVal result = JVal::object();
            result.set("tools", registry.listToolsJson());
            response.set("result", std::move(result));
            return response;
        }
        if (method == "tools/call") {
            const JVal* params = req.find("params");
            std::string name = params && params->find("name") ? params->find("name")->asString() : "";
            JVal args = params && params->find("arguments") ? *params->find("arguments")
                                                            : JVal::object();
            JVal callResult = registry.call(engine, name, args);
            bool isError = !callResult.find("success")->asBool(true);
            JVal result = JVal::object();
            JVal content = JVal::array();
            JVal text = JVal::object();
            text.set("type", "text");
            text.set("text", callResult.dump(2));
            content.push(std::move(text));
            result.set("content", std::move(content));
            result.set("isError", isError);
            response.set("result", std::move(result));
            return response;
        }
        if (method == "ping") {
            response.set("result", JVal::object());
            return response;
        }
        JVal err = JVal::object();
        err.set("code", -32601);
        err.set("message", "Method not found: " + method);
        response.set("error", std::move(err));
        return response;
    }

    // Native envelope: {id, tool, params|arguments}
    JVal response = JVal::object();
    if (req.find("id")) response.set("id", *req.find("id"));
    std::string tool = req.find("tool") ? req.find("tool")->asString()
                                        : req.find("method") ? req.find("method")->asString() : "";
    const JVal* params = req.find("params");
    if (!params) params = req.find("arguments");
    JVal p = params ? *params : JVal::object();
    JVal result = registry.call(engine, tool, p);
    for (auto& kv : result.o) response.set(kv.first, kv.second);
    return response;
}

int AgentServer::runJsonl(Engine& engine, std::istream& in, std::ostream& out) {
    std::string line;
    while (std::getline(in, line)) {
        // Trim.
        size_t a = line.find_first_not_of(" \t\r\n");
        if (a == std::string::npos) continue;
        line = line.substr(a);
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();

        if (line == "quit" || line == "exit") break;
        if (line == "help" || line == "tools") {
            out << ToolRegistry::instance().listToolsJson().dump(2) << "\n" << std::flush;
            continue;
        }

        JVal req;
        if (line[0] == '{') {
            auto parsed = JVal::parse(line);
            if (!parsed) {
                JVal err = JVal::object();
                err.set("success", false);
                err.set("error_code", "JSON_PARSE_ERROR");
                err.set("message", parsed.error.message);
                out << err.dumpCompact() << "\n" << std::flush;
                continue;
            }
            req = std::move(parsed.value);
        } else {
            // Bare tool name -> empty params; support "tool key=value" lightly.
            std::istringstream ss(line);
            std::string tool;
            ss >> tool;
            req = JVal::object();
            req.set("tool", tool);
            JVal params = JVal::object();
            std::string kv;
            while (ss >> kv) {
                size_t eq = kv.find('=');
                if (eq != std::string::npos) {
                    std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
                    char* end = nullptr;
                    double num = std::strtod(v.c_str(), &end);
                    if (end && *end == 0) params.set(k, JVal(num));
                    else if (v == "true" || v == "false") params.set(k, JVal(v == "true"));
                    else params.set(k, JVal(v));
                }
            }
            req.set("params", std::move(params));
        }

        JVal response = dispatch(engine, req);
        out << response.dumpCompact() << "\n" << std::flush;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// PNG encoding
// ---------------------------------------------------------------------------
struct PngCtx { std::vector<u8>* out; };
static void pngWriteCb(void* ctx, void* data, int len) {
    auto* c = static_cast<PngCtx*>(ctx);
    const u8* b = static_cast<const u8*>(data);
    c->out->insert(c->out->end(), b, b + len);
}
std::vector<u8> AgentServer::encodePng(const Image& img) {
    std::vector<u8> out;
    PngCtx ctx{&out};
    stbi_write_png_to_func(pngWriteCb, &ctx, img.w, img.h, 4, img.px.data(), img.w * 4);
    return out;
}

// ---------------------------------------------------------------------------
// Embedded / on-disk web assets
// ---------------------------------------------------------------------------
static const EmbeddedFile* findEmbedded(const std::string& path) {
    std::string key = path;
    if (key.empty() || key == "/") key = "index.html";
    if (key[0] == '/') key = key.substr(1);
    for (const EmbeddedFile& f : embeddedFiles())
        if (key == f.path) return &f;
    return nullptr;
}

static std::string mimeFor(const std::string& path) {
    std::string ext = fs::extension(path);
    if (ext == ".html") return "text/html; charset=utf-8";
    if (ext == ".js") return "application/javascript; charset=utf-8";
    if (ext == ".css") return "text/css; charset=utf-8";
    if (ext == ".json") return "application/json";
    if (ext == ".png") return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".svg") return "image/svg+xml";
    if (ext == ".ico") return "image/x-icon";
    return "application/octet-stream";
}

static std::vector<u8> readWebFile(const std::string& webRoot, const std::string& rel) {
    if (!webRoot.empty()) {
        std::string abs = fs::join(webRoot, rel);
        if (fs::isFile(abs)) {
            auto b = fs::readBinary(abs);
            if (b) return b.value;
        }
    }
    const EmbeddedFile* ef = findEmbedded(rel);
    if (ef) return std::vector<u8>(ef->data, ef->data + ef->size);
    return {};
}

static bool sendAll(int fd, const char* data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
#if defined(_WIN32)
        int flags = 0;
#else
        int flags = MSG_NOSIGNAL;
#endif
        ssize_t n = ::send(fd, data + sent, (int)(len - sent), flags);
        if (n <= 0) return false;
        sent += (size_t)n;
    }
    return true;
}

static void sendResponse(int fd, int status, const std::string& contentType,
                         const std::vector<u8>& body, const char* extraHeader = nullptr) {
    std::ostringstream h;
    h << "HTTP/1.1 " << status << " OK\r\n";
    h << "Content-Type: " << contentType << "\r\n";
    h << "Content-Length: " << body.size() << "\r\n";
    h << "Cache-Control: no-store\r\n";
    if (extraHeader) h << extraHeader << "\r\n";
    h << "Connection: close\r\n\r\n";
    std::string hs = h.str();
    if (!sendAll(fd, hs.data(), hs.size())) return;
    if (!body.empty()) sendAll(fd, (const char*)body.data(), body.size());
}

int AgentServer::serveHttp(Engine& engine, int port, const std::string& webRoot) {
#if !defined(_WIN32)
    std::signal(SIGPIPE, SIG_IGN); // browsers abort connections; don't die
#endif
    sockInit();
    int srv = (int)::socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) {
        XEM_ERR("server", "Cannot create socket");
        return 1;
    }
    int yes = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof(yes));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((u16)port);
    if (::bind(srv, (sockaddr*)&addr, sizeof(addr)) != 0) {
        XEM_ERR("server", "Bind failed on port " + std::to_string(port));
        sockClose(srv);
        return 2;
    }
    ::listen(srv, 8);
    XEM_LOG("server", "XEM editor + agent API on http://127.0.0.1:" + std::to_string(port));

    while (true) {
        int client = (int)::accept(srv, nullptr, nullptr);
        if (client < 0) continue;

        std::string req;
        char buf[8192];
        size_t headerEnd = std::string::npos;
        while (headerEnd == std::string::npos) {
            ssize_t n = ::recv(client, buf, sizeof(buf), 0);
            if (n <= 0) break;
            req.append(buf, n);
            headerEnd = req.find("\r\n\r\n");
            if (req.size() > 5 * 1024 * 1024) break;
        }
        if (headerEnd == std::string::npos) { sockClose(client); continue; }

        std::string headerBlock = req.substr(0, headerEnd);
        size_t clPos = headerBlock.find("Content-Length:");
        if (clPos == std::string::npos) clPos = headerBlock.find("content-length:");
        size_t contentLength = 0;
        if (clPos != std::string::npos) {
            size_t eol = headerBlock.find("\r\n", clPos);
            std::string val = headerBlock.substr(clPos + 15, eol - clPos - 15);
            contentLength = (size_t)std::atoll(val.c_str());
        }
        std::string body = req.substr(headerEnd + 4);
        while (body.size() < contentLength) {
            ssize_t n = ::recv(client, buf, sizeof(buf), 0);
            if (n <= 0) break;
            body.append(buf, n);
        }

        // Request line: METHOD SP TARGET SP VERSION
        size_t sp1 = req.find(' ');
        size_t sp2 = sp1 == std::string::npos ? std::string::npos : req.find(' ', sp1 + 1);
        std::string method = sp1 == std::string::npos ? "" : req.substr(0, sp1);
        std::string target = (sp1 == std::string::npos || sp2 == std::string::npos)
                                 ? ""
                                 : req.substr(sp1 + 1, sp2 - sp1 - 1);
        std::string path = target.substr(0, target.find('?'));

        try {
            if (method == "GET" && (path == "/frame.png" || path == "/preview.png")) {
                if (path == "/frame.png" && engine.playing) engine.advanceRealtime();
                else engine.renderFrame();
                auto png = encodePng(engine.renderer.frame);
                sendResponse(client, 200, "image/png", png);
            } else if (method == "GET" && path == "/api/tools") {
                std::string s = ToolRegistry::instance().listToolsJson().dump(2);
                sendResponse(client, 200, "application/json",
                             std::vector<u8>(s.begin(), s.end()));
            } else if (method == "GET" && path.rfind("/asset", 0) == 0) {
                // /asset?path=assets/...
                std::string q = target.find('?') != std::string::npos
                                    ? target.substr(target.find('?') + 1)
                                    : "";
                std::string rel;
                size_t pp = q.find("path=");
                if (pp != std::string::npos) {
                    rel = q.substr(pp + 5);
                    size_t amp = rel.find('&');
                    if (amp != std::string::npos) rel = rel.substr(0, amp);
                }
                auto confined = fs::confine(engine.manifest.root, rel);
                std::vector<u8> data;
                if (confined) {
                    auto b = fs::readBinary(confined.value);
                    if (b) data = b.value;
                }
                if (data.empty()) sendResponse(client, 404, "text/plain", {});
                else sendResponse(client, 200, mimeFor(rel), data);
            } else if (method == "POST" && path == "/rpc") {
                auto parsed = JVal::parse(body);
                JVal resp;
                if (!parsed) {
                    resp = JVal::object();
                    resp.set("success", false);
                    resp.set("error_code", "JSON_PARSE_ERROR");
                    resp.set("message", parsed.error.message);
                } else {
                    resp = dispatch(engine, parsed.value);
                }
                std::string s = resp.dumpCompact();
                sendResponse(client, 200, "application/json",
                             std::vector<u8>(s.begin(), s.end()));
            } else if (method == "GET") {
                std::string rel = path == "/" ? "index.html" : path.substr(1);
                auto data = readWebFile(webRoot, rel);
                if (data.empty()) {
                    std::string msg = "404 Not Found: " + path;
                    sendResponse(client, 404, "text/plain",
                                 std::vector<u8>(msg.begin(), msg.end()));
                } else {
                    sendResponse(client, 200, mimeFor(rel), data);
                }
            } else {
                std::string msg = "Method Not Allowed";
                sendResponse(client, 405, "text/plain",
                             std::vector<u8>(msg.begin(), msg.end()));
            }
        } catch (const std::exception& ex) {
            std::string msg = std::string("server error: ") + ex.what();
            sendResponse(client, 500, "text/plain",
                         std::vector<u8>(msg.begin(), msg.end()));
        }
        sockClose(client);
    }
    return 0;
}

} // namespace xem
