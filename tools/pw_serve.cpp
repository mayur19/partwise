// pw-serve: a small local HTTP server for the structure browser.
//
//   pw-serve [--catalog FILE | --scale 0.001] [--port 8080] [--web ui]
//
// Until the engine exists this answers with the reference resolver, so keep
// catalogues small (scale 0.01 or less). Binds to 127.0.0.1 only.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <csignal>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "args.h"
#include "pw/gen.h"
#include "pw/json.h"

namespace {

struct Request {
  std::string method, path;
  std::map<std::string, std::string> query;
};

std::string url_decode(const std::string& s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '%' && i + 2 < s.size()) {
      out += static_cast<char>(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16));
      i += 2;
    } else {
      out += s[i] == '+' ? ' ' : s[i];
    }
  }
  return out;
}

bool parse_request(const std::string& raw, Request& req) {
  std::istringstream in(raw);
  std::string target, version;
  if (!(in >> req.method >> target >> version)) return false;
  auto q = target.find('?');
  req.path = target.substr(0, q);
  if (q != std::string::npos) {
    std::istringstream qs(target.substr(q + 1));
    std::string kv;
    while (std::getline(qs, kv, '&')) {
      auto eq = kv.find('=');
      if (eq != std::string::npos) req.query[kv.substr(0, eq)] = url_decode(kv.substr(eq + 1));
    }
  }
  return true;
}

void send_all(int fd, const std::string& s) {
  size_t off = 0;
  while (off < s.size()) {
    ssize_t n = ::send(fd, s.data() + off, s.size() - off, 0);
    if (n <= 0) return;
    off += static_cast<size_t>(n);
  }
}

void respond(int fd, int status, const std::string& type, const std::string& body) {
  const char* reason = status == 200 ? "OK" : status == 400 ? "Bad Request" : status == 404 ? "Not Found" : status == 501 ? "Not Implemented" : "Error";
  std::ostringstream h;
  h << "HTTP/1.1 " << status << ' ' << reason << "\r\nContent-Type: " << type << "\r\nContent-Length: " << body.size()
    << "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
  send_all(fd, h.str() + body);
}

std::string error_json(const std::string& code, const std::string& msg) {
  return "{\"error\":{\"code\":" + pw::json::quote(code) + ",\"message\":" + pw::json::quote(msg) + "}}";
}

class App {
 public:
  App(pw::Catalog cat, std::string web) : cat_(std::move(cat)), ref_(cat_), web_(std::move(web)) {}

  void handle(int fd, const Request& req) {
    try {
      if (req.method != "GET") return respond(fd, 400, "application/json", error_json("E_METHOD", "GET only"));
      if (req.path == "/api/info") return respond(fd, 200, "application/json", info());
      if (req.path == "/api/resolve") return respond(fd, 200, "application/json", resolve(req));
      if (req.path == "/api/part") return respond(fd, 200, "application/json", part(req));
      if (req.path == "/api/where-used") {
        return respond(fd, 501, "application/json", error_json("E_NOT_IMPLEMENTED", "where-used (PW-1001)"));
      }
      return serve_static(fd, req.path);
    } catch (const pw::Error& e) {
      respond(fd, 400, "application/json", error_json(e.code(), e.what()));
    } catch (const std::exception& e) {
      respond(fd, 400, "application/json", error_json("E_BAD_REQUEST", e.what()));
    }
  }

 private:
  std::string info() const {
    std::ostringstream o;
    o << "{\"parts\":" << cat_.parts.size() << ",\"lines\":" << cat_.lines.size()
      << ",\"supersessions\":" << cat_.supersessions.size() << ",\"scale\":" << cat_.meta.scale
      << ",\"resolver\":\"reference\"}";
    return o.str();
  }

  static uint64_t number(const Request& req, const std::string& key) {
    auto it = req.query.find(key);
    if (it == req.query.end() || it->second.empty()) throw pw::Error("E_BAD_REQUEST", "missing " + key);
    for (char c : it->second) {
      if (c < '0' || c > '9') throw pw::Error("E_BAD_REQUEST", key + " must be a number");
    }
    return std::stoull(it->second);
  }

  std::string resolve(const Request& req) {
    pw::Query q;
    q.root = static_cast<pw::PartId>(number(req, "root"));
    auto d = req.query.find("date");
    q.date = d == req.query.end() ? 0 : pw::parse_date(d->second);
    auto s = req.query.find("serial");
    if (s != req.query.end() && !s->second.empty()) {
      q.has_serial = true;
      q.serial = static_cast<pw::Serial>(number(req, "serial"));
    }
    size_t limit = req.query.count("limit") ? static_cast<size_t>(number(req, "limit")) : 20000;
    pw::Result r = ref_.resolve(q);
    if (!r.ok()) return error_json(r.error, pw::describe(q));
    std::ostringstream o;
    o << "{\"query\":" << pw::json::quote(pw::describe(q)) << ",\"total\":" << r.rows.size() << ",\"rows\":[";
    for (size_t i = 0; i < r.rows.size() && i < limit; ++i) {
      const pw::Row& row = r.rows[i];
      if (i) o << ',';
      o << "{\"level\":" << row.level << ",\"path\":" << pw::json::quote(row.path) << ",\"line\":" << row.line
        << ",\"child\":" << pw::json::quote(pw::part_number(row.child))
        << ",\"part\":" << pw::json::quote(pw::part_number(row.part)) << ",\"partId\":" << row.part
        << ",\"qty\":" << row.qty << ",\"ext\":" << row.ext << ",\"flag\":\"" << row.flag << "\"";
      if (row.line) {
        const pw::Line& l = cat_.lines[row.line - 1];
        o << ",\"from\":" << pw::json::quote(pw::format_date(l.from)) << ",\"to\":" << pw::json::quote(pw::format_date(l.to));
        if (!l.all_serials()) o << ",\"serials\":" << pw::json::quote(std::to_string(l.lo) + "-" + std::to_string(l.hi));
      }
      o << '}';
    }
    o << "]}";
    return o.str();
  }

  std::string part(const Request& req) const {
    pw::PartId id = static_cast<pw::PartId>(number(req, "id"));
    if (id >= cat_.parts.size()) throw pw::Error("E_NO_PART", "no part " + std::to_string(id));
    const pw::Part& p = cat_.parts[id];
    size_t lines = 0;
    for (const pw::Line& l : cat_.lines) lines += l.parent == id;
    std::ostringstream o;
    o << "{\"id\":" << id << ",\"number\":" << pw::json::quote(pw::part_number(id)) << ",\"kind\":\""
      << (p.kind == pw::PartKind::Assembly ? "assembly" : "component") << "\",\"level\":" << int(p.level)
      << ",\"rev\":\"" << static_cast<char>('A' + p.rev % 26) << "\",\"lines\":" << lines << "}";
    return o.str();
  }

  void serve_static(int fd, std::string path) const {
    if (path == "/") path = "/index.html";
    if (path.find("..") != std::string::npos) return respond(fd, 404, "text/plain", "not found");
    std::filesystem::path file = std::filesystem::path(web_) / path.substr(1);
    std::ifstream in(file, std::ios::binary);
    if (!in) return respond(fd, 404, "text/plain", "not found");
    std::stringstream ss;
    ss << in.rdbuf();
    std::string ext = file.extension().string();
    std::string type = ext == ".html" ? "text/html; charset=utf-8"
                       : ext == ".js" ? "text/javascript"
                       : ext == ".css" ? "text/css"
                                       : "application/octet-stream";
    respond(fd, 200, type, ss.str());
  }

  pw::Catalog cat_;
  pw::ReferenceResolver ref_;
  std::string web_;
};

}  // namespace

int main(int argc, char** argv) {
  pw::tools::Args args(argc, argv);
  std::signal(SIGPIPE, SIG_IGN);
  pw::Catalog cat;
  try {
    if (args.has("catalog")) {
      cat = pw::read_catalog(args.str("catalog"));
    } else {
      cat = pw::generate(pw::GenConfig{static_cast<uint64_t>(args.num("seed", 1)), args.num("scale", 0.001)});
    }
  } catch (const std::exception& e) {
    std::fprintf(stderr, "pw-serve: %s\n", e.what());
    return 1;
  }
  App app(std::move(cat), args.str("web", "ui"));

  int port = static_cast<int>(args.num("port", 8080));
  int srv = ::socket(AF_INET, SOCK_STREAM, 0);
  int one = 1;
  ::setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(static_cast<uint16_t>(port));
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (::bind(srv, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0 || ::listen(srv, 64) != 0) {
    std::perror("pw-serve: bind");
    return 1;
  }
  std::printf("pw-serve: http://127.0.0.1:%d/\n", port);
  for (;;) {
    int fd = ::accept(srv, nullptr, nullptr);
    if (fd < 0) continue;
    std::string raw;
    char buf[8192];
    while (raw.find("\r\n\r\n") == std::string::npos && raw.size() < 65536) {
      ssize_t n = ::recv(fd, buf, sizeof buf, 0);
      if (n <= 0) break;
      raw.append(buf, static_cast<size_t>(n));
    }
    Request req;
    if (parse_request(raw, req)) app.handle(fd, req);
    ::close(fd);
  }
}
