# merOS Shield — Kendi Motoruyla Web Tarayıcısı

[English](README.md) · **Türkçe**

**merOS Shield**, Windows 11 için güvenlik ve hız odaklı bir tarayıcıdır. Kendi çizim motoru (**MerEngine**) ve kendi JavaScript motoru (**merJS**) ile çalışır; Chromium, WebView2, Trident, Gecko, V8 ya da başka hiçbir hazır tarayıcı çalışma zamanı kullanmaz.

![Önizleme](docs/onizleme.png)

---

## Derleme (Visual Studio 2019)

1. `merOSShield.sln` dosyasını açın.
2. Araç çubuğundan **Release** ve **x64** seçin.
3. `merOSShield` projesine sağ tıklayın → **Set as Startup Project**.
4. **F5** (ya da Build Solution).

**Çıktı:** `bin\x64\Release\merOSShield.exe` (statik CRT, tek dosya).
Üçüncü taraf kütüphane ya da NuGet paketi yok; MSVC v142 + Windows 10 SDK (10.0.19041.0 veya üstü) yeterli.

**Testler:**
- `JsTests` — merJS, DOM API'leri, fetch/XHR, TypedArray, Intl ve i18n testleri.
- `EngineTests` — HTML ayrıştırıcı, CSS (seçiciler, calc/min/max/clamp, @media, grid alanları) ve yerleşim regresyon testleri.

---

## Gerçek tarayıcı deneyimi

### Arayüz (merOS tasarım dili)
Masaüstü ve Android sürümü aynı görsel dili paylaşır: kalkan-“m” logosu, mavi-mor vurgu, yuvarlak “hap” öğeler.
- **Komuta şeridi (üst satır):** solda merOS logosu (uygulama menüsü), geri / ileri / yenile / ana sayfa tek bir kapsülde, ortada adres alanı, sağda JS anahtarı, konsol ve pencere düğmeleri.
- **Adres alanı:** solda güvenlik simgesi (kilit = HTTPS, uyarı = HTTP, logo = dahili sayfa, belge = yerel dosya), sağda **Kalkan sayacı** — bu sayfada engellenen izleyici/reklam isteği sayısı.
- **Sekmeler adres satırının altında**, yuvarlak kartlar olarak; sağ uçta tüm sekmelerin listesi. Yer imi çubuğu yok: kısayollar ana sayfada.
- **Tema** Windows'un uygulama temasını (açık/koyu) izler; değişince anında uygulanır, ana sayfa ve hata sayfaları da birlikte değişir.
- Sayfada bul ve “sayfa yanıt vermiyor” uyarısı sayfanın üstünde ince, sakin şeritler olarak açılır.

### Sekmeler
- Sekme şeridi: başlık, site simgesi (HTTPS yeşil, YouTube kırmızı, yüklenirken mavi halka), kapatma düğmesi, **+** yeni sekme.
- Her sekmenin kendi geçmişi, kaydırma konumu ve iptal belirteci vardır; bir sekmeyi kapatmak yalnızca onun indirmelerini durdurur.
- Arka plandaki sekmeler yüklenmeye devam eder; JS zamanlayıcıları sekme öne gelene kadar bekletilir (pil ve işlemci dostu).
- **Ctrl + tık** ya da **orta tık**: bağlantıyı arka plan sekmesinde açar (sırayla dizilir). **Ctrl + Shift + tık**: ön planda açar.
- Sekme şeridinde orta tık sekmeyi kapatır, boş alana çift tık yeni sekme açar, fare tekerleği sekmeler arasında gezer.

### Sayfada bul, seçim, kopyalama
- **Ctrl + F**: bulma çubuğu; tüm eşleşmeler sarı, geçerli eşleşme turuncu vurgulanır, sayaç (ör. `2/7`). Enter / Shift+Enter / F3 ile ileri-geri. Satırlar ve kelimeler arasında da eşleşir.
- Fareyle sürükleyerek metin seçimi, çift tıkla kelime seçimi, Shift+tık ile seçimi genişletme, **Ctrl + A** tümünü seç, **Ctrl + C** kopyala.
- **Sağ tık menüsü**: bağlantıyı yeni/arka plan sekmesinde aç, bağlantı adresini kopyala, kopyala, seçili metni web'de ara, geri/ileri/yenile, sayfa kaynağı, ekran görüntüsü, konsol.
- **Ctrl + U**: renklendirilmiş, satır numaralı sayfa kaynağı yeni sekmede.
- Yumuşak (animasyonlu) kaydırma: tekerlek, ok tuşları, PgUp/PgDn, Boşluk, Home/End.

### YouTube
YouTube'un masaüstü sitesi onlarca megabayt JavaScript (Polymer, Custom Elements, Shadow DOM, MSE) ister. merOS Shield bunun yerine sayfanın sunucudan gelen verisini (`ytInitialData` / `ytInitialPlayerResponse`) okur ve kendi motoruyla **hafif, reklamsız, izleyicisiz** bir YouTube görünümü çizer:
- Görünüm seçimi `about:youtube` sayfasından: **hafif merOS görünümü** (aşağıda) ya da YouTube'un kendi arayüzü (sitenin kendi JavaScript'i, deneysel).
- **Hibrit oynatıcı (v6.4):** YouTube'un kendi arayüzünde de video, motorun yerel oynatıcısıyla (aşağıdaki `meros-yt:` akışı) oynar. YouTube'un kendi oynatıcı betiği yeni akış/koruma protokolleri yüzünden merJS'te "Bir hata oluştu" verdiğinden, izleme sayfasında `#movie_player` alanının üzerine yerel oynatıcı yerleştirilir (oynat/duraklat, zaman, arama çubuğu, ses, kalite; `&t=` başlangıç zamanı). YouTube'un kendi videosu susturulup durdurulur; sayfa içi gezinmede (SPA) video değişince oynatıcı da değişir.
- Ana sayfa, arama, kanal, oynatma listesi ve video sayfası (açıklama, kanal, izlenme, önerilen videolar).
- Çerez izin penceresi otomatik reddedilir (`SOCS`), oturum ya da izleyici çerezi gönderilmez.
- **Video sayfa içinde, motorun kendi oynatıcısıyla oynar** (`src/media/yt_stream.*`): YouTube'un 10 MB'lık oynatıcı betiği çalıştırılmaz.
  1. InnerTube `player` isteği **visionOS istemcisi** kimliğiyle yapılır (NewPipe'ın Ekim 2026'daki yöntemi). Bu istemci doğrudan oynatma adresleri verir: imza çözme, `n` parametresi çözme ya da PO token gerekmez — merOS hiçbir şifreleme/koruma çözmez.
  2. H.264 (`avc1`) video + AAC (`mp4a.40.2`) ses DASH biçimleri seçilir (varsayılan en fazla 720p; kontrol çubuğundaki düğmeyle 360/480/720/1080).
  3. `sidx` dizininden bölümler bulunur; `range=` istekleriyle oynatma noktasının ~60 sn önü tamponlanır, 30 sn gerisi bellekten atılır. Arama (ilerleme çubuğuna tıklama) o noktanın bölümünden indirmeye başlar.
  4. Örnekler motorun MSE iz arabelleklerine girer ve Media Foundation ile çözülür (sistem kodlayıcıları, ek kütüphane yok).
- Kontroller: oynat/duraklat (videoya ya da düğmeye tıkla), zaman, tamponlu/oynatılan çubuk, sessiz, kalite. Oynatılamayan videolarda (yaş sınırı, canlı yayın, yalnızca VP9) neden yazılır ve “Sistem tarayıcısında aç” bağlantısı çıkar.
- `meros-yt:` kaynağı yalnızca merOS YouTube sayfalarında kabul edilir; başka siteler bu yolu kullanamaz.

> Not: Bu, NewPipe/FreeTube gibi üçüncü taraf YouTube istemcilerinin yöntemidir. YouTube'un kullanım koşulları resmî oynatıcı dışındaki erişimi hoş görmez ve YouTube iç API'sini sık sık değiştirir; böyle bir değişiklikte yalnızca `yt_stream.cpp`'deki istemci bilgileri güncellenir. İndirme özelliği yoktur, video yalnızca izlenir.
- Testler: `yt_stream_test tests/yt` (gerçek bir visionOS yanıtı, sidx, sahte ağ ile tamponlama/arama/bellek), `tests/manual/yt_probe.py` (gerçek YouTube'a aynı isteklerle deneme).

---

## Kısayollar ve komut satırı

| Kısayol | İşlem |
|---|---|
| **Ctrl + T** / **Ctrl + W** | Yeni sekme / sekmeyi kapat |
| **Ctrl + Shift + T** | Kapatılan sekmeyi geri aç |
| **Ctrl + Tab** / **Ctrl + Shift + Tab** / **Ctrl + PgDn/PgUp** | Sonraki / önceki sekme |
| **Ctrl + 1…8** / **Ctrl + 9** | N. sekme / son sekme |
| **Ctrl + F** / **F3** | Sayfada bul / sonraki eşleşme |
| **Ctrl + A** / **Ctrl + C** | Tümünü seç / kopyala |
| **Ctrl + U** | Sayfa kaynağı |
| **Ctrl + L** / **F6** / **Alt + D** | Adres çubuğu |
| **F5** / **Ctrl + R** | Yenile |
| **F12** / **Ctrl + Shift + J** | Geliştirici konsolu |
| **Ctrl + Shift + S** | Tam sayfa ekran görüntüsü (Resimler klasörüne PNG) |
| **Ctrl + Shift + D** | Sayfa dökümü (HTML, CSS, konsol, görüntü → Belgeler\merOS-Dokum-…) |
| **Alt + ← / →**, Geri tuşu | Geri / ileri |
| **Alt + Home** | Ana sayfa |
| **Ctrl + artı / eksi / 0**, Ctrl + tekerlek | Yakınlaştır / uzaklaştır / sıfırla |

**Komut satırı:**
```cmd
merOSShield.exe [--window 1400x900] [--newtab <adres>]... [--snapshot cikti.png] [adres veya dosya]
```
`--snapshot` sayfayı yükler, tam sayfa PNG kaydeder ve kapanır (test/otomasyon). `--newtab` ek sekmeler açar.

---

## Mimari

```
Adres ──► [Ağ] WinHTTP + SChannel (HTTP/2, gzip, TLS 1.2/1.3) ──► arka plan iş parçacığı (sekme belirteciyle iptal)
            │
            ▼
         [HTML ayrıştırıcı] ──► DOM
            │      ├─ CSS (@import dahil) ┐ paralel indirme, izleyiciler engellenir
            │      └─ Betikler             ┘
            ▼
         [merJS] belge sırasıyla klasik betikler + ES modülleri
            ▼
         [Stil] kaskad, kalıtım, var(), calc/min/max/clamp, @media (gerçek görünür alan), @supports, @container
            ▼
         [Yerleşim] blok, satır içi, float, mutlak/sabit konum, z-index, liste, tablo, flex, grid (alanlar, auto-fill)
            ▼
         [Çizim] Direct2D + DirectWrite, WIC resimleri, kendi SVG çiziciği, maske (renkli simge) desteği
```

| Dosya | Görev |
|---|---|
| `src/html.cpp`, `dom.*` | HTML ayrıştırıcı, DOM |
| `src/css.*`, `style.*` | CSS ayrıştırma, seçiciler (:is/:where/:has/:nth-*), kaskad |
| `src/layout.*` | Platformdan bağımsız yerleşim motoru |
| `src/svg.*` | Kendi SVG ayrıştırıcı ve çiziciği |
| `src/view.*` | Direct2D çizim, yumuşak kaydırma, seçim, sayfada bul, tıklama |
| `src/images.*` | WIC resim çözme ve önbellek |
| `src/net.*`, `blocklist.*` | WinHTTP istemcisi, file://, reklam/izleyici engelleyici |
| `src/json.*`, `youtube.*` | Sınırlı JSON ayrıştırıcı ve merOS YouTube görünümü |
| `src/js/` | **merJS**: ayrıştırıcı, yorumlayıcı, coroutine makinesi (async/await, üreteçler), merRx regex motoru (`js_regex.h`), Proxy/Reflect, çöp toplayıcı, DOM bağları, fetch/XHR, Intl |
| `src/i18n.*` | Türkçe / İngilizce arayüz |
| `src/main.cpp` | Pencere, sekmeler, sekme iş parçacıkları (olay döngüsü, donma bekçisi), gezinme, formlar, güvenlik politikaları |

### Sekme yalıtımı: donan sekme tarayıcıyı dondurmaz

Her sekmenin sayfası **kendi iş parçacığında** yaşar: DOM, stil hesabı, merJS ve yerleşim yalnızca orada çalışır. Arayüz iş parçacığı (pencere, sekme şeridi, adres çubuğu, çizim, kaydırma) hiçbir zaman bir sekmeyi beklemez:

- **Yerleşim yayımlama:** sekme her yerleşimi değişmez bir kopya (`shared_ptr<const PageLayout>`) olarak yayımlar; arayüz son kopyayı çizer. Sekme meşgulken bile kaydırma, seçim, sayfada bul, sekme değiştirme ve kapatma anında çalışır.
- **Görev kuyrukları:** tıklama, yazma, tuşlar, ağ/resim/CSS/betik sonuçları sekmenin kuyruğuna girer; sekmeden arayüze giden istekler (başlık, adres, gezinme, odak, konsol) ayrı bir arayüz kuyruğundan geçer. Paylaşılan tek yapılar kısa kilitlerle korunur (resim deposu, metin ölçer) ve kilit asla betik çalışırken tutulmaz.
- **Video** kareleri doğrudan paylaşılan resim deposuna yazılır; sayfanın betiği meşgulken de video akmaya devam eder.
- **Donma bekçisi:** bir görev 5 saniyeden uzun sürerse ya da kullanıcının tıklaması/tuşu 5 saniyedir işlenmediyse sekme başlığında *(Yanıt vermiyor)* yazar ve sayfanın üstünde **“Bu sayfa yanıt vermiyor — Bekle / Sayfayı durdur”** çubuğu çıkar. Yüklenirken donan sayfalar (ör. satır içi sonsuz döngü) için de çalışır.
- **Sayfayı durdur:** merJS her 4096 adımda sekmenin kesme bayrağını okur; çalışan betik güvenle kesilir (iş parçacığı öldürülmez), sayfa görünür ve kaydırılabilir kalır, bağlantılar ve formlar betiksiz çalışır. Sekmeyi kapatmak ya da başka adrese gitmek de donmuş betiği keser.
- **Bellek koruması:** tek bir betik görevi süreç belleğini fiziksel belleğin yarısının (en fazla 4 GB) üstüne çıkarırsa betik durdurulur; diğer sekmeler ve bilgisayar etkilenmez.
- Sekmeler artık arayüzü kilitlemediği için betik başına adım bütçesi 60 milyondan 1,5 milyara çıkarıldı (ağır sitelerin ilk yükleme betikleri yarıda kesilmez); asıl karar kullanıcının (“Sayfayı durdur”).
- Arka plandaki sekmelerin zamanlayıcıları eskisi gibi durur; ön plana gelince sürer.

### merJS: async/await ve üreteçler

`async` fonksiyonlar, üreteçler (`function*`) ve async üreteçler (`async function*`) gerçekten **askıya alınıp sürdürülür**:

- `await`, zamanlayıcı, `fetch` ya da ağ bekleyen Promise'lerde de çalışır; fonksiyon bekler, sayfa donmaz, diğer işler sürer.
- Mikro görev sırası V8 ile aynıdır (400 rastgele programda Node.js çıktısıyla birebir karşılaştırıldı).
- Üreteçler tembeldir: `while (true) yield i++` gibi sonsuz üreteçler, `next(v)`, `throw()`, `return()` (finally blokları çalışır), `yield*`.
- `for await (... of ...)`, async üreteç istek kuyruğu, `Symbol.asyncIterator`.

**Nasıl çalışır:** async/üreteç gövdesi, C++ yığını yerine GC'nin izlediği açık bir çerçeve yığınında (`Coro::frames`, `src/js/js_interp.cpp` → *Coroutine makinesi*) yürütülür. `await`/`yield` noktasında tüm durum (ara değerler dahil) bu çerçevelerde kalır. Ayrıştırıcı her düğüme `sus` bayrağı koyar; alt ağacında `await`/`yield` olmayan kod eski hızlı özyinelemeli yoldan çalışır, yani normal kod yavaşlamaz.

JS testleri: `tests/js/core.js`, `tests/js/async.js` (`tests/js_runner.cpp` ile çalıştırılır; zamanlayıcıları da bitirir).

### Web Components: Custom Elements + Shadow DOM

Gerçek **Lit 3** bileşenleri (reaktif özellikler, `html` şablonları, `repeat`/`classMap`/`styleMap`/`ref`, olay bağlama, iç içe bileşenler, slotlar) merJS'te tarayıcıdaki gibi çalışır (`tests/js/lit/`).

- **Custom Elements:** `customElements.define/get/getName/whenDefined/upgrade`, `class X extends HTMLElement`, belgede zaten bulunan öğelerin yükseltilmesi, `connectedCallback`, `disconnectedCallback`, `attributeChangedCallback` + `observedAttributes` (spesifikasyondaki sırayla), `document.createElement` / `new X()` / `innerHTML` / `cloneNode` ile oluşturma.
- **Shadow DOM:** `attachShadow({mode: 'open' | 'closed'})`, `shadowRoot`, `ShadowRoot.host/mode/getElementById`, `getRootNode({composed})`, adlandırılmış ve varsayılan `<slot>`, yedek içerik, `assignedNodes/assignedElements/assignedSlot`, `slotchange`, bildirimsel shadow DOM (`<template shadowrootmode="open">`).
- **Olaylar:** kullanıcı olayları ve `composed: true` olaylar shadow sınırını geçer, dışarıdaki dinleyiciler hedefi host olarak görür (retargeting), `composedPath()`.
- **CSS:** shadow ağacındaki `<style>` yalnızca o ağaca uygulanır, belge stilleri içeri sızmaz; `:host`, `:host(...)`, `:host-context(...)`, `::slotted(...)`, `:defined`; kalıtım çizim (flat) ağacından geçer (host → shadow, slot → atanmış öğe).
- **Yardımcılar:** gerçek yorum düğümleri (`<!-- -->`, `<?...>`), `document.createTreeWalker/createNodeIterator`, `NodeFilter`, `importNode/adoptNode`, `template.content`, `CSSStyleSheet` (oluşturulabilir; `adoptedStyleSheets` bilerek yok, kütüphaneler `<style>` yoluna geçer).
- Etiketli şablonlar spesifikasyona uygun olarak her çağrı noktasında aynı dondurulmuş dizgi dizisini verir (lit-html şablon önbelleği buna dayanır).

### YouTube yığını ve uyumluluk

YouTube'un masaüstü sitesinin kullandığı yığın merJS'te Chrome ile aynı sonucu verir (`tests/js/polymer/`): **web-animations** polyfill'i, **ShadyDOM/ShadyCSS** (`webcomponents-sd.js`, `ShadyDOM.force` ile) ve üzerinde **Polymer 3** (`dom-repeat`, `dom-if`, veri bağlama, olaylar).

- **MutationObserver** gerçek: `childList`, `attributes` (+ `attributeFilter`, `attributeOldValue`), `characterData`, `subtree`, `takeRecords`, `disconnect`; kayıtlar mikro görevde teslim edilir (Polymer ve birçok çatı zamanlayıcısını buna kurar).
- `<template>` içeriği ayrı, **etkisiz bir belgeye** aittir (orada oluşturulan özel öğeler yükseltilmez), `cloneNode` şablon içeriğini de kopyalar, `importNode` özel öğeleri yükseltir.
- Ek DOM: `compareDocumentPosition`, `normalize`, `splitText` ve diğer CharacterData yöntemleri, `*NS` öznitelik yöntemleri, `replaceChildren`, `insertAdjacentText`, `Range` (+ `createContextualFragment`), `Selection`, `document.fonts`, `CSS.escape/supports`, `Window`, `Comment`/`Text`/`DocumentFragment` kurucuları, `<canvas>` 2D bağlamı (çizim yok; renk ayrıştırma ve özellik algılama için).
- **Ayrıştırıcı:** 19.000'den fazla gerçek betikte (Closure ile derlenmiş Google kodu dahil) V8'in kabul ettiği her şeyi kabul eder (`tests/parse_check.cpp`). Düzeltilenler: şablon `${…}` içindeki düzenli ifadeler, `if (…)`/`for (…)` başlığından sonra gelen düzenli ifade, daha derin iç içe ifadeler.
- **Düzenli ifadeler (Annex B):** niceleyici olmayan `{` `}`, sınıf içinde `[`, sınıf dışında tek başına `]`, `[\w-\d]` gibi sınıf kaçışı yanındaki `-`. MSVC'nin `std::regex`'i MinGW'ninkinden katıdır; bu yüzden tüm noktalama kaçışları (`\-`, `\/`, `\:` …) ve tek başına ayraçlar `\uXXXX` biçimine çevrilir, `\w \d \s` da JS'in tanımladığı açık kümelere genişletilir (yerel ayardan bağımsız). YouTube'daki 600 düzenli ifade V8 ile aynı sonucu verir.
- Hatalar betik adı ve satır taşır; konsolda ve `error.stack`'te gerçek çağrı yığını görünür (`at fonksiyon (betik:satır)`). JS çağrı derinliği sınırı 180'den 10.000'e çıkarıldı (V8 ~11.000); asıl koruma bayt tabanlı yığın denetimidir.
- `IntersectionObserver` kayıtları `intersectionRect`/`rootBounds`/`time` taşır; `ResizeObserver` gözlem başlayınca ilk boyutu (`contentRect`, `contentBoxSize`, `borderBoxSize`) bir kez bildirir.
- **YouTube'un 11 MB'lık ana uygulaması** (`kevlar_base`, 43.527 satır) merJS'te baştan sona çalışır. Betik indirme sınırı 6 MB'tan 48 MB'a çıkarıldı; sınırı aşan betik yarım çalıştırılmaz, konsola açık hata yazılır.
- **BigInt:** `123n`, `0xFFn`, tüm aritmetik/bit işleçleri, karşılaştırmalar, `BigInt()`, `asIntN/asUintN`, `toString(taban)`, `BigInt64Array`/`BigUint64Array`, `DataView.get/setBigInt64`; karıştırma `TypeError`, sıfıra bölme `RangeError` (YouTube oynatıcısı `base.js` ister). 3.560 durumda V8 ile aynı sonuç.
- Dizi boşlukları (`Array(3)`, `[1,,2]`, `delete a[i]`), `u` kipinde astral karakter sınıfları, `AbortSignal` (`abort/timeout/any`), `DOMException`, `MessageChannel`, `window.postMessage`, `BroadcastChannel`, kurulabilir `EventTarget` — V8 ile aynı sonuçlar.

### Video oynatma (MSE + Media Foundation)

`<video>`/`<audio>` gerçekten oynatılır (`src/media/`, `src/js/js_media.cpp`):

- **Ayrıştırıcı** (`src/media/mp4.cpp`): parçalı MP4 (fMP4: `moov`/`moof`/`mdat`, `tfhd`/`tfdt`/`trun`, `trex`, `elst`) ve parçasız MP4 (`stts`/`ctts`/`stsz`/`stsc`/`stco`/`co64`/`stss`). Kutular parça parça eklenebilir (MSE). Platformdan bağımsızdır; ffprobe ile örnek örnek karşılaştırılarak doğrulandı (pts, boyut, anahtar kare).
- **Kod çözme**: Windows'un yerleşik H.264 ve AAC MFT'leri (ek kütüphane yok). Kareler NV12 → BGRA (BT.601/BT.709) çevrilir. Ses `waveOut` ile çalınır.
- **Eşleme**: ses varsa saat ses aygıtının çalınan örnek sayısıdır; yoksa sistem saati. Geç kalan kareler atlanır (`getVideoPlaybackQuality().droppedVideoFrames`), veri bitince oynatma bekler (`waiting`).
- **MediaSource / SourceBuffer**: `addSourceBuffer`, `appendBuffer` (gerçek tamponlama, örtüşen bölümün yerine geçme), `remove`, `abort`, `changeType`, `timestampOffset`, `appendWindowStart/End`, `mode = "sequence"`, `endOfStream`, `duration`, `setLiveSeekableRange`, `QuotaExceededError`. `buffered` gerçek `TimeRanges` döndürür.
- **HTMLMediaElement**: `play()` (Promise), `pause`, `currentTime` ile arama (`seeking`/`seeked`), `readyState`/`networkState`, `loadedmetadata`/`loadeddata`/`canplay`/`canplaythrough`/`playing`/`waiting`/`timeupdate`/`ended`/`progress`/`resize`, `loop`, `autoplay`, `muted`/`volume`, `playbackRate` (1 dışında ses kapatılır), `buffered`/`seekable`/`played`, `videoWidth/Height`, `getVideoPlaybackQuality`, `requestVideoFrameCallback`, `canPlayType`. Parçasız MP4 (`src="video.mp4"` ya da Blob URL) da oynar.
- **Desteklenen biçimler**: `video/mp4` + `avc1`/`avc3` (H.264), `audio/mp4` + `mp4a.40.2/5/29` (AAC). VP9, AV1, Opus, WebM ve DRM'li (EME) içerik **desteklenmez**; `MediaSource.isTypeSupported` bunlar için `false` döner, böylece YouTube H.264/AAC akışlarını seçer.
- **Çizim**: `<video>` yer kaplayan bir öğedir (varsayılan 300×150), kare siyah zemin üzerinde en-boy oranı korunarak sığdırılır. Kareler arayüze tek mesajla gelir (arayüz yavaşsa ara kareler atlanır) ve yalnızca videonun alanı yeniden çizilir. `controls` varsa tıklamak oynatır/duraklatır.
- **Streams**: `ReadableStream` (okuyucu, `tee`, `pipeTo`, `pipeThrough`, `for await`), `WritableStream`, `TransformStream`, `TextDecoderStream`/`TextEncoderStream`, `Response.body`; çıktılar Node/V8'in yerel akışlarıyla aynı. `TextDecoder.decode(..., {stream: true})` bölünmüş UTF-8 dizilerini doğru birleştirir.
- **Testler**: `js_runner --dom tests/js/media.js` (gerçek kod çözme, arama, sona kadar oynatma, ilerlemeli MP4), `js_runner --dom tests/js/streams.js`, `JsTests` (Blob URL ile oynatma, kare sayısı).

---

### Gerçek site uyumluluğu (v6)

npm'deki 34 popüler kütüphane (React 18, Vue 3, jQuery, AngularJS, Preact, Alpine, htmx, d3, Chart.js, Three.js, RxJS, MobX, Immer, Babel, Svelte derleyicisi, lodash, moment, DOMPurify, Bootstrap, Swiper, GSAP, Knockout, Mithril, Handlebars, marked, zod…) merJS'te gerçekten çalıştırılarak test edilir; hepsi geçer.

- **Proxy + tam Reflect:** tüm tuzaklar (`get/set/has/deleteProperty/ownKeys/getOwnPropertyDescriptor/defineProperty/getPrototypeOf/setPrototypeOf/isExtensible/preventExtensions/apply/construct`), `Proxy.revocable`, prototip zincirinde proxy, proxy diziler (`push/splice/sort` vb. tuzaklardan geçer), `Array.isArray`, `JSON.stringify`, `instanceof`. Vue 3, MobX, Immer, Chart.js buna dayanır.
- **Etikete özgü prototipler:** `HTMLAnchorElement`, `HTMLInputElement`, `HTMLVideoElement → HTMLMediaElement`, `SVGSVGElement → SVGGraphicsElement → SVGElement` … (~90 tür). `el instanceof HTMLInputElement` artık yalnızca `<input>` için doğru.
- **Web API paketi** (`tests/js/compat_prelude.js`, başlangıç betiğine gömülü): `FormData` (formdan okuma, çok parçalı gövde), `File`, `FileReader`, `DOMParser`, `XMLSerializer`, `document.implementation.createDocument`, `<a>.hostname/pathname/search/...`, form doğrulama (`validity`, `checkValidity`, `required/pattern/type=email`), `<dialog>`, popover, `Option`, `DOMRect`, olay türleri (`WheelEvent`, `PromiseRejectionEvent`…), `navigator.userAgentData/permissions/mediaDevices/connection`, `visualViewport`, `reportError`, `URL.canParse`; ES2023-2025: `Object.groupBy`, `Map.groupBy`, `Array.fromAsync`, `Set` birleşim/kesişim metotları, Iterator yardımcıları, `String.isWellFormed`, `Number.toExponential`, `AsyncFunction` / `GeneratorFunction` kurucuları.
- **IndexedDB** (bellek içi, sekme ömrü boyunca): `open/upgradeneeded`, nesne depoları (`keyPath`, `autoIncrement`), dizinler (`unique`, `multiEntry`), `IDBKeyRange`, imleçler, işlem `complete/abort` ve geri alma, `ConstraintError`. `idb-keyval` ile test edildi.
- **crypto.subtle.digest**: SHA-1 / 256 / 384 / 512 (Node.js ile aynı çıktı). Diğer SubtleCrypto işlemleri `NotSupportedError` ile reddedilir.
- **Function.prototype.toString** gerçek kaynak metnini döndürür (`class A {…}`, `x => x * 2`); yerel işlevler `[native code]`. Eskiden her şey `[native code]` dönüyordu: YouTube'un yerel ES6 sınıf denetimi ve lodash/core-js'in "yerel mi?" denetimleri yanılıyordu.
- **Ağ gerektiren ama desteklenmeyen API'ler** (`WebSocket`, `EventSource`, `Worker`): betik `ReferenceError` ile çökmesin diye tanımlıdır; bağlantı hemen `error`/`close` ile kapanır, siteler yedek yollarına geçer.
- **Sınıf özel üyeleri (`#x`):** alanlar, metotlar, erişimciler, statikler, `#x in obj`. Her sınıf gövdesi kendi gizli anahtar kapsamıdır (ayrıştırma sırasında çözülür; tembel gövdeler dahil); erişim yalnızca nesnenin kendi özelliğine bakar (marka denetimi → `TypeError`), `JSON.stringify` / `Object.keys` / `for-in`'de görünmez, `A` ve `B extends A` içindeki aynı adlı `#x` çakışmaz.
- Test: `js_runner --dom tests/js/compat.js` (63 test).

### test262 (resmi ECMAScript test paketi)

`tests/test262_runner.cpp` her testi tek süreçte yeni bir merJS ortamında çalıştırır (dil, Array, String, Object, JSON, Proxy, Reflect, RegExp, Promise, Map, Set; ~32 bin test). Bu sürümde geçen test sayısı **20.597 → 21.986**; motoru çökerten testler **5 → 0** (`yield *` + satır sonu ayrıştırıcı hatası). Kalan başarısızlıkların çoğu geçersiz sözdizimini reddetmemek (gerçek siteleri etkilemez) ve özellik tanımlayıcılarında `configurable` takibi.

### merRx: kendi düzenli ifade motoru

MSVC `std::wregex` uzun girdilerde özyinelemeden yığın taşmasıyla çöküyor, çok yavaş ve geriye bakmayı, `m`/`s`/`y`/`d` bayraklarını desteklemiyordu. `src/js/js_regex.h` sıfırdan yazılmış ECMAScript motorudur:

- Desen AST'ye ayrıştırılır, bayt koduna derlenir; eşleştirici **açık geri izleme yığını** kullanır (C++ özyinelemesi yok → 1 MB'lık girdide bile yığın taşması yok).
- Geriye bakma `(?<=…)` `(?<!…)` spesifikasyondaki gibi **sağdan sola** eşlenir; `m`, `s`, `u`, `y`, `d` (`indices`), adlandırılmış gruplar, `\k<ad>`, Annex B uyumluluğu (`{`, `]`, sekizlik kaçışlar…).
- Gerçek Unicode genel kategori tabloları (`\p{L}`, `\p{Lu}`, `\p{N}`…, `tests/unitab.py` ile üretilir), betikler (`\p{Script=Greek}`), emoji özellikleri; Türkçe/Yunanca/Kiril büyük-küçük harf duyarsız eşleşme.
- Tek karakterlik döngüler (`\s*`, `[^"]+`, `.*`) tek komutla çalışır; `test/match/replace/split` sonuç dizisi kurmadan doğrudan çekirdeği kullanır: 200 bin eşleşmede ~7 kat hızlı.
- Felaket geri izleme (`/(a+)+$/`) adım bütçesiyle kesilir (`RangeError`), sekme donmaz.
- 123 desenlik testte V8 ile aynı sonuç. Derleyemediği nadir yapılarda (`v` bayrağı küme işlemleri, bilinmeyen `\p{…}`) eski `std::regex` yoluna düşer; `MER_OLD_REGEX=1` ortam değişkeni eski motoru zorlar.

### Asenkron ağ (fetch / XHR)

`fetch()` ve asenkron `XMLHttpRequest` artık sekmenin iş parçacığını **bekletmez**: istek arka plan iş parçacığında gider, sonuç sekmenin görev kuyruğuna döner (`Host::RunAsync`, `main.cpp` → `PageHost::RunAsync`). Onlarca API isteği atan siteler paralel yüklenir, sayfa istek beklerken donmaz.

- `AbortController` / `signal` ile iptal, `xhr.abort()`, `open()` sonrası eski yanıtın yok sayılması.
- İstek gövdesi: dize, `ArrayBuffer`, `TypedArray`, `DataView`, `Blob`, `URLSearchParams`, `FormData` (otomatik `Content-Type`). Eskiden yalnızca dize gidiyordu; `Content-Type` başlığı iki kez gönderiliyordu.
- XHR `responseType`: `json`, `arraybuffer`, `blob`, `document`.

### Güncelleme: GitHub Releases (v6.4)

Menü → **merOS Shield Hakkında / Güncelleme** (ya da adres çubuğuna `about:update`) Chrome'daki "Hakkında" sayfası gibi açılır: "merOS Shield güncel" / "Yeni sürüm hazır → Şimdi güncelle" / indirme çubuğu / "Yeniden başlat".

- Sürüm `src/version.h` içindeki `kAppVersion`; depo `kUpdateRepo` (`sahip/depo`). Derlemeden değiştirmek için exe'nin yanına `merOS_guncelleme.txt` (ilk satır: `sahip/depo` ya da `https://github.com/sahip/depo`).
- `https://api.github.com/repos/<depo>/releases/latest` okunur; etiket (`v6.5.0`) `kAppVersion` ile karşılaştırılır. Açılışta arka planda sessizce denetlenir; yeni sürüm varsa menüde **●** işareti çıkar.
- Sürümde **`merOSShield.exe`** adlı bir dosya (asset) olmalı. İndirme yalnızca `github.com` / `*.githubusercontent.com` adreslerinden yapılır; GitHub'ın verdiği **SHA-256 özeti** ile doğrulanır (uyuşmazsa dosya kullanılmaz), `MZ` başlığı denetlenir.
- Kurulum: çalışan exe `merOSShield.exe.old` olarak yeniden adlandırılır, yenisi yerine konur (hata olursa eski sürüm geri alınır); eski dosya sonraki açılışta silinir. Program yazılamayan bir klasördeyse (ör. Program Files) açık bir hata mesajı gösterilir.
- **Android:** aynı sürüm (release) kullanılır. Uygulama `.apk` dosyasını (ör. `merOS-Shield.apk`) seçer, SHA-256 ile doğrular, *İndirilenler/merOS Shield* klasörüne kaydeder ve Android yükleyicisini açar; Android ayrıca yeni APK'nın aynı anahtarla imzalandığını denetler. Menü → *merOS Shield hakkında / güncelleme*.
- **Yeni sürüm yayınlamak:** `kAppVersion`'ı artır → Release derle → GitHub'da *Releases → Draft a new release*, etiket `v6.5.0`, `bin\x64\Release\merOSShield.exe` dosyasını ekle → *Publish*. Sürüm notları güncelleme sayfasında gösterilir (`#` başlık, `-` madde, `**kalın**`).

### Site uyumluluğu: CSS, CSSOM, gerçek getComputedStyle (v6.2)

Bu sürümde gerçek Chrome ile **ölçerek** karşılaştırma yapıldı (`tests/layoutdiff`): aynı sayfa hem Chrome'da hem MerEngine'de yerleştirilip her elemanın kutusu karşılaştırılır. 96 gerçek şablon sayfasında (Bootstrap/AdminLTE/StartBootstrap) doğru konumlanan kutu oranı %34 → %47; 50 maddelik modern CSS özellik testinde 49/50 Chrome ile aynı.

- **`rem` birimi** artık `<html>`'in yazı boyutuna göre (önceden sabit 16px'ti: `html{font-size:62.5%}` kullanan sitelerde her şey 1,6 kat büyüktü).
- **CSS iç içe yazım (Nesting)**: `.kart { & .baslik {…} .ikon {…} @media (…) {…} }` — modern sitelerde çok yaygın; önceden iç kurallar tamamen yok sayılıyordu.
- **`@layer` kademeli sıralaması**: katmansız kurallar katmanlıları ezer, `@layer a, b;` sırası, `!important` ters sırası, `@import … layer()` (Tailwind v4).
- **`@property`** başlangıç değerleri, **`:nth-child(… of S)`**, **`@supports not (…)`** geçersiz değer denetimi.
- **`line-height: normal`** yazı tipinin gerçek satır yüksekliği; yüzde `line-height` doğru kalıtılıyor; başlıklar `line-height`'ı artık zorla 1.2 yapmıyor.
- **`letter-spacing` / `word-spacing`** (önceden hiç yoktu), `text-transform` artık içeriğe göre genişlik hesabında da uygulanıyor (büyük harfli düğmelerin ikinci satıra düşmesi düzeldi).
- **Flex**: kapsayıcıya göre esneme `.h-100` kartlarda (eşit yükseklikte kartlar), çapraz eksende `margin: auto` (`my-auto`), kutu ölçüleri.
- **Form denetimleri**: CSS dolgu/kenarlık verilen `<input>`'ların yüksekliği, `<textarea rows>`, `<select>` ve düğmelerde `border-box`.
- **CSSOM**: `<style>.sheet`, `document.styleSheets`, `insertRule`/`deleteRule`, `cssRules`, `rule.style.setProperty`. **emotion, styled-components, MUI** üretimde stilleri böyle ekler; önceden `.sheet` olmadığı için bu React siteleri boş ya da stilsiz açılıyordu.
- **Gerçek `getComputedStyle`**: önceden her öğe için sabit değerler (`display:block`, `position:static`, siyah renk…) dönüyordu; şimdi hesaplanmış stilden (display, position, renkler, kenar boşlukları, flex, z-index, `--değişkenler`…).
- **`<link>` `load` olayı** ve yansıtılan nitelikler (`link.rel`, `link.media`, `script.type`, `img.srcset`…): `<link rel="preload" onload="this.rel='stylesheet'">`, `media="print" onload="this.media='all'"` ve Vite/webpack'in JS ile eklediği CSS dosyaları artık uygulanıyor.
- `getBoundingClientRect` artık her blok kutusunun gerçek kenarlık kutusunu verir (önceden arka planı olmayan kutular için içeriğin birleşimiydi).
- Testler: `tests/js/cssom.js` (16), `tests/js/linkload.js`; emotion + styled-components + React üretim paketleriyle doğrulandı.

### Web Worker, WebSocket, üst düzey await (v6.1)

- **Web Worker / SharedWorker:** `new Worker(url)` artık gerçekten çalışır (önceden hata olayıyla kapanan bir yer tutucuydu). Worker betiği sayfayla aynı merJS iş parçacığında, kendi `self` kapsamında koşar: `window`/`document` yoktur, `self instanceof WorkerGlobalScope` doğrudur, üst düzey `var`'lar sayfaya sızmaz. `postMessage` her zaman eşzamansızdır ve yapılandırılmış kopya kullanır (`Map`, `Set`, `Date`, döngüler, `TypedArray`; `MessagePort`/`Blob` kimliği korunur, fonksiyon → `DataCloneError`). `importScripts`, modül worker'lar (`{type:'module'}`), `blob:`/`data:` adresleri, `terminate()`/`close()` (zamanlayıcıları iptal eder), hata olayları ve `MessageChannel` port aktarımı (Comlink tarzı) desteklenir.
- **WebSocket:** WinHTTP'nin WebSocket API'siyle gerçek bağlantı (`ws://`, `wss://`; HTTPS sayfadan `ws://` engellenir). Metin ve ikili ileti (`binaryType` `blob`/`arraybuffer`), alt protokol seçimi, `close(kod, neden)`, sunucu kapatması, `CloseEvent`. Bağlantı kurma ve ileti bekleme arka plan iş parçacığındadır; sekme kapanınca bekleyen bağlantı kesilir.
- **Üst düzey `await` (modüller):** `<script type="module">` ve `import()` gövdesinde fonksiyon dışı `await` ve `for await` çalışır. Modül gövdesi askıya alınabilir; `import()` gövde bitince çözülür, `export const x = await ...` doğru dışa aktarılır.
- **`data:` ve `blob:` adresleri:** `fetch('data:...')` ve `import(URL.createObjectURL(blob))` / `import('data:text/javascript,...')` destekleniyor.
- **MessagePort kuyruğu:** `start()` çağrılana ya da `onmessage` atanana kadar iletiler bekletilir (önceden erken gelen ileti kayboluyordu).
- **Düzeltme:** `structuredClone` içinde henüz `.buffer`'ı okunmamış `TypedArray` çöküyordu (boş işaretçi).
- Testler: `tests/js/worker.js` (24), `tests/js/websocket.js` (25, Linux düzeneğindeki yankı sunucusuyla), `tests/js/tla.js` (8). `js_runner` artık `Host::RunAsync`'i gerçek iş parçacıklarıyla çalıştırır.

### merJS hızlandırma

- **Değişken arama**: adlar ayrıştırma sırasında atomlara (tamsayı) çevrilir; kapsam zinciri dize karşılaştırması yerine atomla aranır.
- **Tembel ayrıştırma**: fonksiyon gövdeleri ilk çağrıya kadar yalnızca parantez eşlenerek atlanır (V8'deki gibi); hemen çağrılan `(function(){...})()` kalıpları doğrudan ayrıştırılır. Büyük betiklerde ayrıştırma ~3 kat hızlandı.
- **AST arena + dize havuzu**: düğümler blok blok ayrılır, aynı tanımlayıcılar tek kopya tutulur.
- **Hızlı yollar**: sayısal ikili işlemler, `ToInt32`, `s += x` (dize tek sahipliyse yerinde ekleme — döngüde dize kurmak O(n²) değil O(n)), düzenli ifade girdi önbelleği.
- Sonuç: büyük bir kütüphane kıyas betiği 5,1 sn → ~1,45 sn.

### Çizim kalitesi

- **`box-shadow`**: çoklu gölge, `spread`, renk/saydamlık; bulanıklık Gauss dağılımına (σ = blur/2) göre katmanlanan yuvarlak dikdörtgenlerle çizilir. Saydam kutularda gölge kutunun altına taşmaz. (`inset` henüz çizilmez.)
- **Degradeler**: `linear-gradient` (açı, `to right`, `to top right` köşe yönleri), `radial-gradient` (elips/`circle`), `repeating-linear/radial-gradient`, yüzde ve px durakları, çift konumlu duraklar (`#111 0 10px`), `border-radius` ile kırpma, `opacity`.
- **`text-overflow: ellipsis`** (tek satır, `nowrap` + `overflow:hidden`) ve **`-webkit-line-clamp`** (`display:-webkit-box`): taşan metin `…` ile kesilir — YouTube video başlıkları ve açıklamaları Chrome'daki gibi görünür.
- Chromium başlıksız ekran görüntüleriyle yan yana karşılaştırılarak doğrulandı; `EngineTests` bunlar için yerleşim testleri içerir.

## Güvenlik ve gizlilik

- **Yalnızca HTTPS önceliği:** HTTP adresleri önce HTTPS'e yükseltilir; düz HTTP için açık onay gerekir. Geçersiz sertifikalar asla atlanmaz.
- **Reklam ve izleyici engelleyici:** bilinen alan adlarına giden alt kaynak istekleri (resim, CSS, betik, fetch/XHR, modül) ağa çıkmadan düşürülür.
- **Tek politika noktası:** JS'ten yapılan `fetch`, `XMLHttpRequest` ve `import` istekleri de sayfayla aynı kurallardan (`CheckRequest`) geçer; karışık içerik engellenir.
- **CORS ve çerezler:** başka kökene giden isteklerde `Origin` başlığı gönderilir, yanıt `Access-Control-Allow-Origin` ile doğrulanır; çerezler yalnızca aynı kökene gider. Üçüncü taraf çerezi yok, diske çerez yazılmaz. Alt kaynak, `fetch`/XHR ve modül isteklerinde `Referer` Chrome'un varsayılan politikasıyla (`strict-origin-when-cross-origin`) gönderilir: aynı kökene tam adres, başka kökene yalnızca köken (`https://site.com/`), HTTPS'ten HTTP'ye hiç. (YouTube gömülü oynatıcısı Referer olmadan "Video player configuration error" / hata 153 verir.) Üst düzey gezinmelerde Referer gönderilmez.
- **Yerel dosyalar:** web sayfaları bilgisayardaki dosyalara ulaşamaz; yerel bir sayfa yalnızca kendi klasöründeki dosyaları yükleyebilir.
- **JS kum havuzu:** her sekme kendi iş parçacığında; adım, bellek ve özyineleme sınırları, kullanıcı tarafından durdurulabilir betikler; açılır pencere yok.
- **Kimlik avı önlemleri:** `kullanici@banka.com@kotu.site` gibi adresler uyarıyla durdurulur.
- **Yönlendirme denetimi:** yönlendirmeler elle izlenir (en fazla 10); HTTPS'ten HTTP'ye düşürme ve genel bir siteden yerel ağa (127.0.0.1, 192.168.x.x, 169.254.169.254 …) yönlendirme engellenir. Elle eklenmiş `Cookie`/`Authorization` başlıkları başka kökene taşınmaz.
- **Yerel ağ koruması:** genel web sayfaları yerel ağdaki adreslere (yönlendirici, NAS, `localhost` servisleri) istek gönderemez.
- **Çerez kuralları:** JS `HttpOnly` çerezleri okuyamaz/ezemez/oluşturamaz; `Secure` çerezler yalnızca HTTPS'te; `Set-Cookie` JS'e gösterilmez; kontrol karakterli çerez satırları reddedilir.
- **Yasak istek başlıkları:** `fetch`/XHR ile `Host`, `Cookie`, `Origin`, `Referer`, `Sec-*` gibi başlıklar ayarlanamaz; başlıklardaki CR/LF temizlenir.
- **Pano:** sayfalar sistem panosunu okuyamaz ve sessizce değiştiremez (`navigator.clipboard` sekmeye özel).
- **Güvenli rastgelelik:** `crypto.getRandomValues` / `randomUUID` işletim sisteminin şifreleme üretecini (BCrypt) kullanır.
- **Yerel dosya okuyucu:** aygıt adları (`CON`, `NUL`, `COM1` …), NTFS alternatif veri akışları, UNC yolları, `..` parçaları ve kodlanmış NUL reddedilir; yalnızca disk dosyaları açılır.
- **Dahili sayfalar:** web sayfaları `about:` ayar sayfalarını açamaz; hata ve kaynak sayfalarında betik çalışmaz.
- **MP4 ayrıştırıcı:** tüm kutu/örnek sayıları ve uzunluklar taşmaya karşı sınırlanır (bozuk ya da kötü niyetli videolar).
- **İşletim sistemi korumaları:** CFG, yalnızca System32 DLL'leri, uzak/düşük bütünlüklü DLL yasağı, sıkı tanıtıcı denetimi, sistem dışı font yasağı.

---

## Bilinen sınırlar

- Video: yalnızca H.264 + AAC (MP4). VP9/AV1/Opus/WebM ve DRM'li içerik yok; `playbackRate` 1 dışındayken ses kapalı. YouTube'un oynatıcı betiği merJS'te ağır çalıştığı için akış başlaması gecikebilir.
- Sekme yalıtımı iş parçacığı düzeyindedir, süreç düzeyinde değil: betik donmaları ve bellek patlamaları yalıtılır, ancak motorun kendi kodunda (C++) bir çökme hâlâ tüm tarayıcıyı kapatır; betik dışı (yerel) bir sonsuz döngü kesilemez, yalnızca sekme kapatılıp bırakılır. Çok süreçli (AppContainer) çizim süreçleri henüz yok.
- Çok büyük tek sayfa uygulamaları (Gmail, YouTube masaüstü JS'i) merJS ile tam çalışmaz.
- Shadow DOM: `adoptedStyleSheets`, shadow ağacı içindeki `<link rel=stylesheet>`, `::part()`, özelleştirilmiş yerleşik öğeler (`is="..."`) ve form ilişkili özel öğeler (`ElementInternals`) henüz yok.
- `EventSource` ve `WebAssembly` henüz yok (`EventSource` hata olayıyla kapanan yer tutucudur). IndexedDB kalıcı değil (sekme kapanınca silinir); SubtleCrypto yalnızca `digest`.
- Worker'lar sayfayla aynı iş parçacığında çalışır: eşzamansızlık doğru, ama gerçek paralellik yok (ağır worker hesabı sayfayı da bekletir). Worker içinde serbest atama (`x = 1`, `var` olmadan) sayfanın global nesnesine yazar.
- Android: WebSocket kendi RFC 6455 uygulamasıyla (`src/ws_core.cpp`) Java soketi/TLS üzerinde çalışır (SNI + ana makine adı doğrulaması). Çerezler (oturum çerezleri dahil) uygulamanın özel klasöründe saklanır, giriş yapılan siteler açık kalır; *Geçmiş → Çerezleri ve oturumları sil* ile temizlenir.
- merJS: üst düzey `await` içeren bir modülü statik `import` eden modül, onun bitmesini beklemez (dinamik `import()` bekler). Çok nadir konumlardaki `await` (sınıf hesaplanan anahtarı, destructuring varsayılan değeri, `x++` hedefi) eski senkron bekleme yoluna düşer.

## Yol haritası

1. [x] fetch / XHR / Headers, TypedArray, TextEncoder/Decoder, ES modülleri, Intl
1. [x] Gerçek async/await, tembel üreteçler, async üreteçler, `for await`
1. [x] Custom Elements + Shadow DOM (Lit 3 uyumlu)
1. [x] merJS hızlandırma (atomlar, tembel ayrıştırma, hızlı yollar)
1. [x] Gerçek video oynatma (MSE, H.264/AAC)
1. [x] Gölge, degrade, üç nokta / satır sınırı
1. [x] Proxy/Reflect, web API paketi, etiket prototipleri, kendi regex motoru (merRx), asenkron fetch/XHR
1. [x] IndexedDB (bellek içi), crypto.subtle.digest, Function.prototype.toString
1. [x] Web Worker / SharedWorker, WebSocket, modüllerde üst düzey await
1. [x] CSS Nesting, @layer, rem, letter-spacing, CSSOM (emotion/styled-components), gerçek getComputedStyle
1. [ ] Kalıcı IndexedDB, EventSource
2. [x] Türkçe / İngilizce arayüz
3. [x] Sekmeli gezinme
4. [x] Sayfada bul, metin seçimi, pano, sağ tık menüsü, sayfa kaynağı
5. [x] position: fixed/absolute, z-index, border-radius, maske simgeleri, SVG
6. [x] YouTube görünümü (arama, kanal, liste, video sayfası)
7. [ ] Yer imleri ve geçmiş sayfası
8. [ ] İndirme yöneticisi (onaylı)
8. [x] Sekme başına iş parçacığı, donma bekçisi, “Sayfayı durdur”
9. [ ] Çok süreçli mimari: AppContainer içinde kısıtlı çizim süreçleri
