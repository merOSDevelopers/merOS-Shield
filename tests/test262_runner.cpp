// test262 kosucusu: her test yeni bir merJS Runtime'inda (tek surec)
// test262 deposu: https://github.com/tc39/test262 (harness/ ve test/ klasorleri gerekir)
// Liste: find test -name "*.js" ! -name "*_FIXTURE*" | sort > liste.txt
// Ozet: cut -f2 sonuc.tsv | sort | uniq -c
// kullanim: t262 <test262 kok> <liste dosyasi> > sonuc.tsv   (satir: yol \t PASS|FAIL|SKIP \t ayrinti)
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "js.h"
#include "util.h"
using namespace mer;
static std::string ReadFile(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream ss; ss << f.rdbuf(); return ss.str(); }
struct H : js::Host {
    std::vector<std::wstring> logs;
    void Log(int l, const std::wstring& m) override { if (l == 2) logs.push_back(m); }
    void Navigate(const std::wstring&) override {}
    std::wstring PageUrl() override { return L"https://test262/"; }
    std::wstring Resolve(const std::wstring& r) override { return r; }
    void ViewportSize(double& w, double& h) override { w = 800; h = 600; }
    bool NodeRect(const mer::Node*, double&, double&, double&, double&) override { return false; }
    void SetUrlNoNav(const std::wstring&) override {}
    void HistoryGo(int) override {}
    void RequestScript(mer::Node*, const std::wstring&) override {}
    void SubmitForm(mer::Node*, mer::Node*) override {}
};
static std::vector<std::string> ListField(const std::string& meta, const std::string& key) {
    std::vector<std::string> out;
    size_t p = meta.find("\n" + key + ":");
    if (p == std::string::npos) { if (meta.rfind(key + ":", 0) == 0) p = 0; else return out; } else p++;
    size_t e = meta.find('\n', p);
    std::string line = meta.substr(p + key.size() + 1, e - p - key.size() - 1);
    size_t lb = line.find('[');
    if (lb != std::string::npos) {
        std::string in = line.substr(lb + 1, line.find(']') - lb - 1);
        std::stringstream ss(in); std::string t;
        while (std::getline(ss, t, ',')) { size_t a = t.find_first_not_of(" \t"), b = t.find_last_not_of(" \t\r"); if (a != std::string::npos) out.push_back(t.substr(a, b - a + 1)); }
        return out;
    }
    // YAML listesi
    size_t q = e + 1;
    while (q < meta.size()) {
        size_t le = meta.find('\n', q); if (le == std::string::npos) le = meta.size();
        std::string l = meta.substr(q, le - q);
        size_t d = l.find_first_not_of(" \t");
        if (d == std::string::npos || l[d] != '-') break;
        std::string v = l.substr(d + 1); size_t a = v.find_first_not_of(" \t"), b = v.find_last_not_of(" \t\r");
        if (a != std::string::npos) out.push_back(v.substr(a, b - a + 1));
        q = le + 1;
    }
    return out;
}
int main(int argc, char** argv) {
    std::string root = argv[1];
    std::ifstream lf(argv[2]);
    std::set<std::string> skipFeat = {"Temporal", "decorators", "Atomics", "SharedArrayBuffer", "tail-call-optimization", "ShadowRealm",
        "import-assertions", "import-attributes", "json-modules", "source-phase-imports", "regexp-modifiers", "regexp-v-flag", "Array.fromAsync",
        "explicit-resource-management", "Float16Array", "uint8array-base64", "RegExp.escape", "Math.sumPrecise", "Error.isError", "upsert",
        "iterator-sequencing", "canonical-tz", "Intl.Locale-info", "legacy-regexp", "cross-realm", "IsHTMLDDA", "host-gc-required", "caller", "Atomics.waitAsync",
        "arraybuffer-transfer", "resizable-arraybuffer", "promise-try", "iterator-helpers", "set-methods", "await-dictionary", "immutable-arraybuffer"};
    std::map<std::string, std::string> harness;
    std::string path;
    while (std::getline(lf, path)) {
        std::string src = ReadFile(root + "/" + path);
        size_t ms = src.find("/*---"), me = src.find("---*/");
        std::string meta = ms != std::string::npos && me != std::string::npos ? src.substr(ms + 5, me - ms - 5) : "";
        auto flags = ListField(meta, "flags");
        auto includes = ListField(meta, "includes");
        auto features = ListField(meta, "features");
        std::set<std::string> fl(flags.begin(), flags.end());
        std::string skip;
        for (auto& f : features) if (skipFeat.count(f)) skip = f;
        if (fl.count("module")) skip = "module";
        if (!skip.empty()) { printf("%s\tSKIP\t%s\n", path.c_str(), skip.c_str()); fflush(stdout); continue; }
        std::string negPhase, negType;
        size_t np = meta.find("negative:");
        if (np != std::string::npos) {
            size_t pp = meta.find("phase:", np), tp = meta.find("type:", np);
            if (pp != std::string::npos) { size_t e = meta.find('\n', pp); negPhase = meta.substr(pp + 6, e - pp - 6); negPhase.erase(0, negPhase.find_first_not_of(" ")); while (!negPhase.empty() && (negPhase.back() == '\r' || negPhase.back() == ' ')) negPhase.pop_back(); }
            if (tp != std::string::npos) { size_t e = meta.find('\n', tp); negType = meta.substr(tp + 5, e - tp - 5); negType.erase(0, negType.find_first_not_of(" ")); while (!negType.empty() && (negType.back() == '\r' || negType.back() == ' ')) negType.pop_back(); }
        }
        std::string pre;
        if (!fl.count("raw")) {
            std::vector<std::string> inc = {"assert.js", "sta.js"};
            if (fl.count("async")) inc.push_back("doneprintHandle.js");
            inc.insert(inc.end(), includes.begin(), includes.end());
            for (auto& i : inc) { if (!harness.count(i)) harness[i] = ReadFile(root + "/harness/" + i); pre += harness[i] + "\n"; }
        }
        std::string full = (fl.count("onlyStrict") ? "\"use strict\";\n" : "") + pre + src;
        std::wstring w = FromUtf8((const uint8_t*)full.data(), full.size());
        std::string result, detail;
        {
            H h;
            js::Runtime rt;
            rt.stepBudget = 30000000;
            rt.maxCells = 3000000;
            rt.host = &h;   // AttachDocument olmadan yalnizca log
            rt.RunScript(L"var print = function (m) { console.log(String(m)); };", L"pre");
            bool ok = rt.RunScript(w, L"test");
            for (int i = 0; i < 200 && rt.NextTimerDue() >= 0; i++) rt.RunDueTimers(rt.Now() + 1e9);
            std::string err = h.logs.empty() ? "" : ToUtf8(h.logs[0]);
            if (fl.count("async")) {
                bool done = false, fail = false;
                for (auto& l : rt.consoleLines) { std::string s = ToUtf8(l); if (s.find("Test262:AsyncTestComplete") != std::string::npos) done = true; if (s.find("Test262:AsyncTestFailure") != std::string::npos) { fail = true; detail = s; } }
                if (!ok) { result = "FAIL"; detail = err; }
                else if (fail) result = "FAIL";
                else if (!done) { result = "FAIL"; detail = "async tamamlanmadi " + err; }
                else result = "PASS";
            } else if (!negType.empty()) {
                if (ok) { result = "FAIL"; detail = "beklenen " + negType + " (" + negPhase + ") atilmadi"; }
                else if (err.find(negType) != std::string::npos) result = "PASS";
                else { result = "FAIL"; detail = "beklenen " + negType + ", gelen: " + err; }
            } else {
                if (ok) result = "PASS"; else { result = "FAIL"; detail = err; }
            }
        }
        for (auto& c : detail) if (c == '\n' || c == '\t') c = ' ';
        if (detail.size() > 300) detail.resize(300);
        printf("%s\t%s\t%s\n", path.c_str(), result.c_str(), detail.c_str());
        fflush(stdout);
    }
}
