// core.js / async.js gibi JS test dosyalarini calistirir: js_runner tests/js/async.js
// Betikten sonra zamanlayicilar (sanal zamanla) bitene kadar calistirilir, sonra 'result' okunur.
// --dom: bos bir belge baglanir (DOM/medya testleri icin: js_runner --dom tests/js/media.js)
#include "js.h"
#include "../dom.h"
#include "../url.h"
#include "../style.h"
#include "../css.h"
#include <atomic>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <locale>
#include <algorithm>
#include <windows.h>
#include <deque>
#include <mutex>
#include <thread>
using namespace mer::js;
using mer::Node;
static std::atomic<int> g_frames{0};
// Host::RunAsync: is gercek is parcaciginda, sonuc (done) ana donguye kuyruklanir (sayfa is parcacigi gibi)
static std::mutex g_doneMu;
static std::deque<std::function<void()>> g_done;
static std::atomic<int> g_pending{0};
struct TestHost : Host {
  void Log(int, const std::wstring&) override {}
  void Navigate(const std::wstring&) override {}
  static std::wstring BaseUrl() { const char* e = getenv("MER_RUNNER_URL"); if (!e) return L"https://ornek.com/"; std::wstring w; for (const char* c = e; *c; c++) w += (wchar_t)(unsigned char)*c; return w; }
  std::wstring PageUrl() override { return BaseUrl(); }
  std::wstring Resolve(const std::wstring& r) override { return mer::ResolveUrl(BaseUrl(), r); }
  void ViewportSize(double& w, double& h) override { w = 1200; h = 800; }
  bool NodeRect(const Node*, double& x, double& y, double& w, double& h) override { x = y = 0; w = 100; h = 20; return true; }
  // getComputedStyle: belgedeki <style> ogelerinden (CSSOM dahil) gercek stil hesabi
  mer::Document* doc = nullptr;
  Runtime* rtp = nullptr;
  std::vector<mer::Style> styles;
  const mer::Style* NodeStyle(const Node* n) override {
    if (!doc || !n || n->id < 0) return nullptr;
    if (styles.empty() || (rtp && rtp->dirty)) {
      mer::StyleSheet sh;
      std::vector<const Node*> st{doc->root.get()};
      while (!st.empty()) {
        const Node* e = st.back(); st.pop_back();
        if (e->kind == Node::Elem && e->name == L"style") { sh.Add(mer::StyleText(e)); continue; }
        for (size_t i = e->kids.size(); i-- > 0;) st.push_back(e->kids[i].get());
      }
      sh.BuildIndex();
      mer::StyleContext ctx; ctx.vw = 1200; ctx.vh = 800; ctx.scripting = true;
      styles = mer::ComputeStyles(*doc, sh, ctx);
      if (rtp) rtp->dirty = false;
    }
    return size_t(n->id) < styles.size() ? &styles[size_t(n->id)] : nullptr;
  }
  void SetUrlNoNav(const std::wstring&) override {}
  void HistoryGo(int) override {}
  void RequestScript(Node*, const std::wstring&) override {}
  void SubmitForm(Node*, Node*) override {}
  bool RunAsync(std::function<void()> work, std::function<void()> done) override {
    if (getenv("MER_RUNNER_SYNC")) return false;
    g_pending++;
    std::thread([work, done]() {
      try { work(); } catch (...) {}
      { std::lock_guard<std::mutex> lk(g_doneMu); g_done.push_back(done); }
      g_pending--;
    }).detach();
    return true;
  }
  std::function<void(int, int, std::shared_ptr<std::vector<uint8_t>>)> VideoSink(const Node*) override {
    return [](int, int, std::shared_ptr<std::vector<uint8_t>>) { g_frames++; };
  }
};
static std::string U8(const std::wstring& w) {
  std::string o; for (wchar_t c : w) { uint32_t cp=c; if(cp<0x80)o+=char(cp); else if(cp<0x800){o+=char(0xC0|(cp>>6));o+=char(0x80|(cp&63));} else if(cp<0x10000){o+=char(0xE0|(cp>>12));o+=char(0x80|((cp>>6)&63));o+=char(0x80|(cp&63));} else {o+=char(0xF0|(cp>>18));o+=char(0x80|((cp>>12)&63));o+=char(0x80|((cp>>6)&63));o+=char(0x80|(cp&63));} }
  return o;
}
int main(int argc, char** argv) {
  if (argc < 2) { printf("kullanim: js_runner [--dom] dosya.js\n"); return 2; }
  bool dom = std::string(argv[1]) == "--dom";
  if (dom && argc < 3) return 2;
  std::ifstream f(argv[dom ? 2 : 1]); std::stringstream ss; ss << f.rdbuf(); std::string s = ss.str();
  std::wstring w; for (size_t i=0;i<s.size();) { unsigned char c=s[i]; uint32_t cp; int n;
    if(c<0x80){cp=c;n=1;} else if((c>>5)==6){cp=c&31;n=2;} else if((c>>4)==14){cp=c&15;n=3;} else {cp=c&7;n=4;}
    for(int k=1;k<n && i+k<s.size();k++) cp=(cp<<6)|(s[i+k]&63);
    if (sizeof(wchar_t)==2 && cp>=0x10000) { cp-=0x10000; w+=wchar_t(0xD800+(cp>>10)); w+=wchar_t(0xDC00+(cp&0x3FF)); } else w+=wchar_t(cp); i+=n; }
  std::unique_ptr<mer::Document> doc;
  TestHost host;
  Runtime rt;
  if (dom) { doc = mer::ParseHTML(L"<html><head><title>t</title></head><body></body></html>"); rt.AttachDocument(doc.get(), &host); host.doc = doc.get(); host.rtp = &rt; }
  std::wstring out; bool ok = rt.EvalForTest(w, out);
  if (dom && getenv("MER_RUNNER_LOAD")) rt.FireLoadEvents();   // DOMContentLoaded + <link> load + window load
  if (!ok) printf("ilk calistirma hatasi: %s\n", U8(out).c_str());
  size_t cells0 = rt.CellCount(), cellsMax = cells0;
  const double t0 = rt.Now();
  const double maxMs = getenv("MER_RUNNER_MAXMS") ? atof(getenv("MER_RUNNER_MAXMS")) : 60000;
  for (int i = 0; i < 2000000; i++) {
    if (rt.Now() - t0 > maxMs) { printf("[zaman asimi: %.0f ms]\n", maxMs); break; }
    std::deque<std::function<void()>> d;
    { std::lock_guard<std::mutex> lk(g_doneMu); d.swap(g_done); }
    if (!d.empty()) { for (auto& fn : d) fn(); continue; }
    double due = rt.NextTimerDue();
    if (due < 0) {
      if (g_pending.load() > 0) { Sleep(1); continue; }
      break;
    }
    // bekleyen ag islemi varken zaman sanal olarak atlanmaz (zaman asimi zamanlayicilari erken calismasin)
    if (g_pending.load() > 0 && due > rt.Now()) { Sleep(1); continue; }
    // medya etkinse gercek zaman: oynatici kendi is parcaciginda gercek saatle ilerler
    if (rt.media && MediaNextDue(rt) >= 0) {
      double now = rt.Now();
      if (due > now) Sleep(DWORD(std::min(50.0, due - now)));
      due = std::max(due, rt.Now());
    }
    if (getenv("MER_RUNNER_DEBUG") && i % 25 == 0) { std::wstring o; rt.EvalForTest(L"typeof ev==='undefined'?'':ev.join(',')+' t='+(typeof v!=='undefined'?v.currentTime:'')", o); printf("[%d] due=%.0f %s\n", i, due - rt.Now(), U8(o).c_str()); fflush(stdout); }
    rt.RunDueTimers(due);
    // medya testleri: sonuc hazirsa dur (oynatici etkin kalsa bile)
    if (rt.media && i % 10 == 0) { std::wstring o; rt.EvalForTest(L"0", o); if (o.find(L"GECTI") != std::wstring::npos || o.find(L"HATALAR") != std::wstring::npos) break; }
    if (rt.CellCount() > cellsMax) cellsMax = rt.CellCount();
  }
  rt.EvalForTest(L"result", out);
  for (auto& l : rt.consoleLines) printf("%s\n", U8(l).c_str());
  if (dom) printf("[gosterilen video karesi: %d]\n", g_frames.load());
  printf("[hucre: baslangic %zu, en fazla %zu, son %zu]\n", cells0, cellsMax, rt.CellCount());
  printf("%s => %s\n", ok ? "OK" : "FAIL", U8(out).c_str());
  return ok && out.find(L"GECTI") != std::wstring::npos ? 0 : 1;
}
