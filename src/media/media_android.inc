// merOS Shield Android: medya arka uclari (media_player.cpp icinden, mer::media::{anonim} ad alaninda dahil edilir)
// H.264 ve AAC: NDK MediaCodec (telefonun donanim cozuculeri). Ses cikisi: AAudio.
// Kutuphaneler calisma aninda dlopen ile acilir (derleme icin NDK baslik/stub gerekmez).
// Arayuzler Windows surumuyle (H264Dec / AacDec / WaveOut) birebir aynidir; oynatici dongusu ortaktir.

// ---------------- NDK islevleri ----------------
struct AMediaCodec;
struct AMediaFormat;
struct AAudioStreamBuilder;
struct AAudioStream;
struct AMediaCodecBufferInfo { int32_t offset; int32_t size; int64_t presentationTimeUs; uint32_t flags; };
typedef int32_t (*AAudioDataCb)(AAudioStream*, void*, void*, int32_t);
typedef void (*AAudioErrorCb)(AAudioStream*, void*, int32_t);

struct Ndk {
    bool ok = false;
    // libmediandk
    AMediaCodec* (*codecCreateByType)(const char*);
    int (*codecConfigure)(AMediaCodec*, const AMediaFormat*, void*, void*, uint32_t);
    int (*codecStart)(AMediaCodec*);
    int (*codecStop)(AMediaCodec*);
    int (*codecDelete)(AMediaCodec*);
    int (*codecFlush)(AMediaCodec*);
    ssize_t (*codecDequeueIn)(AMediaCodec*, int64_t);
    uint8_t* (*codecGetIn)(AMediaCodec*, size_t, size_t*);
    int (*codecQueueIn)(AMediaCodec*, size_t, off_t, size_t, uint64_t, uint32_t);
    ssize_t (*codecDequeueOut)(AMediaCodec*, AMediaCodecBufferInfo*, int64_t);
    uint8_t* (*codecGetOut)(AMediaCodec*, size_t, size_t*);
    int (*codecReleaseOut)(AMediaCodec*, size_t, bool);
    AMediaFormat* (*codecOutFormat)(AMediaCodec*);
    AMediaFormat* (*fmtNew)();
    int (*fmtDelete)(AMediaFormat*);
    void (*fmtSetString)(AMediaFormat*, const char*, const char*);
    void (*fmtSetInt32)(AMediaFormat*, const char*, int32_t);
    void (*fmtSetBuffer)(AMediaFormat*, const char*, const void*, size_t);
    bool (*fmtGetInt32)(AMediaFormat*, const char*, int32_t*);
    // libaaudio
    int32_t (*aCreateBuilder)(AAudioStreamBuilder**);
    void (*aSetRate)(AAudioStreamBuilder*, int32_t);
    void (*aSetChannels)(AAudioStreamBuilder*, int32_t);
    void (*aSetFormat)(AAudioStreamBuilder*, int32_t);
    void (*aSetPerf)(AAudioStreamBuilder*, int32_t);
    void (*aSetUsage)(AAudioStreamBuilder*, int32_t);          // API 28 (yoksa atlanir)
    void (*aSetContent)(AAudioStreamBuilder*, int32_t);        // API 28
    void (*aSetDataCb)(AAudioStreamBuilder*, AAudioDataCb, void*);
    void (*aSetErrorCb)(AAudioStreamBuilder*, AAudioErrorCb, void*);
    int32_t (*aOpen)(AAudioStreamBuilder*, AAudioStream**);
    int32_t (*aDeleteBuilder)(AAudioStreamBuilder*);
    int32_t (*aStart)(AAudioStream*);
    int32_t (*aPause)(AAudioStream*);
    int32_t (*aStop)(AAudioStream*);
    int32_t (*aClose)(AAudioStream*);
    int32_t (*aGetRate)(AAudioStream*);
    int64_t (*aFramesRead)(AAudioStream*);
    int32_t (*aTimestamp)(AAudioStream*, clockid_t, int64_t*, int64_t*);
};
Ndk g_ndk;

bool NdkLoad() {
    static std::once_flag once;
    std::call_once(once, []() {
        void* m = dlopen("libmediandk.so", RTLD_NOW);
        void* a = dlopen("libaaudio.so", RTLD_NOW);
        if (!m) return;
        bool ok = true;
        auto L = [&](void* lib, const char* n, bool required = true) -> void* {
            void* f = lib ? dlsym(lib, n) : nullptr;
            if (!f && required) ok = false;
            return f;
        };
#define NDK(field, lib, name) *reinterpret_cast<void**>(&g_ndk.field) = L(lib, name);
#define NDK_OPT(field, lib, name) *reinterpret_cast<void**>(&g_ndk.field) = L(lib, name, false);
        NDK(codecCreateByType, m, "AMediaCodec_createDecoderByType")
        NDK(codecConfigure, m, "AMediaCodec_configure")
        NDK(codecStart, m, "AMediaCodec_start")
        NDK(codecStop, m, "AMediaCodec_stop")
        NDK(codecDelete, m, "AMediaCodec_delete")
        NDK(codecFlush, m, "AMediaCodec_flush")
        NDK(codecDequeueIn, m, "AMediaCodec_dequeueInputBuffer")
        NDK(codecGetIn, m, "AMediaCodec_getInputBuffer")
        NDK(codecQueueIn, m, "AMediaCodec_queueInputBuffer")
        NDK(codecDequeueOut, m, "AMediaCodec_dequeueOutputBuffer")
        NDK(codecGetOut, m, "AMediaCodec_getOutputBuffer")
        NDK(codecReleaseOut, m, "AMediaCodec_releaseOutputBuffer")
        NDK(codecOutFormat, m, "AMediaCodec_getOutputFormat")
        NDK(fmtNew, m, "AMediaFormat_new")
        NDK(fmtDelete, m, "AMediaFormat_delete")
        NDK(fmtSetString, m, "AMediaFormat_setString")
        NDK(fmtSetInt32, m, "AMediaFormat_setInt32")
        NDK(fmtSetBuffer, m, "AMediaFormat_setBuffer")
        NDK(fmtGetInt32, m, "AMediaFormat_getInt32")
        bool mediaOk = ok;
        NDK(aCreateBuilder, a, "AAudio_createStreamBuilder")
        NDK(aSetRate, a, "AAudioStreamBuilder_setSampleRate")
        NDK(aSetChannels, a, "AAudioStreamBuilder_setChannelCount")
        NDK(aSetFormat, a, "AAudioStreamBuilder_setFormat")
        NDK(aSetPerf, a, "AAudioStreamBuilder_setPerformanceMode")
        NDK_OPT(aSetUsage, a, "AAudioStreamBuilder_setUsage")
        NDK_OPT(aSetContent, a, "AAudioStreamBuilder_setContentType")
        NDK(aSetDataCb, a, "AAudioStreamBuilder_setDataCallback")
        NDK(aSetErrorCb, a, "AAudioStreamBuilder_setErrorCallback")
        NDK(aOpen, a, "AAudioStreamBuilder_openStream")
        NDK(aDeleteBuilder, a, "AAudioStreamBuilder_delete")
        NDK(aStart, a, "AAudioStream_requestStart")
        NDK(aPause, a, "AAudioStream_requestPause")
        NDK(aStop, a, "AAudioStream_requestStop")
        NDK(aClose, a, "AAudioStream_close")
        NDK(aGetRate, a, "AAudioStream_getSampleRate")
        NDK(aFramesRead, a, "AAudioStream_getFramesRead")
        NDK(aTimestamp, a, "AAudioStream_getTimestamp")
#undef NDK
#undef NDK_OPT
        g_ndk.ok = mediaOk;
        if (!ok) g_ndk.aCreateBuilder = nullptr;   // ses yok: oynatici sistem saatiyle surer
    });
    return g_ndk.ok;
}

const uint32_t kFlagEos = 4;
const ssize_t kTryAgain = -1, kFormatChanged = -2, kBuffersChanged = -3;

int64_t ToUs(double t) { return int64_t(std::llround(std::max(0.0, t) * 1e6)); }

std::vector<uint8_t> StartCode(const std::vector<uint8_t>& nal) {
    std::vector<uint8_t> v = {0, 0, 0, 1};
    v.insert(v.end(), nal.begin(), nal.end());
    return v;
}

// ---------------- H.264 ----------------
class H264Dec {
public:
    ~H264Dec() { Close(); }
    bool Open(const TrackConfig& c, std::string& err) {
        Close();
        if (!g_ndk.ok) { err = "MediaCodec yok"; return false; }
        codec_ = g_ndk.codecCreateByType("video/avc");
        if (!codec_) { err = "H.264 cozucu acilamadi"; return false; }
        AMediaFormat* f = g_ndk.fmtNew();
        g_ndk.fmtSetString(f, "mime", "video/avc");
        g_ndk.fmtSetInt32(f, "width", c.width > 0 ? c.width : 1280);
        g_ndk.fmtSetInt32(f, "height", c.height > 0 ? c.height : 720);
        g_ndk.fmtSetInt32(f, "color-format", 0x7F420888);   // COLOR_FormatYUV420Flexible
        g_ndk.fmtSetInt32(f, "max-input-size", 2 << 20);
        if (!c.sps.empty()) { auto v = StartCode(c.sps[0]); g_ndk.fmtSetBuffer(f, "csd-0", v.data(), v.size()); }
        if (!c.pps.empty()) { auto v = StartCode(c.pps[0]); g_ndk.fmtSetBuffer(f, "csd-1", v.data(), v.size()); }
        int r = g_ndk.codecConfigure(codec_, f, nullptr, nullptr, 0);
        g_ndk.fmtDelete(f);
        if (r != 0 || g_ndk.codecStart(codec_) != 0) { err = "H.264 cozucu yapilandirilamadi"; g_ndk.codecDelete(codec_); codec_ = nullptr; return false; }
        width_ = c.width > 0 ? c.width : 1280;
        height_ = c.height > 0 ? c.height : 720;
        stride_ = width_;
        slice_ = height_;
        color_ = 21;
        cropL_ = cropT_ = 0;
        cropR_ = width_ - 1;
        cropB_ = height_ - 1;
        return true;
    }
    void Close() {
        if (codec_) { g_ndk.codecStop(codec_); g_ndk.codecDelete(codec_); codec_ = nullptr; }
        durs_.clear();
    }
    bool IsOpen() const { return codec_ != nullptr; }
    void Flush() { if (codec_) g_ndk.codecFlush(codec_); durs_.clear(); }
    void Drain() {
        if (!codec_) return;
        ssize_t idx = g_ndk.codecDequeueIn(codec_, 10000);
        if (idx >= 0) g_ndk.codecQueueIn(codec_, size_t(idx), 0, 0, 0, kFlagEos);
    }

    // 1: kabul edildi, 0: cozucu dolu (ayni ornegi sonra tekrar dene), -1: hata
    int Feed(const BufSample& s, const TrackConfig& cfg, std::deque<VFrame>& out) {
        if (!codec_ || !s.data) return -1;
        AvccToAnnexB(cfg, s.data->data(), s.data->size(), s.key, annexb_);
        if (annexb_.empty()) return 1;
        ssize_t idx = g_ndk.codecDequeueIn(codec_, 0);
        if (idx < 0) {
            Pull(out);
            idx = g_ndk.codecDequeueIn(codec_, 2000);
            if (idx < 0) return 0;
        }
        size_t cap = 0;
        uint8_t* dst = g_ndk.codecGetIn(codec_, size_t(idx), &cap);
        if (!dst || cap < annexb_.size()) {
            g_ndk.codecQueueIn(codec_, size_t(idx), 0, 0, ToUs(s.pts), 0);
            return -1;
        }
        memcpy(dst, annexb_.data(), annexb_.size());
        int64_t us = ToUs(s.pts);
        durs_[us] = std::make_pair(s.pts, s.dur);
        if (g_ndk.codecQueueIn(codec_, size_t(idx), 0, annexb_.size(), uint64_t(us), 0) != 0) return -1;
        Pull(out);
        return 1;
    }

    void Pull(std::deque<VFrame>& out) {
        if (!codec_) return;
        for (int guard = 0; guard < 32; guard++) {
            AMediaCodecBufferInfo info = {};
            ssize_t idx = g_ndk.codecDequeueOut(codec_, &info, 0);
            if (idx == kFormatChanged) { ReadFormat(); continue; }
            if (idx == kBuffersChanged) continue;
            if (idx < 0) break;
            if (info.size > 0) {
                size_t cap = 0;
                uint8_t* buf = g_ndk.codecGetOut(codec_, size_t(idx), &cap);
                if (buf && size_t(info.offset) + size_t(info.size) <= cap) Grab(buf + info.offset, size_t(info.size), info.presentationTimeUs, out);
            }
            g_ndk.codecReleaseOut(codec_, size_t(idx), false);
            if (info.flags & kFlagEos) break;
        }
    }

    uint32_t count = 0;   // cozulen kare sayisi

private:
    void ReadFormat() {
        AMediaFormat* f = g_ndk.codecOutFormat(codec_);
        if (!f) return;
        int32_t v = 0;
        if (g_ndk.fmtGetInt32(f, "width", &v) && v > 0) width_ = v;
        if (g_ndk.fmtGetInt32(f, "height", &v) && v > 0) height_ = v;
        stride_ = g_ndk.fmtGetInt32(f, "stride", &v) && v > 0 ? v : width_;
        slice_ = g_ndk.fmtGetInt32(f, "slice-height", &v) && v > 0 ? v : height_;
        if (g_ndk.fmtGetInt32(f, "color-format", &v)) color_ = v;
        int32_t l = 0, t = 0, r = width_ - 1, b = height_ - 1;
        if (g_ndk.fmtGetInt32(f, "crop-left", &v)) l = v;
        if (g_ndk.fmtGetInt32(f, "crop-top", &v)) t = v;
        if (g_ndk.fmtGetInt32(f, "crop-right", &v)) r = v;
        if (g_ndk.fmtGetInt32(f, "crop-bottom", &v)) b = v;
        cropL_ = std::max(0, l);
        cropT_ = std::max(0, t);
        cropR_ = std::min(width_ - 1, std::max(cropL_, int(r)));
        cropB_ = std::min(height_ - 1, std::max(cropT_, int(b)));
        if (stride_ < width_) stride_ = width_;
        if (slice_ < height_) slice_ = height_;
        g_ndk.fmtDelete(f);
    }

    void Grab(const uint8_t* p, size_t n, int64_t us, std::deque<VFrame>& out) {
        VFrame f;
        auto it = durs_.find(us);
        if (it != durs_.end()) { f.pts = it->second.first; f.dur = it->second.second; durs_.erase(it); }
        else { f.pts = double(us) / 1e6; f.dur = 1.0 / 30; }
        // eski (atlanmis) girdilerin kayitlarini temizle
        while (!durs_.empty() && durs_.begin()->first < us - 2000000) durs_.erase(durs_.begin());
        f.w = (cropR_ - cropL_ + 1) & ~1;
        f.h = (cropB_ - cropT_ + 1) & ~1;
        if (f.w <= 0 || f.h <= 0) return;
        f.bt709 = f.h >= 720;
        int stride = stride_, slice = slice_;
        bool planar = color_ == 19 || color_ == 20;   // I420 (yazilim cozucu)
        // bildirilen dilim yuksekligi tampona sigmiyorsa tampondan cikar
        if (size_t(stride) * slice * 3 / 2 > n) slice = int(n * 2 / 3 / size_t(stride));
        if (slice < cropB_ + 1) return;
        f.nv12.resize(size_t(f.w) * f.h * 3 / 2);
        const uint8_t* yp = p + size_t(cropT_) * stride + cropL_;
        for (int y = 0; y < f.h; y++) memcpy(&f.nv12[size_t(y) * f.w], yp + size_t(y) * stride, size_t(f.w));
        uint8_t* duv = f.nv12.data() + size_t(f.w) * f.h;
        if (!planar) {
            const uint8_t* uv = p + size_t(stride) * slice + size_t(cropT_ / 2) * stride + (cropL_ & ~1);
            if (uv + size_t(f.h / 2 - 1) * stride + f.w > p + n) return;
            for (int y = 0; y < f.h / 2; y++) memcpy(duv + size_t(y) * f.w, uv + size_t(y) * stride, size_t(f.w));
        } else {
            int cs = stride / 2;
            const uint8_t* up = p + size_t(stride) * slice + size_t(cropT_ / 2) * cs + cropL_ / 2;
            const uint8_t* vp = p + size_t(stride) * slice + size_t(cs) * (slice / 2) + size_t(cropT_ / 2) * cs + cropL_ / 2;
            if (vp + size_t(f.h / 2 - 1) * cs + f.w / 2 > p + n) return;
            for (int y = 0; y < f.h / 2; y++) {
                uint8_t* d = duv + size_t(y) * f.w;
                const uint8_t* ur = up + size_t(y) * cs;
                const uint8_t* vr = vp + size_t(y) * cs;
                for (int x = 0; x < f.w / 2; x++) { d[2 * x] = ur[x]; d[2 * x + 1] = vr[x]; }
            }
        }
        auto pos = out.end();
        while (pos != out.begin() && (pos - 1)->pts > f.pts) --pos;
        out.insert(pos, std::move(f));
        count++;
    }

    AMediaCodec* codec_ = nullptr;
    int width_ = 0, height_ = 0, stride_ = 0, slice_ = 0, color_ = 21;
    int cropL_ = 0, cropT_ = 0, cropR_ = 0, cropB_ = 0;
    std::vector<uint8_t> annexb_;
    std::map<int64_t, std::pair<double, double>> durs_;
};

// ---------------- AAC ----------------
class AacDec {
public:
    ~AacDec() { Close(); }
    bool Open(const TrackConfig& c, std::string& err) {
        Close();
        if (!g_ndk.ok) { err = "MediaCodec yok"; return false; }
        int rate = c.sampleRate > 0 ? c.sampleRate : 44100;
        int ch = c.channels > 0 ? c.channels : 2;
        codec_ = g_ndk.codecCreateByType("audio/mp4a-latm");
        if (!codec_) { err = "AAC cozucu acilamadi"; return false; }
        AMediaFormat* f = g_ndk.fmtNew();
        g_ndk.fmtSetString(f, "mime", "audio/mp4a-latm");
        g_ndk.fmtSetInt32(f, "sample-rate", rate);
        g_ndk.fmtSetInt32(f, "channel-count", ch);
        g_ndk.fmtSetInt32(f, "is-adts", 0);
        if (!c.asc.empty()) g_ndk.fmtSetBuffer(f, "csd-0", c.asc.data(), c.asc.size());
        int r = g_ndk.codecConfigure(codec_, f, nullptr, nullptr, 0);
        g_ndk.fmtDelete(f);
        if (r != 0 || g_ndk.codecStart(codec_) != 0) { err = "AAC cozucu yapilandirilamadi"; g_ndk.codecDelete(codec_); codec_ = nullptr; return false; }
        outRate = rate;
        outCh = ch;
        asc_ = c.asc;
        return true;
    }
    void Close() { if (codec_) { g_ndk.codecStop(codec_); g_ndk.codecDelete(codec_); codec_ = nullptr; } }
    bool IsOpen() const { return codec_ != nullptr; }
    bool Matches(const TrackConfig& c) const { return codec_ && c.asc == asc_; }
    void Flush() { if (codec_) g_ndk.codecFlush(codec_); }
    // Bir AAC cercevesi -> 16 bit PCM (araya eklenmis kanallar). Cozucu gecikmesi: cikti sonraki cagrilarda gelebilir.
    bool Decode(const BufSample& s, std::vector<int16_t>& pcm) {
        firstPts_ = NAN;
        if (!codec_ || !s.data) return false;
        ssize_t idx = g_ndk.codecDequeueIn(codec_, 5000);
        if (idx < 0) { Pull(pcm, 0); idx = g_ndk.codecDequeueIn(codec_, 20000); }
        if (idx < 0) return false;
        size_t cap = 0;
        uint8_t* dst = g_ndk.codecGetIn(codec_, size_t(idx), &cap);
        size_t n = std::min(cap, s.data->size());
        if (dst) memcpy(dst, s.data->data(), n);
        g_ndk.codecQueueIn(codec_, size_t(idx), 0, dst ? n : 0, uint64_t(ToUs(s.pts)), 0);
        Pull(pcm, 3000);
        return true;
    }
    double FirstPts(double fallback) const { return std::isnan(firstPts_) ? fallback : firstPts_; }
    int outRate = 0, outCh = 0;

private:
    void Pull(std::vector<int16_t>& pcm, int64_t firstWaitUs) {
        for (int guard = 0; guard < 16; guard++) {
            AMediaCodecBufferInfo info = {};
            ssize_t idx = g_ndk.codecDequeueOut(codec_, &info, guard == 0 ? firstWaitUs : 0);
            if (idx == kFormatChanged) {
                AMediaFormat* f = g_ndk.codecOutFormat(codec_);
                int32_t v = 0;
                if (f) {
                    if (g_ndk.fmtGetInt32(f, "sample-rate", &v) && v > 0) outRate = v;
                    if (g_ndk.fmtGetInt32(f, "channel-count", &v) && v > 0) outCh = v;
                    g_ndk.fmtDelete(f);
                }
                continue;
            }
            if (idx == kBuffersChanged) continue;
            if (idx < 0) break;
            if (info.size > 0) {
                size_t cap = 0;
                uint8_t* buf = g_ndk.codecGetOut(codec_, size_t(idx), &cap);
                if (buf && size_t(info.offset) + size_t(info.size) <= cap) {
                    if (std::isnan(firstPts_)) firstPts_ = double(info.presentationTimeUs) / 1e6;
                    size_t k = size_t(info.size) / 2, o = pcm.size();
                    pcm.resize(o + k);
                    memcpy(pcm.data() + o, buf + info.offset, k * 2);
                }
            }
            g_ndk.codecReleaseOut(codec_, size_t(idx), false);
        }
    }
    AMediaCodec* codec_ = nullptr;
    std::vector<uint8_t> asc_;
    double firstPts_ = NAN;
};

// ---------------- AAudio ----------------
// Veri geri cagrisi kendi kuyrugumuzdan okur; "calinan" = aygita verilen gercek ornekler - aygitta bekleyenler.
class WaveOut {
public:
    ~WaveOut() { Close(); }
    bool Open(int rate, int ch) {
        Close();
        if (!g_ndk.aCreateBuilder) return false;
        rate_ = rate;
        ch_ = ch;
        sh_.reset(new Shared());
        sh_->ch = ch;
        if (!OpenStream()) { sh_.reset(); return false; }
        written_ = 0;
        paused_ = true;
        return true;
    }
    void Close() {
        CloseStream();
        sh_.reset();
    }
    bool IsOpen() const { return stream_ != nullptr; }
    int Rate() const { return rate_; }
    int Channels() const { return ch_; }
    void Write(const int16_t* p, size_t samples) {
        if (!stream_ || samples == 0) return;
        CheckDisconnect();
        {
            std::lock_guard<std::mutex> g(sh_->mu);
            sh_->q.insert(sh_->q.end(), p, p + samples);
        }
        written_ += samples / size_t(ch_);
    }
    double QueuedSec() {
        if (!stream_) return 0;
        return double(written_) / rate_ - Played();
    }
    double Played() {
        if (!stream_) return 0;
        CheckDisconnect();
        int64_t real = sh_->consumed.load();
        int64_t pending = lastPending_;
        int64_t pos = 0, ns = 0;
        if (!paused_ && g_ndk.aTimestamp(stream_, CLOCK_MONOTONIC, &pos, &ns) == 0) {
            timespec ts;
            clock_gettime(CLOCK_MONOTONIC, &ts);
            int64_t now = int64_t(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
            double presented = double(pos) + double(now - ns) * devRate_ / 1e9;
            double p = double(g_ndk.aFramesRead(stream_)) - presented;
            pending = int64_t(std::max(0.0, std::min(p, double(devRate_) * 0.5)));
            lastPending_ = pending;
        }
        return double(std::max<int64_t>(0, real - pending)) / rate_;
    }
    void Pause() { if (stream_ && !paused_) { g_ndk.aPause(stream_); paused_ = true; } }
    void Resume() { if (stream_ && paused_) { g_ndk.aStart(stream_); paused_ = false; } }
    void Reset() {
        if (!stream_) return;
        // en guvenilir sifirlama: akisi kapatip yeniden ac (sayaclar sifirlanir)
        int r = rate_, c = ch_;
        float vol = sh_ ? sh_->vol.load() : 1.f;
        Open(r, c);
        if (sh_) sh_->vol = vol;
    }
    void SetVolume(double v) { if (sh_) sh_->vol = float(std::max(0.0, std::min(1.0, v))); }

private:
    struct Shared {
        std::mutex mu;
        std::deque<int16_t> q;
        std::atomic<int64_t> consumed{0};
        std::atomic<float> vol{1.f};
        std::atomic<bool> disconnected{false};
        int ch = 2;
    };

    static int32_t DataCb(AAudioStream*, void* user, void* data, int32_t frames) {
        Shared* s = static_cast<Shared*>(user);
        int16_t* out = static_cast<int16_t*>(data);
        size_t need = size_t(frames) * size_t(s->ch);
        size_t got = 0;
        float vol = s->vol.load();
        {
            std::lock_guard<std::mutex> g(s->mu);
            got = std::min(need, s->q.size());
            got -= got % size_t(s->ch);
            for (size_t i = 0; i < got; i++) out[i] = int16_t(float(s->q[i]) * vol);
            s->q.erase(s->q.begin(), s->q.begin() + ptrdiff_t(got));
        }
        if (got < need) memset(out + got, 0, (need - got) * 2);
        s->consumed += int64_t(got / size_t(s->ch));
        return 0;   // AAUDIO_CALLBACK_RESULT_CONTINUE
    }
    static void ErrorCb(AAudioStream*, void* user, int32_t) { static_cast<Shared*>(user)->disconnected = true; }

    bool OpenStream() {
        AAudioStreamBuilder* b = nullptr;
        if (g_ndk.aCreateBuilder(&b) != 0 || !b) return false;
        g_ndk.aSetRate(b, rate_);
        g_ndk.aSetChannels(b, ch_);
        g_ndk.aSetFormat(b, 1);        // AAUDIO_FORMAT_PCM_I16
        g_ndk.aSetPerf(b, 10);         // AAUDIO_PERFORMANCE_MODE_NONE
        if (g_ndk.aSetUsage) g_ndk.aSetUsage(b, 1);       // AAUDIO_USAGE_MEDIA
        if (g_ndk.aSetContent) g_ndk.aSetContent(b, 3);   // AAUDIO_CONTENT_TYPE_MOVIE
        g_ndk.aSetDataCb(b, DataCb, sh_.get());
        g_ndk.aSetErrorCb(b, ErrorCb, sh_.get());
        AAudioStream* s = nullptr;
        int32_t r = g_ndk.aOpen(b, &s);
        g_ndk.aDeleteBuilder(b);
        if (r != 0 || !s) return false;
        stream_ = s;
        devRate_ = g_ndk.aGetRate(s);
        if (devRate_ <= 0) devRate_ = rate_;
        lastPending_ = 0;
        return true;
    }
    void CloseStream() {
        if (!stream_) return;
        g_ndk.aStop(stream_);
        g_ndk.aClose(stream_);
        stream_ = nullptr;
    }
    // kulaklik takilip cikarildiginda akis kopar: ayni kuyrukla yeniden ac
    void CheckDisconnect() {
        if (!sh_ || !sh_->disconnected.exchange(false)) return;
        bool wasPlaying = !paused_;
        CloseStream();
        if (OpenStream() && wasPlaying) { g_ndk.aStart(stream_); paused_ = false; }
        else paused_ = true;
    }

    std::unique_ptr<Shared> sh_;
    AAudioStream* stream_ = nullptr;
    int rate_ = 44100, ch_ = 2, devRate_ = 44100;
    bool paused_ = true;
    size_t written_ = 0;
    int64_t lastPending_ = 0;
};
