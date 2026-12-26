# merOS Shield — A Web Browser with Its Own Engine

**English** · [Türkçe](README.tr.md)

**merOS Shield** is a security- and speed-focused browser for Windows 11. It runs on its own rendering engine (**MerEngine**) and its own JavaScript engine (**merJS**). It does not use Chromium, WebView2, Trident, Gecko, V8 or any other ready-made browser runtime.

![Preview](docs/onizleme.png)

---

## Building (Visual Studio 2019)

1. Open `merOSShield.sln`.
2. Select **Release** and **x64** in the toolbar.
3. Right-click the `merOSShield` project → **Set as Startup Project**.
4. Press **F5** (or Build Solution).

**Output:** `bin\x64\Release\merOSShield.exe` (static CRT, single file).
No third-party libraries or NuGet packages. MSVC v142 + Windows 10 SDK (10.0.19041.0 or later) is all you need.

**Tests:**
- `JsTests` — merJS, DOM APIs, fetch/XHR, TypedArray, Intl and i18n tests.
- `EngineTests` — HTML parser, CSS (selectors, calc/min/max/clamp, @media, grid areas) and layout regression tests.

---

## A real browser experience

### Interface (merOS design language)
The desktop and Android versions share the same visual language: a shield-"m" logo, a blue-purple accent and rounded "pill" elements.
- **Command bar (top row):** the merOS logo on the left (app menu), back / forward / reload / home in a single capsule, the address field in the middle, and the JS switch, console and window buttons on the right.
- **Address field:** a security icon on the left (lock = HTTPS, warning = HTTP, logo = internal page, document = local file). On the right is the **Shield counter**: the number of tracker/ad requests blocked on this page.
- **Tabs sit below the address bar** as rounded cards, with a list of all tabs at the far right. There is no bookmarks bar; shortcuts live on the home page.
- **Theme** follows the Windows app theme (light/dark) and switches instantly. The home page and error pages switch with it.
- Find-in-page and the "page not responding" notice open as thin, calm strips above the page.

### Tabs
- Tab strip: title, site icon (green for HTTPS, red for YouTube, a blue ring while loading), close button and **+** for a new tab.
- Each tab has its own history, scroll position and cancellation token. Closing a tab only stops that tab's downloads.
- Background tabs keep loading. JS timers are paused until the tab comes to the front (easy on battery and CPU).
- **Ctrl + click** or **middle click** opens a link in a background tab (tabs are lined up in order). **Ctrl + Shift + click** opens it in the foreground.
- In the tab strip, middle click closes a tab, double-clicking empty space opens a new tab, and the mouse wheel moves between tabs.

### Find in page, selection, copy
- **Ctrl + F** opens the find bar. All matches are highlighted in yellow and the current match in orange, with a counter (e.g. `2/7`). Enter / Shift+Enter / F3 move forward and back. Matches can span lines and words.
- Drag to select text, double-click to select a word, Shift+click to extend the selection, **Ctrl + A** to select all, **Ctrl + C** to copy.
- **Right-click menu:** open link in a new/background tab, copy link address, copy, search the web for the selected text, back/forward/reload, page source, screenshot, console.
- **Ctrl + U** opens the colorized, line-numbered page source in a new tab.
- Smooth (animated) scrolling for the wheel, arrow keys, PgUp/PgDn, Space and Home/End.

### YouTube
YouTube's desktop site needs dozens of megabytes of JavaScript (Polymer, Custom Elements, Shadow DOM, MSE). Instead, merOS Shield reads the data the page gets from the server (`ytInitialData` / `ytInitialPlayerResponse`) and draws a **lightweight, ad-free, tracker-free** YouTube view with its own engine:
- Choose the view on the `about:youtube` page: the **lightweight merOS view** (below) or YouTube's own interface (the site's own JavaScript, experimental).
- **Hybrid player (v6.4):** video also plays in the engine's native player (the `meros-yt:` stream below) inside YouTube's own interface. YouTube's own player script shows "An error occurred" in merJS because of newer streaming/protection protocols. So on the watch page, the native player is placed over the `#movie_player` area, with play/pause, time, seek bar, volume and quality, and it honors the `&t=` start time. YouTube's own video is muted and stopped. When the video changes during in-page (SPA) navigation, the player changes too.
- Home, search, channel, playlist and video pages (description, channel, view count, recommended videos).
- The cookie consent dialog is rejected automatically (`SOCS`). No session or tracking cookies are sent.
- **Video plays inside the page with the engine's own player** (`src/media/yt_stream.*`). YouTube's 10 MB player script is not run.
  1. The InnerTube `player` request is made with the **visionOS client** identity (NewPipe's method as of October 2026). This client returns direct playback URLs. No signature deciphering, `n`-parameter deciphering or PO token is needed, and merOS does not break any encryption or protection.
  2. H.264 (`avc1`) video and AAC (`mp4a.40.2`) audio DASH formats are selected. The default is up to 720p, and the control bar button switches between 360/480/720/1080.
  3. Segments are located from the `sidx` index. About 60 s ahead of the playback position is buffered with `range=` requests, and anything more than 30 s behind is dropped from memory. Seeking (clicking the progress bar) starts downloading from that position's segment.
  4. Samples go into the engine's MSE track buffers and are decoded with Media Foundation (system codecs, no extra libraries).
- Controls: play/pause (click the video or the button), time, buffered/played bar, mute and quality. For videos that cannot be played (age-restricted, live, VP9-only), the reason is shown along with an "Open in system browser" link.
- The `meros-yt:` source is only accepted on merOS YouTube pages; other sites cannot use it.

> Note: This is the method used by third-party YouTube clients such as NewPipe and FreeTube. YouTube's terms of service do not welcome access outside the official player, and YouTube changes its internal API often. When it does, only the client details in `yt_stream.cpp` need updating. There is no download feature; videos can only be watched.
- Tests: `yt_stream_test tests/yt` (a real visionOS response, sidx, buffering/seeking/memory over a fake network) and `tests/manual/yt_probe.py` (a trial against real YouTube with the same requests).

---

## Shortcuts and command line

| Shortcut | Action |
|---|---|
| **Ctrl + T** / **Ctrl + W** | New tab / close tab |
| **Ctrl + Shift + T** | Reopen closed tab |
| **Ctrl + Tab** / **Ctrl + Shift + Tab** / **Ctrl + PgDn/PgUp** | Next / previous tab |
| **Ctrl + 1…8** / **Ctrl + 9** | Nth tab / last tab |
| **Ctrl + F** / **F3** | Find in page / next match |
| **Ctrl + A** / **Ctrl + C** | Select all / copy |
| **Ctrl + U** | Page source |
| **Ctrl + L** / **F6** / **Alt + D** | Address bar |
| **F5** / **Ctrl + R** | Reload |
| **F12** / **Ctrl + Shift + J** | Developer console |
| **Ctrl + Shift + S** | Full-page screenshot (PNG to the Pictures folder) |
| **Ctrl + Shift + D** | Page dump (HTML, CSS, console, screenshot → Documents\merOS-Dokum-…) |
| **Alt + ← / →**, Backspace | Back / forward |
| **Alt + Home** | Home page |
| **Ctrl + plus / minus / 0**, Ctrl + wheel | Zoom in / zoom out / reset |

**Command line:**
```cmd
merOSShield.exe [--window 1400x900] [--newtab <url>]... [--snapshot output.png] [url or file]
```
`--snapshot` loads the page, saves a full-page PNG and exits (for testing/automation). `--newtab` opens extra tabs.

---

## Architecture

```
URL ──► [Network] WinHTTP + SChannel (HTTP/2, gzip, TLS 1.2/1.3) ──► background thread (cancelled via tab token)
            │
            ▼
         [HTML parser] ──► DOM
            │      ├─ CSS (including @import) ┐ parallel downloads, trackers blocked
            │      └─ Scripts                 ┘
            ▼
         [merJS] classic scripts in document order + ES modules
            ▼
         [Style] cascade, inheritance, var(), calc/min/max/clamp, @media (real viewport), @supports, @container
            ▼
         [Layout] block, inline, float, absolute/fixed positioning, z-index, lists, tables, flex, grid (areas, auto-fill)
            ▼
         [Paint] Direct2D + DirectWrite, WIC images, own SVG renderer, mask (colored icon) support
```

| File | Role |
|---|---|
| `src/html.cpp`, `dom.*` | HTML parser, DOM |
| `src/css.*`, `style.*` | CSS parsing, selectors (:is/:where/:has/:nth-*), cascade |
| `src/layout.*` | Platform-independent layout engine |
| `src/svg.*` | Own SVG parser and renderer |
| `src/view.*` | Direct2D painting, smooth scrolling, selection, find in page, hit testing |
| `src/images.*` | WIC image decoding and cache |
| `src/net.*`, `blocklist.*` | WinHTTP client, file://, ad/tracker blocker |
| `src/updater.*`, `version.h` | Auto-update from GitHub Releases |
| `src/json.*`, `youtube.*` | Minimal JSON parser and the merOS YouTube view |
| `src/js/` | **merJS**: parser, interpreter, coroutine machine (async/await, generators), merRx regex engine (`js_regex.h`), Proxy/Reflect, garbage collector, DOM bindings, fetch/XHR, Intl |
| `src/i18n.*` | Turkish / English UI |
| `src/main.cpp` | Window, tabs, tab threads (event loop, hang watchdog), navigation, forms, security policies |

### Tab isolation: a frozen tab does not freeze the browser

Each tab's page lives on **its own thread**. DOM, style computation, merJS and layout run only there. The UI thread (window, tab strip, address bar, painting, scrolling) never waits on a tab:

- **Layout publishing:** the tab publishes every layout as an immutable copy (`shared_ptr<const PageLayout>`) and the UI paints the latest one. Scrolling, selection, find in page, switching tabs and closing tabs work instantly even while the tab is busy.
- **Task queues:** clicks, typing, keys, and network/image/CSS/script results go into the tab's queue. Requests from the tab to the UI (title, URL, navigation, focus, console) go through a separate UI queue. The only shared structures (image store, text measurer) are protected by short locks, and a lock is never held while a script runs.
- **Video** frames are written directly to the shared image store, so video keeps playing even while the page's script is busy.
- **Hang watchdog:** if a task runs longer than 5 seconds, or a user click/key has not been handled for 5 seconds, the tab title shows *(Not responding)* and a **"This page is not responding — Wait / Stop page"** bar appears above the page. It also works for pages that hang while loading (e.g. an inline infinite loop).
- **Stop page:** merJS checks the tab's interrupt flag every 4096 steps. A running script is interrupted safely (the thread is not killed). The page stays visible and scrollable, and links and forms work without scripts. Closing the tab or navigating elsewhere also interrupts a hung script.
- **Memory guard:** if a single script task pushes process memory above half of physical memory (at most 4 GB), the script is stopped. Other tabs and the computer are not affected.
- Since tabs no longer lock the UI, the per-script step budget was raised from 60 million to 1.5 billion, so heavy sites' initial scripts are not cut off halfway. The real decision is the user's ("Stop page").
- Background tabs' timers still pause as before and resume when the tab comes to the front.

### merJS: async/await and generators

`async` functions, generators (`function*`) and async generators (`async function*`) are truly **suspended and resumed**:

- `await` also works on Promises waiting for timers, `fetch` or the network. The function waits, the page does not freeze, and other work continues.
- Microtask order matches V8 (compared one-to-one with Node.js output across 400 random programs).
- Generators are lazy: infinite generators like `while (true) yield i++`, `next(v)`, `throw()`, `return()` (finally blocks run), and `yield*`.
- `for await (... of ...)`, the async generator request queue and `Symbol.asyncIterator`.

**How it works:** async/generator bodies run on an explicit frame stack traced by the GC (`Coro::frames`, `src/js/js_interp.cpp` → *Coroutine machine*) instead of the C++ stack. At an `await`/`yield` point all state (including intermediate values) stays in these frames. The parser puts a `sus` flag on every node, so code with no `await`/`yield` in its subtree takes the old fast recursive path. Normal code does not get slower.

JS tests: `tests/js/core.js`, `tests/js/async.js` (run with `tests/js_runner.cpp`, which also drains timers).

### Web Components: Custom Elements + Shadow DOM

Real **Lit 3** components work in merJS just like in a browser: reactive properties, `html` templates, `repeat`/`classMap`/`styleMap`/`ref`, event binding, nested components and slots (`tests/js/lit/`).

- **Custom Elements:**
  - `customElements.define/get/getName/whenDefined/upgrade` and `class X extends HTMLElement`.
  - Upgrading elements already in the document.
  - `connectedCallback`, `disconnectedCallback`, and `attributeChangedCallback` + `observedAttributes`, in spec order.
  - Creation via `document.createElement`, `new X()`, `innerHTML` or `cloneNode`.
- **Shadow DOM:**
  - `attachShadow({mode: 'open' | 'closed'})`, `shadowRoot`, `ShadowRoot.host/mode/getElementById` and `getRootNode({composed})`.
  - Named and default `<slot>`, fallback content, `assignedNodes/assignedElements/assignedSlot` and `slotchange`.
  - Declarative shadow DOM (`<template shadowrootmode="open">`).
- **Events:** user events and `composed: true` events cross the shadow boundary. Outside listeners see the host as the target (retargeting). `composedPath()` is supported.
- **CSS:**
  - A `<style>` in a shadow tree applies only to that tree, and document styles do not leak in.
  - `:host`, `:host(...)`, `:host-context(...)`, `::slotted(...)` and `:defined`.
  - Inheritance follows the flat tree (host → shadow, slot → assigned element).
- **Helpers:**
  - Real comment nodes (`<!-- -->`, `<?...>`).
  - `document.createTreeWalker/createNodeIterator`, `NodeFilter`, `importNode/adoptNode` and `template.content`.
  - Constructable `CSSStyleSheet`. `adoptedStyleSheets` is intentionally absent; libraries fall back to `<style>`.
- Tagged templates return the same frozen strings array for each call site, as the spec requires (the lit-html template cache relies on this).

### YouTube stack and compatibility

The stack used by YouTube's desktop site produces the same results in merJS as in Chrome (`tests/js/polymer/`): the **web-animations** polyfill, **ShadyDOM/ShadyCSS** (`webcomponents-sd.js`, with `ShadyDOM.force`) and **Polymer 3** on top (`dom-repeat`, `dom-if`, data binding, events).

- **MutationObserver** is real: `childList`, `attributes` (+ `attributeFilter`, `attributeOldValue`), `characterData`, `subtree`, `takeRecords` and `disconnect`. Records are delivered in a microtask (Polymer and many frameworks build their schedulers on this).
- `<template>` content belongs to a separate, **inert document**, so custom elements created there are not upgraded. `cloneNode` also copies template content, and `importNode` upgrades custom elements.
- Additional DOM:
  - Node and attribute methods: `compareDocumentPosition`, `normalize`, `splitText` and the other CharacterData methods, the `*NS` attribute methods, `replaceChildren`, `insertAdjacentText`.
  - Ranges and selection: `Range` (+ `createContextualFragment`), `Selection`.
  - Other APIs: `document.fonts`, `CSS.escape/supports`, `Window`, and the `Comment`/`Text`/`DocumentFragment` constructors.
  - A `<canvas>` 2D context. It does not draw; it exists for color parsing and feature detection.
- **Parser:** accepts everything V8 accepts across more than 19,000 real scripts, including Closure-compiled Google code (`tests/parse_check.cpp`). Fixed cases: regular expressions inside template `${…}`, a regular expression after an `if (…)`/`for (…)` header, and deeper nested expressions.
- **Regular expressions (Annex B):**
  - Supported Annex B syntax: non-quantifier `{` `}`, `[` inside a class, a lone `]` outside a class, and `-` next to a class escape such as `[\w-\d]`.
  - MSVC's `std::regex` is stricter than MinGW's. For it, all punctuation escapes (`\-`, `\/`, `\:` …) and lone brackets are converted to `\uXXXX`.
  - `\w \d \s` are expanded to the explicit sets JS defines, independent of locale.
  - YouTube's 600 regular expressions give the same results as V8.
- Errors carry the script name and line. The console and `error.stack` show the real call stack (`at function (script:line)`). The JS call-depth limit was raised from 180 to 10,000 (V8 is about 11,000); the real protection is a byte-based stack check.
- `IntersectionObserver` records carry `intersectionRect`/`rootBounds`/`time`. `ResizeObserver` reports the initial size (`contentRect`, `contentBoxSize`, `borderBoxSize`) once when observation starts.
- **YouTube's 11 MB main application** (`kevlar_base`, 43,527 lines) runs from start to finish in merJS. The script download limit was raised from 6 MB to 48 MB. A script over the limit is not run halfway; a clear error is written to the console instead.
- **BigInt:**
  - Supported: `123n`, `0xFFn`, all arithmetic and bitwise operators, comparisons, `BigInt()`, `asIntN/asUintN` and `toString(radix)`.
  - Typed data: `BigInt64Array`/`BigUint64Array` and `DataView.get/setBigInt64`.
  - Mixing BigInt and Number throws `TypeError`, and division by zero throws `RangeError`.
  - YouTube's player `base.js` needs it. Results match V8 in 3,560 cases.
- These features also give the same results as V8:
  - Array holes (`Array(3)`, `[1,,2]`, `delete a[i]`) and astral character classes in `u` mode.
  - `AbortSignal` (`abort/timeout/any`) and `DOMException`.
  - Messaging: `MessageChannel`, `window.postMessage`, `BroadcastChannel` and a constructible `EventTarget`.

### Video playback (MSE + Media Foundation)

`<video>`/`<audio>` really play (`src/media/`, `src/js/js_media.cpp`):

- **Parser** (`src/media/mp4.cpp`):
  - Fragmented MP4 (fMP4: `moov`/`moof`/`mdat`, `tfhd`/`tfdt`/`trun`, `trex`, `elst`).
  - Non-fragmented MP4 (`stts`/`ctts`/`stsz`/`stsc`/`stco`/`co64`/`stss`).
  - Boxes can be appended piece by piece (MSE), and the parser is platform-independent.
  - Verified sample by sample against ffprobe (pts, size, keyframe).
- **Decoding:** Windows' built-in H.264 and AAC MFTs (no extra libraries). Frames are converted NV12 → BGRA (BT.601/BT.709). Audio plays through `waveOut`.
- **Sync:** if there is audio, the clock is the number of samples played by the audio device; otherwise it is the system clock. Late frames are skipped (`getVideoPlaybackQuality().droppedVideoFrames`), and playback waits when data runs out (`waiting`).
- **MediaSource / SourceBuffer:**
  - Buffering: `addSourceBuffer`, `appendBuffer` (real buffering that replaces overlapping ranges), `remove`, `abort`, `changeType`.
  - Timing: `timestampOffset`, `appendWindowStart/End`, `mode = "sequence"`, `endOfStream`, `duration`, `setLiveSeekableRange`.
  - Errors: `QuotaExceededError`.
  - `buffered` returns real `TimeRanges`.
- **HTMLMediaElement:**
  - Playback: `play()` (Promise), `pause`, seeking with `currentTime` (`seeking`/`seeked`), `loop`, `autoplay`, `muted`/`volume`, and `playbackRate` (audio is muted at rates other than 1).
  - State: `readyState`/`networkState`, `buffered`/`seekable`/`played`, `videoWidth/Height`, `getVideoPlaybackQuality`, `requestVideoFrameCallback`, `canPlayType`.
  - Events: `loadedmetadata`, `loadeddata`, `canplay`, `canplaythrough`, `playing`, `waiting`, `timeupdate`, `ended`, `progress`, `resize`.
  - Non-fragmented MP4 (`src="video.mp4"` or a Blob URL) also plays.
- **Supported formats:** `video/mp4` + `avc1`/`avc3` (H.264) and `audio/mp4` + `mp4a.40.2/5/29` (AAC). VP9, AV1, Opus, WebM and DRM (EME) content are **not supported**. `MediaSource.isTypeSupported` returns `false` for them, so YouTube picks H.264/AAC streams.
- **Painting:**
  - `<video>` is a sized element (300×150 by default). The frame is fitted on a black background with its aspect ratio preserved.
  - Frames reach the UI in a single message; intermediate frames are skipped if the UI is slow. Only the video's area is repainted.
  - If `controls` is set, clicking plays/pauses.
- **Streams:** `ReadableStream` (reader, `tee`, `pipeTo`, `pipeThrough`, `for await`), `WritableStream`, `TransformStream`, `TextDecoderStream`/`TextEncoderStream` and `Response.body`. The output matches Node/V8's native streams. `TextDecoder.decode(..., {stream: true})` correctly joins split UTF-8 sequences.
- **Tests:** `js_runner --dom tests/js/media.js` (real decoding, seeking, playing to the end, progressive MP4), `js_runner --dom tests/js/streams.js`, and `JsTests` (playback via Blob URL, frame count).

---

### Real-world site compatibility (v6)

34 popular npm libraries are tested by actually running them in merJS, and all of them pass. They include React 18, Vue 3, jQuery, AngularJS, Preact, Alpine, htmx, d3, Chart.js, Three.js, RxJS, MobX, Immer, Babel, the Svelte compiler, lodash, moment, DOMPurify, Bootstrap, Swiper, GSAP, Knockout, Mithril, Handlebars, marked and zod.

- **Proxy + full Reflect:**
  - All traps: `get/set/has/deleteProperty/ownKeys/getOwnPropertyDescriptor/defineProperty/getPrototypeOf/setPrototypeOf/isExtensible/preventExtensions/apply/construct`.
  - `Proxy.revocable` and proxies on the prototype chain.
  - Proxy arrays (`push/splice/sort` etc. go through the traps), plus `Array.isArray`, `JSON.stringify` and `instanceof`.
  - Vue 3, MobX, Immer and Chart.js depend on this.
- **Tag-specific prototypes:** `HTMLAnchorElement`, `HTMLInputElement`, `HTMLVideoElement → HTMLMediaElement`, `SVGSVGElement → SVGGraphicsElement → SVGElement` … (about 90 types). `el instanceof HTMLInputElement` is now true only for `<input>`.
- **Web API bundle** (`tests/js/compat_prelude.js`, embedded in the startup script):
  - Forms and files: `FormData` (reading from forms, multipart bodies), `File`, `FileReader`, form validation (`validity`, `checkValidity`, `required/pattern/type=email`), `Option`.
  - Documents: `DOMParser`, `XMLSerializer`, `document.implementation.createDocument`, `<a>.hostname/pathname/search/...`.
  - UI elements: `<dialog>`, popover, `DOMRect`, event types (`WheelEvent`, `PromiseRejectionEvent`…).
  - Environment: `navigator.userAgentData/permissions/mediaDevices/connection`, `visualViewport`, `reportError`, `URL.canParse`.
  - ES2023–2025: `Object.groupBy`, `Map.groupBy`, `Array.fromAsync`, `Set` union/intersection methods, Iterator helpers, `String.isWellFormed`, `Number.toExponential`, and the `AsyncFunction` / `GeneratorFunction` constructors.
- **IndexedDB** (in memory, for the tab's lifetime):
  - `open/upgradeneeded`, object stores (`keyPath`, `autoIncrement`) and indexes (`unique`, `multiEntry`).
  - `IDBKeyRange`, cursors, and transaction `complete/abort` with rollback.
  - `ConstraintError`.
  - Tested with `idb-keyval`.
- **crypto.subtle.digest:** SHA-1 / 256 / 384 / 512 (same output as Node.js). Other SubtleCrypto operations are rejected with `NotSupportedError`.
- **Function.prototype.toString** returns the real source text (`class A {…}`, `x => x * 2`); native functions return `[native code]`. It used to return `[native code]` for everything, which fooled YouTube's native ES6 class check and lodash/core-js's "is it native?" checks.
- **Class private members (`#x`):**
  - Fields, methods, accessors, statics and `#x in obj`.
  - Each class body is its own private-name scope, resolved at parse time (including lazy bodies).
  - Access checks only the object's own member; a failed brand check throws `TypeError`.
  - Private members do not show up in `JSON.stringify`, `Object.keys` or `for-in`.
  - A `#x` with the same name in `A` and in `B extends A` does not collide.
- Test: `js_runner --dom tests/js/compat.js` (63 tests).

### test262 (the official ECMAScript test suite)

`tests/test262_runner.cpp` runs each test in a fresh merJS environment within a single process. It covers the language, Array, String, Object, JSON, Proxy, Reflect, RegExp, Promise, Map and Set, about 32,000 tests in total.
- Passing tests went from **20,597 → 21,986**.
- Tests that crashed the engine went from **5 → 0** (a `yield *` + line-break parser bug).
- Most remaining failures are cases where invalid syntax is not rejected (this does not affect real sites), or `configurable` tracking in property descriptors.

### merRx: our own regular expression engine

MSVC's `std::wregex` crashed with a stack overflow from recursion on long inputs. It was also very slow and did not support lookbehind or the `m`/`s`/`y`/`d` flags. `src/js/js_regex.h` is an ECMAScript engine written from scratch:

- The pattern is parsed into an AST and compiled to bytecode. The matcher uses an **explicit backtracking stack** with no C++ recursion, so even a 1 MB input cannot overflow the stack.
- Syntax and flags:
  - Lookbehind `(?<=…)` `(?<!…)` matches **right to left**, as the spec requires.
  - The `m`, `s`, `u`, `y` and `d` (`indices`) flags.
  - Named groups and `\k<name>`.
  - Annex B compatibility (`{`, `]`, octal escapes…).
- Unicode:
  - Real Unicode general category tables (`\p{L}`, `\p{Lu}`, `\p{N}`…, generated with `tests/unitab.py`).
  - Scripts (`\p{Script=Greek}`) and emoji properties.
  - Case-insensitive matching for Turkish, Greek and Cyrillic.
- Single-character loops (`\s*`, `[^"]+`, `.*`) run as a single instruction. `test/match/replace/split` use the core directly without building a result array, which is about 7× faster over 200,000 matches.
- Catastrophic backtracking (`/(a+)+$/`) is cut off by a step budget (`RangeError`), so the tab does not freeze.
- Results match V8 on a 123-pattern test. For rare constructs it cannot compile (`v`-flag set operations, unknown `\p{…}`), it falls back to the old `std::regex` path. The `MER_OLD_REGEX=1` environment variable forces the old engine.

### Asynchronous networking (fetch / XHR)

`fetch()` and asynchronous `XMLHttpRequest` no longer **block** the tab's thread. The request goes out on a background thread, and the result returns to the tab's task queue (`Host::RunAsync`, `main.cpp` → `PageHost::RunAsync`). Sites that fire dozens of API requests load them in parallel, and the page does not freeze while waiting.

- Cancellation with `AbortController` / `signal`, `xhr.abort()`, and the old response is ignored after `open()`.
- Request bodies: string, `ArrayBuffer`, `TypedArray`, `DataView`, `Blob`, `URLSearchParams` and `FormData` (with an automatic `Content-Type`). Previously only strings were sent, and the `Content-Type` header was sent twice.
- XHR `responseType`: `json`, `arraybuffer`, `blob`, `document`.

### Updates: GitHub Releases (v6.4)

Menu → **About merOS Shield / Updates** (or `about:update` in the address bar) opens like Chrome's "About" page. It shows one of these states: "merOS Shield is up to date", "A new version is ready → Update now", a download progress bar, or "Restart".

- The version is `kAppVersion` in `src/version.h`, and the repository is `kUpdateRepo` (`owner/repo`). To change it without rebuilding, put `merOS_guncelleme.txt` next to the exe; its first line is `owner/repo` or `https://github.com/owner/repo`.
- The updater reads `https://api.github.com/repos/<repo>/releases/latest` and compares the tag (e.g. `v6.5.0`) with `kAppVersion`. It checks silently in the background at startup. If a new version exists, a **●** mark appears in the menu.
- The release must have an asset named **`merOSShield.exe`**.
  - Downloads are only made from `github.com` / `*.githubusercontent.com`.
  - The file is verified against the **SHA-256 digest** provided by GitHub; on a mismatch it is not used.
  - The `MZ` header is checked.
- Installation:
  - The running exe is renamed to `merOSShield.exe.old` and the new one takes its place. If something fails, the old version is restored.
  - The old file is deleted at the next launch.
  - If the program is in a folder it cannot write to (e.g. Program Files), a clear error message is shown.
- **Android:** the same release is used. The app picks the `.apk` asset (e.g. `merOS-Shield.apk`), verifies its SHA-256, saves it to *Downloads/merOS Shield* and opens the Android installer; Android also checks that the new APK is signed with the same key. Open it from the menu → *merOS Shield about / update*.
- **Publishing a new version:**
  1. Bump `kAppVersion` and build Release.
  2. On GitHub, go to *Releases → Draft a new release* and use the tag `v6.5.0`.
  3. Attach `bin\x64\Release\merOSShield.exe` and click *Publish*.

  Release notes are shown on the update page (`#` headings, `-` bullets, `**bold**`).

### Site compatibility: CSS, CSSOM, real getComputedStyle (v6.2)

This version was **measured** against real Chrome (`tests/layoutdiff`): the same page is laid out in both Chrome and MerEngine, and every element's box is compared.
- On 96 real template pages (Bootstrap/AdminLTE/StartBootstrap), the share of correctly positioned boxes went from 34% → 47%.
- On a 50-item modern CSS feature test, 49/50 match Chrome.

- **The `rem` unit** is now relative to the `<html>` font size. It used to be a fixed 16px, so on sites using `html{font-size:62.5%}` everything was 1.6× too large.
- **CSS Nesting:** `.card { & .title {…} .icon {…} @media (…) {…} }`. This is very common on modern sites; inner rules used to be ignored entirely.
- **`@layer` cascade order:** unlayered rules beat layered ones, the `@layer a, b;` order is respected, `!important` reverses the order, and `@import … layer()` works (Tailwind v4).
- **`@property`** initial values, **`:nth-child(… of S)`**, and invalid-value checks in **`@supports not (…)`**.
- **`line-height: normal`** uses the font's real line height. Percentage `line-height` inherits correctly, and headings no longer force `line-height` to 1.2.
- **`letter-spacing` / `word-spacing`** (previously missing entirely). `text-transform` is now also applied when measuring intrinsic width, so uppercase buttons no longer wrap to a second line.
- **Flex:** stretching to the container in `.h-100` cards (equal-height cards), cross-axis `margin: auto` (`my-auto`) and box sizing.
- **Form controls:** height of `<input>`s with CSS padding/borders, `<textarea rows>`, and `border-box` for `<select>` and buttons.
- **CSSOM:** `<style>.sheet`, `document.styleSheets`, `insertRule`/`deleteRule`, `cssRules` and `rule.style.setProperty`. **emotion, styled-components and MUI** inject styles this way in production. Without `.sheet`, these React sites used to open blank or unstyled.
- **Real `getComputedStyle`:** it used to return fixed values for every element (`display:block`, `position:static`, black color…). It now reads the computed style: display, position, colors, margins, flex, z-index, `--variables` and more.
- **`<link>` `load` event** and reflected attributes (`link.rel`, `link.media`, `script.type`, `img.srcset`…). `<link rel="preload" onload="this.rel='stylesheet'">`, `media="print" onload="this.media='all'"`, and CSS files that Vite/webpack add from JS are now applied.
- `getBoundingClientRect` now returns the real border box of every block box. For boxes without a background, it used to return the union of their content.
- Tests: `tests/js/cssom.js` (16) and `tests/js/linkload.js`. Verified with the emotion, styled-components and React production bundles.

### Web Worker, WebSocket, top-level await (v6.1)

- **Web Worker / SharedWorker:** `new Worker(url)` now really runs; it used to be a placeholder that closed with an error event.
  - The worker script runs on the same merJS thread as the page, in its own `self` scope. There is no `window`/`document`, `self instanceof WorkerGlobalScope` is true, and top-level `var`s do not leak into the page.
  - `postMessage` is always asynchronous and uses structured clone. `Map`, `Set`, `Date`, cycles and `TypedArray` are copied, and `MessagePort`/`Blob` identity is preserved. A function throws `DataCloneError`.
  - Also supported: `importScripts`, module workers (`{type:'module'}`), `blob:`/`data:` URLs, `terminate()`/`close()` (which cancel timers), error events and `MessageChannel` port transfer (Comlink style).
- **WebSocket:** real connections through WinHTTP's WebSocket API (`ws://`, `wss://`). `ws://` from an HTTPS page is blocked.
  - Text and binary messages (`binaryType` `blob`/`arraybuffer`) and subprotocol selection.
  - `close(code, reason)`, server-initiated close and `CloseEvent`.
  - Connecting and waiting for messages happen on a background thread. Closing the tab cuts any pending connection.
- **Top-level `await` (modules):** `await` and `for await` outside functions work in `<script type="module">` and `import()` bodies. A module body can suspend. `import()` resolves when the body finishes, and `export const x = await ...` exports correctly.
- **`data:` and `blob:` URLs:** `fetch('data:...')`, `import(URL.createObjectURL(blob))` and `import('data:text/javascript,...')` are supported.
- **MessagePort queue:** messages are held until `start()` is called or `onmessage` is set. Messages that arrived early used to be lost.
- **Fix:** a `TypedArray` whose `.buffer` had not yet been read crashed inside `structuredClone` (null pointer).
- Tests: `tests/js/worker.js` (24), `tests/js/websocket.js` (25, using the echo server in the Linux test harness) and `tests/js/tla.js` (8). `js_runner` now runs `Host::RunAsync` with real threads.

### merJS speedups

- **Variable lookup:** names are turned into atoms (integers) at parse time, so the scope chain is searched by atom instead of by string comparison.
- **Lazy parsing:** function bodies are skipped by bracket matching until their first call (as in V8). Immediately invoked `(function(){...})()` patterns are parsed directly. Parsing is about 3× faster on large scripts.
- **AST arena + string pool:** nodes are allocated in blocks, and identical identifiers are stored once.
- **Fast paths:**
  - Numeric binary operations and `ToInt32`.
  - `s += x` appends in place when the string has a single owner, so building a string in a loop is O(n) instead of O(n²).
  - A regex input cache.
- Result: a large library benchmark script went from 5.1 s → about 1.45 s.

### Rendering quality

- **`box-shadow`:** multiple shadows, `spread`, color/transparency. Blur is drawn with rounded rectangles layered on a Gaussian distribution (σ = blur/2). On transparent boxes the shadow does not bleed under the box. (`inset` is not drawn yet.)
- **Gradients:**
  - `linear-gradient` (angles, `to right`, `to top right` corner directions), `radial-gradient` (ellipse/`circle`) and `repeating-linear/radial-gradient`.
  - Percentage and px stops, and double-position stops (`#111 0 10px`).
  - Clipping with `border-radius`, and `opacity`.
- **`text-overflow: ellipsis`** (single line, `nowrap` + `overflow:hidden`) and **`-webkit-line-clamp`** (`display:-webkit-box`) cut overflowing text with `…`, so YouTube video titles and descriptions look as they do in Chrome.
- Verified side by side against headless Chromium screenshots. `EngineTests` includes layout tests for these.

## Security and privacy

- **HTTPS first:** HTTP URLs are upgraded to HTTPS first, and plain HTTP needs explicit approval. Invalid certificates are never bypassed.
- **Ad and tracker blocker:** subresource requests to known domains (images, CSS, scripts, fetch/XHR, modules) are dropped before they reach the network.
- **Single policy point:** `fetch`, `XMLHttpRequest` and `import` requests made from JS go through the same rules as the page (`CheckRequest`). Mixed content is blocked.
- **CORS and cookies:**
  - Cross-origin requests send an `Origin` header, and the response is checked against `Access-Control-Allow-Origin`.
  - Cookies only go to the same origin. There are no third-party cookies, and no cookies are written to disk.
  - Subresource, `fetch`/XHR and module requests send `Referer` using Chrome's default policy (`strict-origin-when-cross-origin`):
    - the full URL to the same origin;
    - only the origin (`https://site.com/`) to other origins;
    - nothing from HTTPS to HTTP.

    (The YouTube embedded player fails with "Video player configuration error" / error 153 without a Referer.)
  - Top-level navigations do not send a Referer.
- **Local files:** web pages cannot reach files on the computer. A local page can only load files from its own folder.
- **JS sandbox:** each tab runs on its own thread with step, memory and recursion limits. The user can stop scripts, and there are no pop-up windows.
- **Anti-phishing:** URLs like `user@bank.com@evil.site` are stopped with a warning.
- **Redirect checks:**
  - Redirects are followed manually, up to 10.
  - Blocked: downgrades from HTTPS to HTTP, and redirects from a public site to the local network (127.0.0.1, 192.168.x.x, 169.254.169.254 …).
  - Manually added `Cookie`/`Authorization` headers are not carried to another origin.
- **Local network protection:** public web pages cannot send requests to addresses on the local network (router, NAS, `localhost` services).
- **Cookie rules:**
  - JS cannot read, overwrite or create `HttpOnly` cookies.
  - `Secure` cookies are only sent over HTTPS.
  - `Set-Cookie` is not exposed to JS.
  - Cookie lines with control characters are rejected.
- **Forbidden request headers:** headers like `Host`, `Cookie`, `Origin`, `Referer` and `Sec-*` cannot be set from `fetch`/XHR, and CR/LF in headers is stripped.
- **Clipboard:** pages cannot read the system clipboard or silently change it (`navigator.clipboard` is per tab).
- **Secure randomness:** `crypto.getRandomValues` / `randomUUID` use the operating system's cryptographic generator (BCrypt).
- **Local file reader:** device names (`CON`, `NUL`, `COM1` …), NTFS alternate data streams, UNC paths, `..` segments and encoded NUL are rejected. Only disk files are opened.
- **Internal pages:** web pages cannot open the `about:` settings pages, and scripts do not run on error and source pages.
- **MP4 parser:** all box/sample counts and lengths are bounded against overflow (corrupt or malicious videos).
- **OS mitigations:** CFG, System32-only DLLs, no remote/low-integrity DLLs, strict handle checks and no non-system fonts.

---

## Known limitations

- **Video:** only H.264 + AAC (MP4). There is no VP9/AV1/Opus/WebM or DRM content, and audio is muted when `playbackRate` is not 1. YouTube's player script is heavy in merJS, so stream start may be delayed.
- **Tab isolation** is thread-level, not process-level.
  - Script hangs and memory blowups are isolated.
  - A crash in the engine's own (C++) code still closes the whole browser. A crash report is written to `merOS_cokme.txt`.
  - A non-script (native) infinite loop cannot be interrupted; the tab can only be closed and abandoned.
  - There are no multi-process (AppContainer) rendering processes yet.
- **Very large single-page apps** (Gmail, YouTube's desktop JS) do not fully work in merJS.
- **Shadow DOM:** `adoptedStyleSheets`, `<link rel=stylesheet>` inside shadow trees, `::part()`, customized built-in elements (`is="..."`) and form-associated custom elements (`ElementInternals`) are not available yet.
- **Missing APIs:** `EventSource` and `WebAssembly` (`EventSource` is a placeholder that closes with an error event). IndexedDB is not persistent (cleared when the tab closes), and SubtleCrypto only supports `digest`.
- **Workers** run on the same thread as the page. Asynchrony is correct, but there is no real parallelism (heavy worker computation also makes the page wait). A free assignment inside a worker (`x = 1`, without `var`) writes to the page's global object.
- **Android:** WebSocket runs on its own RFC 6455 implementation (`src/ws_core.cpp`) over Java sockets/TLS with SNI and hostname verification. Cookies (including session cookies) are kept in the app's private folder so sign-ins survive restarts; *History → Delete cookies and sessions* clears them.
- **merJS modules:** a module that statically `import`s a module containing top-level `await` does not wait for it to finish (dynamic `import()` does). `await` in very rare positions (a class computed key, a destructuring default, an `x++` target) falls back to the old synchronous wait path.

## Roadmap

- [x] fetch / XHR / Headers, TypedArray, TextEncoder/Decoder, ES modules, Intl
- [x] Real async/await, lazy generators, async generators, `for await`
- [x] Custom Elements + Shadow DOM (Lit 3 compatible)
- [x] merJS speedups (atoms, lazy parsing, fast paths)
- [x] Real video playback (MSE, H.264/AAC)
- [x] Shadows, gradients, ellipsis / line clamp
- [x] Proxy/Reflect, Web API bundle, tag prototypes, own regex engine (merRx), async fetch/XHR
- [x] IndexedDB (in memory), crypto.subtle.digest, Function.prototype.toString
- [x] Web Worker / SharedWorker, WebSocket, top-level await in modules
- [x] CSS Nesting, @layer, rem, letter-spacing, CSSOM (emotion/styled-components), real getComputedStyle
- [x] Hybrid YouTube player, auto-update via GitHub Releases, crash reports
- [x] Turkish / English UI
- [x] Tabbed browsing
- [x] Find in page, text selection, clipboard, right-click menu, page source
- [x] position: fixed/absolute, z-index, border-radius, mask icons, SVG
- [x] YouTube view (search, channel, playlist, video page)
- [x] Per-tab threads, hang watchdog, "Stop page"
- [ ] Persistent IndexedDB, EventSource
- [ ] Bookmarks and history page
- [ ] Download manager (with confirmation)
- [ ] Multi-process architecture: restricted rendering processes inside AppContainer
