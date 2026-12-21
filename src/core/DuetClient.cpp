// SlicerStudio - Duet 3 6HC (RepRapFirmware 3 / SBC mode) HTTP client: connect, upload, print, status
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "DuetClient.hpp"

#include "httplib.h"
#include <json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

#ifdef _WIN32
#pragma comment(lib, "ws2_32.lib")
#endif

namespace ss {

namespace {

using json = nlohmann::json;

std::string lowerAscii(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::string trimEndSlash(std::string s) {
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s;
}

bool startsWithIgnoreCase(const std::string& s, const std::string& prefix) {
    if (s.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i)
        if (std::tolower((unsigned char)s[i]) != std::tolower((unsigned char)prefix[i])) return false;
    return true;
}

std::string escapeDataString(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 3);
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += (char)c;
        } else {
            out += '%';
            out += hex[(c >> 4) & 0xF];
            out += hex[c & 0xF];
        }
    }
    return out;
}

std::string nowStamp() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%S", &tm);
    return std::string(buf);
}

int parseErr(const std::string& body) {
    std::string b = trim(body);
    if (!b.empty() && b[0] == '{') {
        try {
            json j = json::parse(b, nullptr, false);
            if (!j.is_discarded() && j.is_object()) {
                auto it = j.find("err");
                if (it != j.end() && it->is_number_integer() && it->get<long long>() >= -2147483648LL && it->get<long long>() <= 2147483647LL)
                    return (int)it->get<long long>();
                auto rit = j.find("result");
                if (rit != j.end() && rit->is_object()) {
                    auto eit = rit->find("err");
                    if (eit != rit->end() && eit->is_number_integer() && eit->get<long long>() >= -2147483648LL && eit->get<long long>() <= 2147483647LL)
                        return (int)eit->get<long long>();
                }
            }
        } catch (...) {
        }
    }
    return 0;
}

std::string unquote(std::string s) {
    s = trim(s);
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') return s.substr(1, s.size() - 2);
    return s;
}

struct ParsedUrl {
    std::string scheme, host, basePath;
    int port = 80;
    bool ok = false;
};

ParsedUrl parseUrl(const std::string& url) {
    ParsedUrl p;
    size_t pos = url.find("://");
    if (pos == std::string::npos) return p;
    p.scheme = lowerAscii(url.substr(0, pos));
    std::string rest = url.substr(pos + 3);
    size_t slash = rest.find('/');
    std::string hostPort = slash == std::string::npos ? rest : rest.substr(0, slash);
    p.basePath = slash == std::string::npos ? "" : rest.substr(slash);
    if (p.basePath == "/") p.basePath = "";
    if (!hostPort.empty() && hostPort.front() == '[') {
        size_t close = hostPort.find(']');
        if (close == std::string::npos) return p;
        p.host = hostPort.substr(0, close + 1);
        if (close + 1 < hostPort.size() && hostPort[close + 1] == ':') {
            try {
                p.port = std::stoi(hostPort.substr(close + 2));
            } catch (...) {
                return p;
            }
        }
    } else {
        size_t colon = hostPort.rfind(':');
        if (colon != std::string::npos) {
            p.host = hostPort.substr(0, colon);
            try {
                p.port = std::stoi(hostPort.substr(colon + 1));
            } catch (...) {
                return p;
            }
        } else {
            p.host = hostPort;
        }
    }
    p.ok = !p.host.empty();
    return p;
}

std::string httpError(const httplib::Response& r) {
    return "HTTP " + std::to_string(r.status) + " " + r.reason;
}

} // namespace

struct DuetClient::Impl {
    std::string scheme, host, basePath;
    int port = 80;
    bool https = false;
    std::string cookie;
    std::unique_ptr<httplib::Client> cli;

    httplib::Headers headers() const {
        httplib::Headers h;
        if (!cookie.empty()) h.emplace("Cookie", cookie);
        return h;
    }

    std::string httpsError() const {
        return "HTTPS is not supported in the C++ build";
    }
};

std::string DuetClient::normalizeHost(const std::string& host, int port) {
    std::string h = trim(host);
    if (h.empty()) h = "192.168.1.100";
    if (startsWithIgnoreCase(h, "http://") || startsWithIgnoreCase(h, "https://")) {
        // Keep a full URL as typed; add the port only when none is given.
        size_t pos = h.find("://");
        std::string scheme = lowerAscii(h.substr(0, pos));
        std::string rest = h.substr(pos + 3);
        size_t slash = rest.find('/');
        std::string hostPort = slash == std::string::npos ? rest : rest.substr(0, slash);
        std::string pathQuery = slash == std::string::npos ? "" : rest.substr(slash);
        bool hasPort = false;
        if (!hostPort.empty() && hostPort.front() == '[') {
            size_t close = hostPort.find(']');
            hasPort = close != std::string::npos && close + 1 < hostPort.size() && hostPort[close + 1] == ':';
        } else {
            hasPort = hostPort.find(':') != std::string::npos;
        }
        if (!hasPort && port != 80 && scheme == "http") {
            h = "http://" + hostPort + ":" + std::to_string(port) + pathQuery;
        }
        return trimEndSlash(h);
    }
    h = trimEndSlash(h);
    if (h.find(':') == std::string::npos) h += ":" + std::to_string(port);
    return "http://" + h;
}

DuetClient::DuetClient(const std::string& host, int port) : impl_(new Impl()) {
    baseUrl_ = normalizeHost(host, port);
    ParsedUrl p = parseUrl(baseUrl_);
    impl_->scheme = p.scheme;
    impl_->host = p.host;
    impl_->port = p.port;
    impl_->basePath = p.basePath;
    impl_->https = (p.scheme == "https");
    if (p.ok && !impl_->https) {
        std::string endpoint = "http://" + (impl_->host.find(':') != std::string::npos && impl_->host.front() != '['
                                                    ? "[" + impl_->host + "]"
                                                    : impl_->host) +
                               ":" + std::to_string(impl_->port);
        impl_->cli = std::make_unique<httplib::Client>(endpoint);
        impl_->cli->set_connection_timeout(20, 0);
        impl_->cli->set_read_timeout(20, 0);
        impl_->cli->set_write_timeout(20, 0);
    }
}

DuetClient::~DuetClient() = default;

std::pair<bool, std::string> DuetClient::connect(const std::string& password) {
    if (impl_->https) return {false, impl_->httpsError()};
    if (!impl_->cli) return {false, "Cannot reach the Duet at " + baseUrl_ + ": invalid host name"};
    std::string path = impl_->basePath + "/rr_connect?password=" + escapeDataString(password) +
                       "&time=" + escapeDataString(nowStamp());
    auto res = impl_->cli->Get(path, impl_->headers());
    if (!res) return {false, "Cannot reach the Duet at " + baseUrl_ + ": " + httplib::to_string(res.error())};
    for (const auto& h : res->headers) {
        if (lowerAscii(h.first) == "set-cookie") {
            std::string v = h.second;
            size_t semi = v.find(';');
            if (semi != std::string::npos) v = v.substr(0, semi);
            impl_->cookie = trim(v);
            break;
        }
    }
    const std::string& body = res->body;
    if (res->status < 200 || res->status >= 300)
        return {false, httpError(*res)};
    int err = parseErr(body);
    if (err > 0)
        return {false, "The Duet refused the connection (error " + std::to_string(err) + "). Check the password."};
    return {true, "Connected to " + baseUrl_ + "."};
}

std::pair<bool, std::string> DuetClient::sendGcode(const std::string& gcode) {
    if (impl_->https) return {false, impl_->httpsError()};
    if (!impl_->cli) return {false, "Cannot reach the Duet at " + baseUrl_ + ": invalid host name"};
    auto res = impl_->cli->Get(impl_->basePath + "/rr_gcode?gcode=" + escapeDataString(gcode), impl_->headers());
    if (!res) return {false, "Cannot reach the Duet at " + baseUrl_ + ": " + httplib::to_string(res.error())};
    if (res->status < 200 || res->status >= 300) return {false, httpError(*res)};
    int err = parseErr(res->body);
    if (err > 0) return {false, "Duet error " + std::to_string(err) + ": " + trim(res->body)};
    auto rep = impl_->cli->Get(impl_->basePath + "/rr_reply", impl_->headers());
    if (!rep) return {false, "Cannot reach the Duet at " + baseUrl_ + ": " + httplib::to_string(rep.error())};
    return {true, trim(rep->body)};
}

// Tests the connection with M115 (firmware information).
std::pair<bool, std::string> DuetClient::test(const std::string& password) {
    auto conn = connect(password);
    if (!conn.first) return conn;
    auto m115 = sendGcode("M115");
    if (!m115.first) return {false, m115.second};
    std::string info;
    if (trim(m115.second).empty()) {
        info = "M115 sent. The Duet answered.";
    } else {
        std::string r = m115.second;
        std::string cleaned;
        for (char c : r) {
            if (c == '\n') cleaned += ' ';
            else if (c != '\r') cleaned += c;
        }
        info = "Firmware: " + cleaned;
    }
    return {true, info};
}

// Uploads a local G-code file to a folder on the Duet (default 0:/gcodes).
std::pair<bool, std::string> DuetClient::upload(const std::string& localFile, const std::string& remoteDir) {
    if (impl_->https) return {false, impl_->httpsError()};
    if (!impl_->cli) return {false, "Upload failed: invalid host name"};
    try {
        std::error_code ec;
        if (!std::filesystem::exists(localFile, ec)) return {false, "File not found: " + localFile};
        std::string name = std::filesystem::path(localFile).filename().string();
        std::string remote = trimEndSlash(remoteDir) + "/" + name;
        std::ifstream f(localFile, std::ios::binary);
        if (!f) return {false, "Upload failed: cannot read " + localFile};
        std::ostringstream ss;
        ss << f.rdbuf();
        std::string bytes = ss.str();

        httplib::MultipartFormData item;
        item.name = "file";
        item.content = bytes;
        item.filename = name;
        item.content_type = "application/octet-stream";
        httplib::MultipartFormDataItems items{item};
        auto res = impl_->cli->Post(impl_->basePath + "/rr_upload?name=" + escapeDataString(remote),
            impl_->headers(), items);
        if (!res) return {false, "Upload failed: " + httplib::to_string(res.error())};
        if (res->status < 200 || res->status >= 300)
            return {false, "Upload failed: HTTP " + std::to_string(res->status) + " " + res->reason};
        int err = parseErr(res->body);
        if (err > 0)
            return {false, "Upload failed: Duet error " + std::to_string(err) + " (" + trim(res->body) + ")"};
        return {true, remote};
    } catch (const std::exception& ex) {
        return {false, std::string("Upload failed: ") + ex.what()};
    }
}

// Uploads a G-code file and starts it with M32.
std::pair<bool, std::string> DuetClient::uploadAndPrint(const std::string& localFile, const std::string& remoteDir) {
    auto up = upload(localFile, remoteDir);
    if (!up.first) return up;
    std::string remote = up.second;
    auto start = sendGcode("M32 \"" + remote + "\"");
    if (!start.first)
        return {false, "Uploaded to " + remote + ", but print start failed: " + start.second};
    return {true, "Uploaded to " + remote + " and started. " + start.second};
}

// Reads the print state (idle / printing / paused, ...) from the object model.
std::pair<bool, std::string> DuetClient::getStatus() {
    if (impl_->https) return {false, impl_->httpsError()};
    if (!impl_->cli) return {false, "invalid host name"};
    auto res = impl_->cli->Get(impl_->basePath + "/rr_model?key=state.status", impl_->headers());
    if (!res) return {false, httplib::to_string(res.error())};
    if (res->status < 200 || res->status >= 300) return {false, "HTTP " + std::to_string(res->status)};
    const std::string& body = res->body;
    size_t key = body.find("\"state.status\"");
    if (key != std::string::npos) {
        size_t colon = body.find(':', key);
        if (colon != std::string::npos && colon > key) {
            std::string rest = trim(body.substr(colon + 1));
            if (!rest.empty() && rest.front() == '"') {
                size_t end = rest.find('"', 1);
                if (end != std::string::npos && end > 1) return {true, rest.substr(1, end - 1)};
            }
            while (!rest.empty() && (rest.back() == '}' || rest.back() == ' ')) rest.pop_back();
            return {true, unquote(rest)};
        }
    }
    return {true, trim(body)};
}

} // namespace ss
