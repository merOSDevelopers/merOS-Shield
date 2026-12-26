// merOS Shield - WebSocket (RFC 6455) protokol cekirdegi (bkz. ws_core.h)
#include "ws_core.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <random>

namespace mer {
namespace wscore {

namespace {
uint32_t Rol(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }

std::string Lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
std::string TrimS(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
// basliklarda CR/LF enjeksiyonunu engelle
std::string NoCtl(const std::string& s) {
    std::string r;
    for (char c : s) if (c != '\r' && c != '\n' && c != 0) r += c;
    return r;
}
std::string RandomBytes(size_t n) {
    static std::random_device rd;
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    std::string s(n, '\0');
    for (size_t i = 0; i < n; i++) s[i] = char(rd() & 0xff);
    return s;
}
} // namespace

std::string Sha1(const std::string& data) {
    uint32_t h0 = 0x67452301, h1 = 0xEFCDAB89, h2 = 0x98BADCFE, h3 = 0x10325476, h4 = 0xC3D2E1F0;
    std::string m = data;
    uint64_t bits = uint64_t(data.size()) * 8;
    m += char(0x80);
    while (m.size() % 64 != 56) m += char(0);
    for (int i = 7; i >= 0; i--) m += char((bits >> (8 * i)) & 0xff);
    for (size_t off = 0; off < m.size(); off += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; i++)
            w[i] = uint32_t((unsigned char)m[off + 4 * i]) << 24 | uint32_t((unsigned char)m[off + 4 * i + 1]) << 16 |
                   uint32_t((unsigned char)m[off + 4 * i + 2]) << 8 | uint32_t((unsigned char)m[off + 4 * i + 3]);
        for (int i = 16; i < 80; i++) w[i] = Rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
        for (int i = 0; i < 80; i++) {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6; }
            uint32_t t = Rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = Rol(b, 30); b = a; a = t;
        }
        h0 += a; h1 += b; h2 += c; h3 += d; h4 += e;
    }
    std::string out;
    for (uint32_t v : {h0, h1, h2, h3, h4}) for (int i = 3; i >= 0; i--) out += char((v >> (8 * i)) & 0xff);
    return out;
}

std::string Base64(const std::string& in) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        uint32_t v = uint32_t((unsigned char)in[i]) << 16 | uint32_t((unsigned char)in[i + 1]) << 8 | (unsigned char)in[i + 2];
        out += t[v >> 18]; out += t[(v >> 12) & 63]; out += t[(v >> 6) & 63]; out += t[v & 63];
    }
    if (i + 1 == in.size()) {
        uint32_t v = uint32_t((unsigned char)in[i]) << 16;
        out += t[v >> 18]; out += t[(v >> 12) & 63]; out += "==";
    } else if (i + 2 == in.size()) {
        uint32_t v = uint32_t((unsigned char)in[i]) << 16 | uint32_t((unsigned char)in[i + 1]) << 8;
        out += t[v >> 18]; out += t[(v >> 12) & 63]; out += t[(v >> 6) & 63]; out += '=';
    }
    return out;
}

std::string AcceptKey(const std::string& key) { return Base64(Sha1(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11")); }

HandshakeResult Handshake(Transport& t, const std::string& hostHeader, const std::string& path, const std::string& protocols,
                          const std::string& origin, const std::string& extraHeaders, std::string& leftover) {
    HandshakeResult r;
    std::string key = Base64(RandomBytes(16));
    std::string req = "GET " + NoCtl(path.empty() ? std::string("/") : path) + " HTTP/1.1\r\n";
    req += "Host: " + NoCtl(hostHeader) + "\r\n";
    req += "Upgrade: websocket\r\nConnection: Upgrade\r\n";
    req += "Sec-WebSocket-Key: " + key + "\r\nSec-WebSocket-Version: 13\r\n";
    req += "User-Agent: Mozilla/5.0 (Linux; Android 14) merOSShield\r\n";
    if (!origin.empty()) req += "Origin: " + NoCtl(origin) + "\r\n";
    if (!protocols.empty()) req += "Sec-WebSocket-Protocol: " + NoCtl(protocols) + "\r\n";
    // ek basliklar: "Ad: deger" satirlari; yasak olanlar atlanir
    size_t p = 0;
    while (p < extraHeaders.size()) {
        size_t e = extraHeaders.find('\n', p);
        std::string line = TrimS(extraHeaders.substr(p, e == std::string::npos ? std::string::npos : e - p));
        p = e == std::string::npos ? extraHeaders.size() : e + 1;
        size_t c = line.find(':');
        if (c == std::string::npos || c == 0) continue;
        std::string name = Lower(TrimS(line.substr(0, c)));
        if (name == "host" || name == "upgrade" || name == "connection" || name.rfind("sec-websocket", 0) == 0 || name == "origin" ||
            name == "content-length" || name == "transfer-encoding")
            continue;
        req += NoCtl(line) + "\r\n";
    }
    req += "\r\n";
    if (!t.Write(req.data(), req.size())) { r.error = "istek gonderilemedi"; return r; }
    // yanit basliklari
    std::string resp;
    char buf[4096];
    size_t end;
    while ((end = resp.find("\r\n\r\n")) == std::string::npos) {
        if (resp.size() > 64 * 1024) { r.error = "yanit basliklari cok buyuk"; return r; }
        int n = t.Read(buf, sizeof(buf));
        if (n <= 0) { r.error = "sunucu baglantiyi kapatti"; return r; }
        resp.append(buf, size_t(n));
    }
    leftover = resp.substr(end + 4);
    std::string head = resp.substr(0, end);
    size_t sp = head.find(' ');
    if (sp == std::string::npos || head.compare(0, 5, "HTTP/") != 0) { r.error = "gecersiz yanit"; return r; }
    r.status = std::atoi(head.c_str() + sp + 1);
    if (r.status != 101) { r.error = "HTTP " + std::to_string(r.status); return r; }
    std::string accept, upgrade, connection;
    size_t lp = head.find("\r\n");
    while (lp != std::string::npos && lp < head.size()) {
        size_t ln = head.find("\r\n", lp + 2);
        std::string line = head.substr(lp + 2, ln == std::string::npos ? std::string::npos : ln - lp - 2);
        lp = ln;
        size_t c = line.find(':');
        if (c == std::string::npos) continue;
        std::string name = Lower(TrimS(line.substr(0, c))), val = TrimS(line.substr(c + 1));
        if (name == "sec-websocket-accept") accept = val;
        else if (name == "sec-websocket-protocol") r.protocol = val;
        else if (name == "upgrade") upgrade = Lower(val);
        else if (name == "connection") connection = Lower(val);
    }
    if (upgrade != "websocket" || connection.find("upgrade") == std::string::npos) { r.error = "Upgrade basligi eksik"; return r; }
    if (accept != AcceptKey(key)) { r.error = "Sec-WebSocket-Accept dogrulanamadi"; return r; }
    if (!r.protocol.empty()) {   // istenmeyen alt protokol secildiyse reddet
        bool asked = false;
        size_t q = 0;
        while (q <= protocols.size()) {
            size_t c = protocols.find(',', q);
            if (TrimS(protocols.substr(q, c == std::string::npos ? std::string::npos : c - q)) == r.protocol) asked = true;
            if (c == std::string::npos) break;
            q = c + 1;
        }
        if (!asked) { r.error = "sunucu istenmeyen alt protokol secti"; return r; }
    }
    r.ok = true;
    return r;
}

Conn::Conn(std::unique_ptr<Transport> t, std::string leftover) : t_(std::move(t)), buf_(std::move(leftover)) {}
Conn::~Conn() { if (t_) t_->Close(); }

bool Conn::Fill(size_t need) {
    while (buf_.size() - pos_ < need) {
        if (aborted_.load()) return false;
        if (pos_ > 65536 && pos_ * 2 > buf_.size()) { buf_.erase(0, pos_); pos_ = 0; }
        char tmp[16384];
        int n = t_->Read(tmp, sizeof(tmp));
        if (n <= 0 || aborted_.load()) return false;
        buf_.append(tmp, size_t(n));
    }
    return true;
}

bool Conn::SendFrame(int opcode, const std::string& payload) {
    if (aborted_.load()) return false;
    std::string f;
    f += char(0x80 | opcode);
    size_t n = payload.size();
    if (n < 126) f += char(0x80 | n);
    else if (n <= 0xffff) { f += char(0x80 | 126); f += char(n >> 8); f += char(n & 0xff); }
    else { f += char(0x80 | 127); for (int i = 7; i >= 0; i--) f += char((uint64_t(n) >> (8 * i)) & 0xff); }
    std::string mask = RandomBytes(4);   // istemci cerceveleri maskelenmek zorunda
    f += mask;
    size_t at = f.size();
    f += payload;
    for (size_t i = 0; i < n; i++) f[at + i] = char(f[at + i] ^ mask[i & 3]);
    std::lock_guard<std::mutex> lk(wmu_);
    return t_->Write(f.data(), f.size());
}

int Conn::Receive(std::string& data, bool& binary, int& code, std::string& reason) {
    data.clear(); binary = false; code = 1006; reason.clear();
    int msgOp = -1;
    for (;;) {
        if (!Fill(2)) return -1;
        unsigned char b0 = (unsigned char)buf_[pos_], b1 = (unsigned char)buf_[pos_ + 1];
        bool fin = (b0 & 0x80) != 0;
        int op = b0 & 0x0f;
        bool masked = (b1 & 0x80) != 0;
        uint64_t len = b1 & 0x7f;
        size_t hdr = 2;
        if ((b0 & 0x70) || masked) { Close(1002, ""); return -1; }   // uzanti bitleri / sunucudan maskeli cerceve: protokol hatasi
        if (len == 126) { if (!Fill(4)) return -1; len = uint64_t((unsigned char)buf_[pos_ + 2]) << 8 | (unsigned char)buf_[pos_ + 3]; hdr = 4; }
        else if (len == 127) {
            if (!Fill(10)) return -1;
            len = 0;
            for (int i = 0; i < 8; i++) len = len << 8 | (unsigned char)buf_[pos_ + 2 + i];
            hdr = 10;
        }
        if (len > 64ull * 1024 * 1024 || data.size() + len > 64ull * 1024 * 1024) { Close(1009, ""); return -1; }   // asiri buyuk ileti
        if (!Fill(hdr + size_t(len))) return -1;
        std::string payload = buf_.substr(pos_ + hdr, size_t(len));
        pos_ += hdr + size_t(len);
        if (op >= 8) {   // denetim cercevesi
            if (!fin || len > 125) { Close(1002, ""); return -1; }
            if (op == 9) { SendFrame(10, payload); continue; }       // ping -> pong
            if (op == 10) continue;                                  // pong
            if (op == 8) {
                code = 1005;
                if (payload.size() >= 2) { code = (unsigned char)payload[0] << 8 | (unsigned char)payload[1]; reason = payload.substr(2); }
                if (!closeSent_.exchange(true)) SendFrame(8, payload.substr(0, 2));   // kapatmayi yanitla
                t_->Close();
                return 1;
            }
            Close(1002, "");
            return -1;
        }
        if (op == 0) { if (msgOp < 0) { Close(1002, ""); return -1; } }
        else if (op == 1 || op == 2) { if (msgOp >= 0) { Close(1002, ""); return -1; } msgOp = op; }
        else { Close(1002, ""); return -1; }
        data += payload;
        if (fin) { binary = msgOp == 2; return 0; }
    }
}

bool Conn::Send(const std::string& data, bool binary) {
    if (closeSent_.load()) return false;
    return SendFrame(binary ? 2 : 1, data);
}

void Conn::Close(int code, const std::string& reason) {
    if (closeSent_.exchange(true)) return;
    std::string p;
    if (code > 0) { p += char(code >> 8); p += char(code & 0xff); p += reason.substr(0, 123); }
    SendFrame(8, p);
}

void Conn::Abort() {
    aborted_.store(true);
    if (t_) t_->Close();
}

} // namespace wscore
} // namespace mer
