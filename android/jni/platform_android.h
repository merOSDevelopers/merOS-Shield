// merOS Shield Android: motorun platformdan istedikleri (ui_android.cpp uygular)
#pragma once
#include <jni.h>
#include <functional>
#include <memory>
#include <string>
#include "layout.h"

namespace mer {
namespace android {

JNIEnv* Env();                                            // gecerli is parcacigi icin (gerekirse baglanir)
jstring JStr(JNIEnv* env, const std::wstring& s);
std::wstring WStr(JNIEnv* env, jstring s);

// HTTP(S): durum kodu (0: ag hatasi). headers: CRLF ile ayrilmis "Ad: deger"
int HttpRequest(const std::wstring& url, const std::wstring& method, const std::wstring& headers, const std::string& body,
                size_t maxBytes, std::string& out, std::wstring& finalUrl, std::wstring& contentType, bool& truncated,
                const std::function<void(uint64_t, uint64_t)>* progress = nullptr);

// Yazi tipi: kimlik motor tarafindan verilir; olcumler Paint ile
void FontCreated(int id, const std::wstring& family, float size, int weight, bool italic, float& baseline, float& height, float& space);
float MeasureText(int id, const std::wstring& text);

// Sayfadan arayuze (her is parcacigindan; arayuz is parcaciginda calistirilir)
void RunOnUi(std::function<void()> f);
void PageLayoutReady(long long page, std::shared_ptr<const PageLayout> layout, std::shared_ptr<const std::vector<std::wstring>> links);
void PageTitle(long long page, const std::wstring& title);
void PageUrl(long long page, const std::wstring& url);
void PageNavigate(long long page, const std::wstring& url, const std::wstring& method, const std::string& body, const std::wstring& ctype);
void PageLog(long long page, int level, const std::wstring& msg);
void PageFocusInput(long long page, const std::wstring& value, bool textarea, const std::wstring& type, const std::wstring& placeholder);
void OpenExternal(const std::wstring& url);
// Guncelleme: dogrulanmis APK -> Indirilenler/merOS Shield + Android yukleyicisi
bool InstallApk(const std::string& data, const std::wstring& name, std::wstring& err);
bool OpenApkInstaller(std::wstring& err);
// TCP/TLS soket (WebSocket icin). TLS: SNI + sertifika ve ana makine adi dogrulanir.
struct JSock;
std::shared_ptr<JSock> SockConnect(const std::wstring& host, int port, bool tls, int timeoutMs, std::wstring& err);
void SockSetTimeout(JSock& s, int ms);
int SockRead(JSock& s, char* buf, int n);
bool SockWrite(JSock& s, const char* data, size_t n);
void SockClose(JSock& s);
void ClearCookies();                                     // cerez deposunu ve kayitli dosyayi sil
void ShowToast(const std::wstring& msg);
// Resim: arka planda indirilir/cozulur, sonra ImageReady (meros_android.cpp) cagrilir
void RequestImage(long long page, const std::wstring& url, const std::wstring& pageUrl);
// Video karesi (RGBA, w*h*4) - herhangi bir is parcacigindan
void VideoFrame(long long page, const std::wstring& key, int w, int h, std::shared_ptr<std::vector<uint8_t>> rgba);

} // namespace android

// meros_android.cpp (motor tarafi)
namespace engine {
long long OpenPage(const std::wstring& url, const std::wstring& method, const std::string& body, const std::wstring& ctype, float vw, float vh);
void ClosePage(long long h);
void Viewport(long long h, float w, float vh);
void Scroll(long long h, float y);
void Tap(long long h, float x, float y);
void InputValue(long long h, const std::wstring& v);
void InputSubmit(long long h);
void ImageReady(long long h, const std::wstring& url, int w, int ih, bool ok);
void SetDark(bool dark);   // ic sayfalar (ana sayfa, hata) koyu temada
void SetDataDir(const std::wstring& dir);                 // yer imleri / gecmis dosyalari
void HistoryAdd(const std::wstring& url, const std::wstring& title);
bool IsBookmarked(const std::wstring& url);
bool BookmarkToggle(const std::wstring& url, const std::wstring& title);   // true: eklendi
} // namespace engine

} // namespace mer
