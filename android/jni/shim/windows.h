#pragma once
// Yalnizca Linux'ta profil olcumu icin: merJS'in kullandigi birkac Windows API'si
#include <cwchar>
#include <cstdio>
#include <string>
typedef unsigned long DWORD;
typedef int BOOL;
#define CP_UTF8 65001
inline int WideCharToMultiByte(unsigned, unsigned long, const wchar_t* w, int n, char* out, int cap, const char*, BOOL*) {
    std::string s;
    if (n < 0) n = int(wcslen(w)) + 1;
    for (int i = 0; i < n; i++) {
        unsigned cp = unsigned(w[i]);
        if (cp < 0x80) s += char(cp);
        else if (cp < 0x800) { s += char(0xC0 | (cp >> 6)); s += char(0x80 | (cp & 63)); }
        else if (cp < 0x10000) { s += char(0xE0 | (cp >> 12)); s += char(0x80 | ((cp >> 6) & 63)); s += char(0x80 | (cp & 63)); }
        else { s += char(0xF0 | (cp >> 18)); s += char(0x80 | ((cp >> 12) & 63)); s += char(0x80 | ((cp >> 6) & 63)); s += char(0x80 | (cp & 63)); }
    }
    if (!out || cap == 0) return int(s.size());
    int k = int(s.size()) < cap ? int(s.size()) : cap;
    for (int i = 0; i < k; i++) out[i] = s[i];
    return k;
}
template <size_t N, class... A> int swprintf_s(wchar_t (&b)[N], const wchar_t* f, A... a) { return swprintf(b, N, f, a...); }
// Ortam degiskenleri: Android'de yalnizca test kancalari icin kullanilir; hep "yok" doner
inline DWORD GetEnvironmentVariableW(const wchar_t*, wchar_t* buf, DWORD n) { if (buf && n) buf[0] = 0; return 0; }
