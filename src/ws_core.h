// merOS Shield - platformdan bagimsiz WebSocket (RFC 6455) protokol cekirdegi.
// El sikisma + cerceveleme (maskeleme, parcalar, ping/pong, kapatma) burada; soket/TLS platform tasiyicisinda.
// Android surumu kullanir (Windows'ta WinHTTP'nin kendi WebSocket API'si var).
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace mer {
namespace wscore {

// Tasiyici: guvenli (TLS) ya da duz bayt akisi. Read engelleyicidir.
struct Transport {
    virtual ~Transport() {}
    virtual int Read(char* buf, int n) = 0;                 // >0: okunan bayt; <=0: kapandi / hata
    virtual bool Write(const char* data, size_t n) = 0;
    virtual void Close() = 0;                               // baska is parcacigindan cagrilabilir (bekleyen Read'i bozar)
};

struct HandshakeResult {
    bool ok = false;
    int status = 0;
    std::string protocol;     // sunucunun sectigi alt protokol
    std::string error;
};

// GET <path> Upgrade: websocket ... ; 101 + dogru Sec-WebSocket-Accept beklenir
HandshakeResult Handshake(Transport& t, const std::string& hostHeader, const std::string& path, const std::string& protocols,
                          const std::string& origin, const std::string& extraHeaders, std::string& leftover);

class Conn {
public:
    Conn(std::unique_ptr<Transport> t, std::string leftover);
    ~Conn();
    // 0: ileti, 1: karsi taraf kapatti (code/reason), -1: hata/iptal
    int Receive(std::string& data, bool& binary, int& code, std::string& reason);
    bool Send(const std::string& data, bool binary);
    void Close(int code, const std::string& reason);
    void Abort();

private:
    bool Fill(size_t need);
    bool SendFrame(int opcode, const std::string& payload);
    std::unique_ptr<Transport> t_;
    std::string buf_;
    size_t pos_ = 0;
    std::mutex wmu_;
    std::atomic<bool> aborted_{false}, closeSent_{false};
};

// yardimcilar (testler de kullanir)
std::string Sha1(const std::string& data);
std::string Base64(const std::string& data);
std::string AcceptKey(const std::string& key);

} // namespace wscore
} // namespace mer
