// merOS Shield Android (deneysel): arayuz ve platform katmani.
// Java siniflari (Main, PageView, Cb) yalnizca "native" yontemlerden olusur (tools/classes.py);
// tum mantik burada, Android cerceve siniflarini (View, Canvas, Paint, HttpURLConnection,
// BitmapFactory...) JNI ile kullanir. Tarayici cercevesi (alt adres cubugu, menu, ikonlar)
// hazir Android bilesenleri yerine dogrudan Canvas'a cizilir.
#include <jni.h>
#include <pthread.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include "platform_android.h"
#include "updater.h"
#include "url.h"
#include "util.h"

using namespace mer;

namespace {

JavaVM* g_vm = nullptr;
pthread_key_t g_detachKey;

void DetachThread(void*) { if (g_vm) g_vm->DetachCurrentThread(); }

void ClearExc(JNIEnv* env) {
    if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); }
}
bool Failed(JNIEnv* env) {
    if (env->ExceptionCheck()) { env->ExceptionClear(); return true; }
    return false;
}

struct Frame {
    JNIEnv* env;
    explicit Frame(JNIEnv* e, int n = 64) : env(e) { env->PushLocalFrame(n); }
    ~Frame() { env->PopLocalFrame(nullptr); }
};

jclass GRef(JNIEnv* env, const char* name) {
    jclass c = env->FindClass(name);
    if (!c) { ClearExc(env); return nullptr; }
    jclass g = static_cast<jclass>(env->NewGlobalRef(c));
    env->DeleteLocalRef(c);
    return g;
}

// ---------------- Cerceve siniflari ----------------
struct Jc {
    jclass String, URL, HttpURLConnection, InputStream, OutputStream, Paint, Typeface, Canvas, Bitmap, BitmapFactory, BFOptions, RectF, Rect,
        Path, PathDirection, LinearGradient, RadialGradient, TileMode, BlurMaskFilter, BlurStyle, PorterDuffColorFilter, PorterDuffMode,
        PaintStyle, PaintCap, PaintJoin, FontMetrics, Handler, Looper, MotionEvent, VelocityTracker, OverScroller, View, ViewGroup,
        FrameLayout, FrameLP, MarginLP, EditText, TextView, AlertDialogBuilder, Intent, Uri, CookieManager, CookieHandler, CookiePolicy,
        Activity, Resources, Configuration, DisplayMetrics, InputMethodManager, Window, Cb, PageView, Main, Toast, Dialog, Object,
        GradientDrawable, SystemClock, ClipboardManager, ClipData, BitmapConfig;
} C;

struct Jm {
    // ag
    jmethodID URL_init, URL_openConnection, Conn_setRequestMethod, Conn_setRequestProperty, Conn_setFollow, Conn_setConnectTimeout,
        Conn_setReadTimeout, Conn_setDoOutput, Conn_getOutputStream, Conn_getResponseCode, Conn_getURL, Conn_getContentType,
        Conn_getInputStream, Conn_getErrorStream, Conn_disconnect, IS_read, IS_close, OS_write, OS_close, URL_toString,
        Conn_getContentLengthLong;
    // guncelleme: APK'yi Indirilenler'e yaz + yukleyiciyi ac (istege bagli; bulunamazsa guncelleme elle yapilir)
    jclass ContentValues = nullptr, ContentResolver = nullptr, MSDownloads = nullptr;
    jmethodID CV_init = nullptr, CV_putStr = nullptr, Act_getContentResolver = nullptr, CR_insert = nullptr, CR_openOutputStream = nullptr,
        Intent_setDataAndType = nullptr, Intent_addFlags = nullptr;
    jobject DownloadsUri = nullptr;
    // WebSocket tasiyicisi: TCP soket + TLS (istege bagli)
    jclass Socket = nullptr, InetSockAddr = nullptr, SSLSockFactory = nullptr, SSLSocket = nullptr, HttpsConn = nullptr, HostVerifier = nullptr;
    jmethodID Sock_init = nullptr, Sock_connect = nullptr, Sock_setSoTimeout = nullptr, Sock_getIn = nullptr, Sock_getOut = nullptr,
        Sock_close = nullptr, Sock_setNoDelay = nullptr, ISA_init = nullptr, SSF_getDefault = nullptr, SSF_createLayered = nullptr,
        SSL_startHandshake = nullptr, SSL_getSession = nullptr, Https_defaultVerifier = nullptr, HV_verify = nullptr, IS_readOff = nullptr,
        OS_writeOff = nullptr, OS_flush = nullptr;
    // kalici cerezler (CookieStore <-> dosya) ve uygulama klasoru
    jclass CookieStore = nullptr, List = nullptr, URI = nullptr, HttpCookie = nullptr, File = nullptr;
    jmethodID CM_getCookieStore = nullptr, CS_getURIs = nullptr, CS_get = nullptr, CS_add = nullptr, CS_removeAll = nullptr, List_size = nullptr,
        List_get = nullptr, URI_create = nullptr, HC_init = nullptr, HC_getName = nullptr, HC_getValue = nullptr, HC_getDomain = nullptr,
        HC_getPath = nullptr, HC_getMaxAge = nullptr, HC_getSecure = nullptr, HC_isHttpOnly = nullptr, HC_hasExpired = nullptr,
        HC_getVersion = nullptr, HC_setDomain = nullptr, HC_setPath = nullptr, HC_setMaxAge = nullptr, HC_setSecure = nullptr,
        HC_setHttpOnly = nullptr, HC_setVersion = nullptr, Act_getFilesDir = nullptr, File_getAbsolutePath = nullptr, Activity_onPause = nullptr;
    // cizim
    jmethodID Paint_init, Paint_setColor, Paint_setStyle, Paint_setStrokeWidth, Paint_setTextSize, Paint_setTypeface, Paint_setShader,
        Paint_setMaskFilter, Paint_setColorFilter, Paint_measureText, Paint_getFontMetrics, Paint_setStrokeCap, Paint_setStrokeJoin,
        Paint_setShadowLayer, Paint_clearShadowLayer, Typeface_create, Canvas_drawRect, Canvas_drawRoundRect, Canvas_drawText,
        Canvas_drawBitmap, Canvas_save, Canvas_restore, Canvas_clipRect, Canvas_clipPath, Canvas_clipOutRect, Canvas_scale,
        Canvas_translate, Canvas_drawColor, Canvas_drawPath, Canvas_drawCircle, Canvas_rotate, Bitmap_getWidth, Bitmap_getHeight,
        BF_decodeByteArray, BFO_init, RectF_init, RectF_set, Rect_init, Rect_set, Path_init, Path_reset, Path_addRoundRect, Path_moveTo,
        Path_lineTo, Path_quadTo, Path_addCircle, Path_arcTo, Bitmap_create, Bitmap_copyFromBuffer, LinearGradient_init, RadialGradient_init, BlurMaskFilter_init, PDCF_init;
    // arayuz
    jmethodID Handler_init, Handler_post, Looper_getMainLooper, ME_getActionMasked, ME_getX, ME_getY, VT_obtain, VT_addMovement,
        VT_computeCurrentVelocity, VT_getYVelocity, VT_clear, OS_init, OS_fling, OS_computeScrollOffset, OS_getCurrY, OS_forceFinished,
        View_invalidate, View_postInvalidateOnAnimation, View_setPadding, View_requestFocus, View_getWindowToken,
        View_setFocusableInTouchMode, View_setBackground, View_setVisibility, View_setElevation, View_setSystemUiVisibility,
        VG_addView, FL_init, FLP_init, MLP_setMargins, EditText_init, TV_setText, TV_getText, TV_setSingleLine, TV_setImeOptions,
        TV_setInputType, TV_setOnEditorActionListener, TV_addTextChangedListener, TV_setHint, TV_setTextSize, TV_setTextColor,
        TV_setHintTextColor, TV_setGravity, TV_selectAll, GD_init, GD_setColor, GD_setCornerRadius, GD_setStroke, ADB_init, ADB_setTitle,
        ADB_setView, ADB_setPositive, ADB_setNegative, ADB_show, Dialog_getWindow, Window_setSoftInputMode, Window_setStatusBarColor,
        Window_setNavigationBarColor, Window_getDecorView, Window_addFlags, Window_clearFlags, Handler_postDelayed, Intent_initUri, Intent_initAction, Intent_setType, Intent_putExtra,
        Intent_createChooser, Activity_startActivity, Uri_parse, Activity_setContentView, Activity_getIntent, Intent_getDataString,
        Activity_onCreate, Activity_onBackPressed, Activity_onDestroy, Activity_onConfigurationChanged, Activity_getResources,
        Activity_getWindow, Activity_requestWindowFeature, Res_getDisplayMetrics, Res_getConfiguration, Activity_getSystemService,
        IMM_hide, IMM_show, Cb_init, PV_init, Obj_toString, CM_init, CH_setDefault, Toast_makeText, Toast_show, SC_uptimeMillis,
        Clip_newPlainText, CBM_setPrimaryClip;
    jfieldID Cb_id, DM_density, Cfg_uiMode, FM_ascent, FM_descent, FM_leading, BFO_inJustDecodeBounds, BFO_inSampleSize, BFO_outWidth,
        BFO_outHeight;
    jobject Argb8888, StyleFill, StyleStroke, CapRound, JoinRound, DirCW, TileClamp, BlurNormal, ModeSrcIn, TfSans, TfSerif, TfMono, PolicyOriginal;
} M;

bool InitJni(JNIEnv* env) {
#define CLS(f, n) C.f = GRef(env, n); if (!C.f) return false;
#define MID(f, c, n, s) M.f = env->GetMethodID(C.c, n, s); if (!M.f) { ClearExc(env); return false; }
#define SMID(f, c, n, s) M.f = env->GetStaticMethodID(C.c, n, s); if (!M.f) { ClearExc(env); return false; }
#define FID(f, c, n, s) M.f = env->GetFieldID(C.c, n, s); if (!M.f) { ClearExc(env); return false; }
    auto SObj = [&](jclass c, const char* n, const char* s) -> jobject {
        jfieldID f = env->GetStaticFieldID(c, n, s);
        if (!f) { ClearExc(env); return nullptr; }
        jobject o = env->GetStaticObjectField(c, f);
        jobject g = env->NewGlobalRef(o);
        env->DeleteLocalRef(o);
        return g;
    };
    CLS(String, "java/lang/String") CLS(Object, "java/lang/Object")
    CLS(URL, "java/net/URL") CLS(HttpURLConnection, "java/net/HttpURLConnection") CLS(InputStream, "java/io/InputStream")
    CLS(OutputStream, "java/io/OutputStream") CLS(Paint, "android/graphics/Paint") CLS(Typeface, "android/graphics/Typeface")
    CLS(Canvas, "android/graphics/Canvas") CLS(Bitmap, "android/graphics/Bitmap") CLS(BitmapFactory, "android/graphics/BitmapFactory")
    CLS(BFOptions, "android/graphics/BitmapFactory$Options") CLS(RectF, "android/graphics/RectF") CLS(Rect, "android/graphics/Rect")
    CLS(Path, "android/graphics/Path") CLS(PathDirection, "android/graphics/Path$Direction") CLS(LinearGradient, "android/graphics/LinearGradient")
    CLS(RadialGradient, "android/graphics/RadialGradient") CLS(TileMode, "android/graphics/Shader$TileMode")
    CLS(BlurMaskFilter, "android/graphics/BlurMaskFilter") CLS(BlurStyle, "android/graphics/BlurMaskFilter$Blur")
    CLS(PorterDuffColorFilter, "android/graphics/PorterDuffColorFilter") CLS(PorterDuffMode, "android/graphics/PorterDuff$Mode")
    CLS(PaintStyle, "android/graphics/Paint$Style") CLS(PaintCap, "android/graphics/Paint$Cap") CLS(PaintJoin, "android/graphics/Paint$Join")
    CLS(FontMetrics, "android/graphics/Paint$FontMetrics")
    CLS(Handler, "android/os/Handler") CLS(Looper, "android/os/Looper") CLS(MotionEvent, "android/view/MotionEvent")
    CLS(VelocityTracker, "android/view/VelocityTracker") CLS(OverScroller, "android/widget/OverScroller") CLS(View, "android/view/View")
    CLS(ViewGroup, "android/view/ViewGroup") CLS(FrameLayout, "android/widget/FrameLayout")
    CLS(FrameLP, "android/widget/FrameLayout$LayoutParams") CLS(MarginLP, "android/view/ViewGroup$MarginLayoutParams")
    CLS(EditText, "android/widget/EditText") CLS(TextView, "android/widget/TextView")
    CLS(AlertDialogBuilder, "android/app/AlertDialog$Builder") CLS(Dialog, "android/app/Dialog") CLS(Intent, "android/content/Intent")
    CLS(Uri, "android/net/Uri") CLS(CookieManager, "java/net/CookieManager") CLS(CookieHandler, "java/net/CookieHandler")
    CLS(CookiePolicy, "java/net/CookiePolicy") CLS(Activity, "android/app/Activity")
    CLS(Resources, "android/content/res/Resources") CLS(Configuration, "android/content/res/Configuration")
    CLS(DisplayMetrics, "android/util/DisplayMetrics")
    CLS(InputMethodManager, "android/view/inputmethod/InputMethodManager") CLS(Window, "android/view/Window")
    CLS(Cb, "com/meros/shield/Cb") CLS(PageView, "com/meros/shield/PageView") CLS(Main, "com/meros/shield/Main")
    CLS(Toast, "android/widget/Toast") CLS(GradientDrawable, "android/graphics/drawable/GradientDrawable")
    CLS(SystemClock, "android/os/SystemClock") CLS(ClipboardManager, "android/content/ClipboardManager") CLS(ClipData, "android/content/ClipData")
    CLS(BitmapConfig, "android/graphics/Bitmap$Config")

    MID(URL_init, URL, "<init>", "(Ljava/lang/String;)V") MID(URL_openConnection, URL, "openConnection", "()Ljava/net/URLConnection;")
    MID(URL_toString, URL, "toString", "()Ljava/lang/String;")
    MID(Conn_setRequestMethod, HttpURLConnection, "setRequestMethod", "(Ljava/lang/String;)V")
    MID(Conn_setRequestProperty, HttpURLConnection, "setRequestProperty", "(Ljava/lang/String;Ljava/lang/String;)V")
    MID(Conn_setFollow, HttpURLConnection, "setInstanceFollowRedirects", "(Z)V")
    MID(Conn_setConnectTimeout, HttpURLConnection, "setConnectTimeout", "(I)V") MID(Conn_setReadTimeout, HttpURLConnection, "setReadTimeout", "(I)V")
    MID(Conn_setDoOutput, HttpURLConnection, "setDoOutput", "(Z)V")
    MID(Conn_getOutputStream, HttpURLConnection, "getOutputStream", "()Ljava/io/OutputStream;")
    MID(Conn_getResponseCode, HttpURLConnection, "getResponseCode", "()I") MID(Conn_getURL, HttpURLConnection, "getURL", "()Ljava/net/URL;")
    MID(Conn_getContentType, HttpURLConnection, "getContentType", "()Ljava/lang/String;")
    MID(Conn_getInputStream, HttpURLConnection, "getInputStream", "()Ljava/io/InputStream;")
    MID(Conn_getErrorStream, HttpURLConnection, "getErrorStream", "()Ljava/io/InputStream;")
    MID(Conn_disconnect, HttpURLConnection, "disconnect", "()V")
    MID(IS_read, InputStream, "read", "([B)I") MID(IS_close, InputStream, "close", "()V")
    MID(OS_write, OutputStream, "write", "([B)V") MID(OS_close, OutputStream, "close", "()V")
    MID(Conn_getContentLengthLong, HttpURLConnection, "getContentLengthLong", "()J")
    {   // istege bagli: guncelleme yukleyicisi
        auto opt = [&](const char* n) -> jclass { jclass c = env->FindClass(n); if (!c) { ClearExc(env); return nullptr; } jclass g = (jclass)env->NewGlobalRef(c); env->DeleteLocalRef(c); return g; };
        auto om = [&](jclass c, const char* n, const char* sg) -> jmethodID { if (!c) return nullptr; jmethodID m = env->GetMethodID(c, n, sg); if (!m) ClearExc(env); return m; };
        M.ContentValues = opt("android/content/ContentValues");
        M.ContentResolver = opt("android/content/ContentResolver");
        M.MSDownloads = opt("android/provider/MediaStore$Downloads");
        M.CV_init = om(M.ContentValues, "<init>", "()V");
        M.CV_putStr = om(M.ContentValues, "put", "(Ljava/lang/String;Ljava/lang/String;)V");
        M.Act_getContentResolver = om(C.Activity, "getContentResolver", "()Landroid/content/ContentResolver;");
        M.CR_insert = om(M.ContentResolver, "insert", "(Landroid/net/Uri;Landroid/content/ContentValues;)Landroid/net/Uri;");
        M.CR_openOutputStream = om(M.ContentResolver, "openOutputStream", "(Landroid/net/Uri;)Ljava/io/OutputStream;");
        M.Intent_setDataAndType = om(C.Intent, "setDataAndType", "(Landroid/net/Uri;Ljava/lang/String;)Landroid/content/Intent;");
        M.Intent_addFlags = om(C.Intent, "addFlags", "(I)Landroid/content/Intent;");
        if (M.MSDownloads) M.DownloadsUri = SObj(M.MSDownloads, "EXTERNAL_CONTENT_URI", "Landroid/net/Uri;");
        auto osm = [&](jclass c, const char* n, const char* sg) -> jmethodID { if (!c) return nullptr; jmethodID m = env->GetStaticMethodID(c, n, sg); if (!m) ClearExc(env); return m; };
        M.Socket = opt("java/net/Socket");
        M.InetSockAddr = opt("java/net/InetSocketAddress");
        M.SSLSockFactory = opt("javax/net/ssl/SSLSocketFactory");
        M.SSLSocket = opt("javax/net/ssl/SSLSocket");
        M.HttpsConn = opt("javax/net/ssl/HttpsURLConnection");
        M.HostVerifier = opt("javax/net/ssl/HostnameVerifier");
        M.Sock_init = om(M.Socket, "<init>", "()V");
        M.Sock_connect = om(M.Socket, "connect", "(Ljava/net/SocketAddress;I)V");
        M.Sock_setSoTimeout = om(M.Socket, "setSoTimeout", "(I)V");
        M.Sock_getIn = om(M.Socket, "getInputStream", "()Ljava/io/InputStream;");
        M.Sock_getOut = om(M.Socket, "getOutputStream", "()Ljava/io/OutputStream;");
        M.Sock_close = om(M.Socket, "close", "()V");
        M.Sock_setNoDelay = om(M.Socket, "setTcpNoDelay", "(Z)V");
        M.ISA_init = om(M.InetSockAddr, "<init>", "(Ljava/lang/String;I)V");
        M.SSF_getDefault = osm(M.SSLSockFactory, "getDefault", "()Ljavax/net/SocketFactory;");
        M.SSF_createLayered = om(M.SSLSockFactory, "createSocket", "(Ljava/net/Socket;Ljava/lang/String;IZ)Ljava/net/Socket;");
        M.SSL_startHandshake = om(M.SSLSocket, "startHandshake", "()V");
        M.SSL_getSession = om(M.SSLSocket, "getSession", "()Ljavax/net/ssl/SSLSession;");
        M.Https_defaultVerifier = osm(M.HttpsConn, "getDefaultHostnameVerifier", "()Ljavax/net/ssl/HostnameVerifier;");
        M.HV_verify = om(M.HostVerifier, "verify", "(Ljava/lang/String;Ljavax/net/ssl/SSLSession;)Z");
        M.IS_readOff = om(C.InputStream, "read", "([BII)I");
        M.OS_writeOff = om(C.OutputStream, "write", "([BII)V");
        M.OS_flush = om(C.OutputStream, "flush", "()V");
        M.CookieStore = opt("java/net/CookieStore");
        M.List = opt("java/util/List");
        M.URI = opt("java/net/URI");
        M.HttpCookie = opt("java/net/HttpCookie");
        M.File = opt("java/io/File");
        M.CM_getCookieStore = om(C.CookieManager, "getCookieStore", "()Ljava/net/CookieStore;");
        M.CS_getURIs = om(M.CookieStore, "getURIs", "()Ljava/util/List;");
        M.CS_get = om(M.CookieStore, "get", "(Ljava/net/URI;)Ljava/util/List;");
        M.CS_add = om(M.CookieStore, "add", "(Ljava/net/URI;Ljava/net/HttpCookie;)V");
        M.CS_removeAll = om(M.CookieStore, "removeAll", "()Z");
        M.List_size = om(M.List, "size", "()I");
        M.List_get = om(M.List, "get", "(I)Ljava/lang/Object;");
        M.URI_create = osm(M.URI, "create", "(Ljava/lang/String;)Ljava/net/URI;");
        M.HC_init = om(M.HttpCookie, "<init>", "(Ljava/lang/String;Ljava/lang/String;)V");
        M.HC_getName = om(M.HttpCookie, "getName", "()Ljava/lang/String;");
        M.HC_getValue = om(M.HttpCookie, "getValue", "()Ljava/lang/String;");
        M.HC_getDomain = om(M.HttpCookie, "getDomain", "()Ljava/lang/String;");
        M.HC_getPath = om(M.HttpCookie, "getPath", "()Ljava/lang/String;");
        M.HC_getMaxAge = om(M.HttpCookie, "getMaxAge", "()J");
        M.HC_getSecure = om(M.HttpCookie, "getSecure", "()Z");
        M.HC_isHttpOnly = om(M.HttpCookie, "isHttpOnly", "()Z");
        M.HC_hasExpired = om(M.HttpCookie, "hasExpired", "()Z");
        M.HC_getVersion = om(M.HttpCookie, "getVersion", "()I");
        M.HC_setDomain = om(M.HttpCookie, "setDomain", "(Ljava/lang/String;)V");
        M.HC_setPath = om(M.HttpCookie, "setPath", "(Ljava/lang/String;)V");
        M.HC_setMaxAge = om(M.HttpCookie, "setMaxAge", "(J)V");
        M.HC_setSecure = om(M.HttpCookie, "setSecure", "(Z)V");
        M.HC_setHttpOnly = om(M.HttpCookie, "setHttpOnly", "(Z)V");
        M.HC_setVersion = om(M.HttpCookie, "setVersion", "(I)V");
        M.Act_getFilesDir = om(C.Activity, "getFilesDir", "()Ljava/io/File;");
        M.File_getAbsolutePath = om(M.File, "getAbsolutePath", "()Ljava/lang/String;");
        M.Activity_onPause = om(C.Activity, "onPause", "()V");
    }

    MID(Paint_init, Paint, "<init>", "(I)V") MID(Paint_setColor, Paint, "setColor", "(I)V")
    MID(Paint_setStyle, Paint, "setStyle", "(Landroid/graphics/Paint$Style;)V") MID(Paint_setStrokeWidth, Paint, "setStrokeWidth", "(F)V")
    MID(Paint_setTextSize, Paint, "setTextSize", "(F)V") MID(Paint_setTypeface, Paint, "setTypeface", "(Landroid/graphics/Typeface;)Landroid/graphics/Typeface;")
    MID(Paint_setShader, Paint, "setShader", "(Landroid/graphics/Shader;)Landroid/graphics/Shader;")
    MID(Paint_setMaskFilter, Paint, "setMaskFilter", "(Landroid/graphics/MaskFilter;)Landroid/graphics/MaskFilter;")
    MID(Paint_setColorFilter, Paint, "setColorFilter", "(Landroid/graphics/ColorFilter;)Landroid/graphics/ColorFilter;")
    MID(Paint_measureText, Paint, "measureText", "(Ljava/lang/String;)F")
    MID(Paint_getFontMetrics, Paint, "getFontMetrics", "()Landroid/graphics/Paint$FontMetrics;")
    MID(Paint_setStrokeCap, Paint, "setStrokeCap", "(Landroid/graphics/Paint$Cap;)V")
    MID(Paint_setStrokeJoin, Paint, "setStrokeJoin", "(Landroid/graphics/Paint$Join;)V")
    MID(Paint_setShadowLayer, Paint, "setShadowLayer", "(FFFI)V") MID(Paint_clearShadowLayer, Paint, "clearShadowLayer", "()V")
    SMID(Typeface_create, Typeface, "create", "(Landroid/graphics/Typeface;IZ)Landroid/graphics/Typeface;")
    MID(Canvas_drawRect, Canvas, "drawRect", "(FFFFLandroid/graphics/Paint;)V")
    MID(Canvas_drawRoundRect, Canvas, "drawRoundRect", "(FFFFFFLandroid/graphics/Paint;)V")
    MID(Canvas_drawText, Canvas, "drawText", "(Ljava/lang/String;FFLandroid/graphics/Paint;)V")
    MID(Canvas_drawBitmap, Canvas, "drawBitmap", "(Landroid/graphics/Bitmap;Landroid/graphics/Rect;Landroid/graphics/RectF;Landroid/graphics/Paint;)V")
    MID(Canvas_save, Canvas, "save", "()I") MID(Canvas_restore, Canvas, "restore", "()V")
    MID(Canvas_clipRect, Canvas, "clipRect", "(FFFF)Z") MID(Canvas_clipPath, Canvas, "clipPath", "(Landroid/graphics/Path;)Z")
    MID(Canvas_clipOutRect, Canvas, "clipOutRect", "(FFFF)Z") MID(Canvas_scale, Canvas, "scale", "(FF)V")
    MID(Canvas_translate, Canvas, "translate", "(FF)V") MID(Canvas_drawColor, Canvas, "drawColor", "(I)V")
    MID(Canvas_drawPath, Canvas, "drawPath", "(Landroid/graphics/Path;Landroid/graphics/Paint;)V")
    MID(Canvas_drawCircle, Canvas, "drawCircle", "(FFFLandroid/graphics/Paint;)V") MID(Canvas_rotate, Canvas, "rotate", "(FFF)V")
    SMID(Bitmap_create, Bitmap, "createBitmap", "(IILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;")
    MID(Bitmap_copyFromBuffer, Bitmap, "copyPixelsFromBuffer", "(Ljava/nio/Buffer;)V")
    MID(Bitmap_getWidth, Bitmap, "getWidth", "()I") MID(Bitmap_getHeight, Bitmap, "getHeight", "()I")
    SMID(BF_decodeByteArray, BitmapFactory, "decodeByteArray", "([BIILandroid/graphics/BitmapFactory$Options;)Landroid/graphics/Bitmap;")
    MID(BFO_init, BFOptions, "<init>", "()V")
    FID(BFO_inJustDecodeBounds, BFOptions, "inJustDecodeBounds", "Z") FID(BFO_inSampleSize, BFOptions, "inSampleSize", "I")
    FID(BFO_outWidth, BFOptions, "outWidth", "I") FID(BFO_outHeight, BFOptions, "outHeight", "I")
    MID(RectF_init, RectF, "<init>", "()V") MID(RectF_set, RectF, "set", "(FFFF)V")
    MID(Rect_init, Rect, "<init>", "()V") MID(Rect_set, Rect, "set", "(IIII)V")
    MID(Path_init, Path, "<init>", "()V") MID(Path_reset, Path, "reset", "()V")
    MID(Path_addRoundRect, Path, "addRoundRect", "(FFFFFFLandroid/graphics/Path$Direction;)V")
    MID(Path_moveTo, Path, "moveTo", "(FF)V") MID(Path_lineTo, Path, "lineTo", "(FF)V") MID(Path_quadTo, Path, "quadTo", "(FFFF)V")
    MID(Path_addCircle, Path, "addCircle", "(FFFLandroid/graphics/Path$Direction;)V")
    MID(Path_arcTo, Path, "arcTo", "(Landroid/graphics/RectF;FFZ)V")
    MID(LinearGradient_init, LinearGradient, "<init>", "(FFFF[I[FLandroid/graphics/Shader$TileMode;)V")
    MID(RadialGradient_init, RadialGradient, "<init>", "(FFF[I[FLandroid/graphics/Shader$TileMode;)V")
    MID(BlurMaskFilter_init, BlurMaskFilter, "<init>", "(FLandroid/graphics/BlurMaskFilter$Blur;)V")
    MID(PDCF_init, PorterDuffColorFilter, "<init>", "(ILandroid/graphics/PorterDuff$Mode;)V")
    FID(FM_ascent, FontMetrics, "ascent", "F") FID(FM_descent, FontMetrics, "descent", "F") FID(FM_leading, FontMetrics, "leading", "F")

    MID(Handler_init, Handler, "<init>", "(Landroid/os/Looper;)V") MID(Handler_post, Handler, "post", "(Ljava/lang/Runnable;)Z")
    SMID(Looper_getMainLooper, Looper, "getMainLooper", "()Landroid/os/Looper;")
    MID(ME_getActionMasked, MotionEvent, "getActionMasked", "()I") MID(ME_getX, MotionEvent, "getX", "()F") MID(ME_getY, MotionEvent, "getY", "()F")
    SMID(VT_obtain, VelocityTracker, "obtain", "()Landroid/view/VelocityTracker;")
    MID(VT_addMovement, VelocityTracker, "addMovement", "(Landroid/view/MotionEvent;)V")
    MID(VT_computeCurrentVelocity, VelocityTracker, "computeCurrentVelocity", "(I)V")
    MID(VT_getYVelocity, VelocityTracker, "getYVelocity", "()F") MID(VT_clear, VelocityTracker, "clear", "()V")
    MID(OS_init, OverScroller, "<init>", "(Landroid/content/Context;)V") MID(OS_fling, OverScroller, "fling", "(IIIIIIII)V")
    MID(OS_computeScrollOffset, OverScroller, "computeScrollOffset", "()Z") MID(OS_getCurrY, OverScroller, "getCurrY", "()I")
    MID(OS_forceFinished, OverScroller, "forceFinished", "(Z)V")
    MID(View_invalidate, View, "invalidate", "()V") MID(View_postInvalidateOnAnimation, View, "postInvalidateOnAnimation", "()V")
    MID(View_setPadding, View, "setPadding", "(IIII)V")
    MID(View_requestFocus, View, "requestFocus", "()Z") MID(View_getWindowToken, View, "getWindowToken", "()Landroid/os/IBinder;")
    MID(View_setFocusableInTouchMode, View, "setFocusableInTouchMode", "(Z)V")
    MID(View_setBackground, View, "setBackground", "(Landroid/graphics/drawable/Drawable;)V")
    MID(View_setVisibility, View, "setVisibility", "(I)V") MID(View_setElevation, View, "setElevation", "(F)V")
    MID(View_setSystemUiVisibility, View, "setSystemUiVisibility", "(I)V")
    MID(VG_addView, ViewGroup, "addView", "(Landroid/view/View;Landroid/view/ViewGroup$LayoutParams;)V")
    MID(FL_init, FrameLayout, "<init>", "(Landroid/content/Context;)V")
    MID(FLP_init, FrameLP, "<init>", "(III)V") MID(MLP_setMargins, MarginLP, "setMargins", "(IIII)V")
    MID(EditText_init, EditText, "<init>", "(Landroid/content/Context;)V")
    MID(TV_setText, TextView, "setText", "(Ljava/lang/CharSequence;)V") MID(TV_getText, TextView, "getText", "()Ljava/lang/CharSequence;")
    MID(TV_setSingleLine, TextView, "setSingleLine", "(Z)V") MID(TV_setImeOptions, TextView, "setImeOptions", "(I)V")
    MID(TV_setInputType, TextView, "setInputType", "(I)V") MID(TV_setHint, TextView, "setHint", "(Ljava/lang/CharSequence;)V")
    MID(TV_setOnEditorActionListener, TextView, "setOnEditorActionListener", "(Landroid/widget/TextView$OnEditorActionListener;)V")
    MID(TV_addTextChangedListener, TextView, "addTextChangedListener", "(Landroid/text/TextWatcher;)V")
    MID(TV_setTextSize, TextView, "setTextSize", "(F)V") MID(TV_setTextColor, TextView, "setTextColor", "(I)V")
    MID(TV_setHintTextColor, TextView, "setHintTextColor", "(I)V") MID(TV_setGravity, TextView, "setGravity", "(I)V")
    MID(TV_selectAll, EditText, "selectAll", "()V")
    MID(GD_init, GradientDrawable, "<init>", "()V") MID(GD_setColor, GradientDrawable, "setColor", "(I)V")
    MID(GD_setCornerRadius, GradientDrawable, "setCornerRadius", "(F)V") MID(GD_setStroke, GradientDrawable, "setStroke", "(II)V")
    MID(ADB_init, AlertDialogBuilder, "<init>", "(Landroid/content/Context;)V")
    MID(ADB_setTitle, AlertDialogBuilder, "setTitle", "(Ljava/lang/CharSequence;)Landroid/app/AlertDialog$Builder;")
    MID(ADB_setView, AlertDialogBuilder, "setView", "(Landroid/view/View;)Landroid/app/AlertDialog$Builder;")
    MID(ADB_setPositive, AlertDialogBuilder, "setPositiveButton", "(Ljava/lang/CharSequence;Landroid/content/DialogInterface$OnClickListener;)Landroid/app/AlertDialog$Builder;")
    MID(ADB_setNegative, AlertDialogBuilder, "setNegativeButton", "(Ljava/lang/CharSequence;Landroid/content/DialogInterface$OnClickListener;)Landroid/app/AlertDialog$Builder;")
    MID(ADB_show, AlertDialogBuilder, "show", "()Landroid/app/AlertDialog;")
    MID(Dialog_getWindow, Dialog, "getWindow", "()Landroid/view/Window;") MID(Window_setSoftInputMode, Window, "setSoftInputMode", "(I)V")
    MID(Window_setStatusBarColor, Window, "setStatusBarColor", "(I)V") MID(Window_setNavigationBarColor, Window, "setNavigationBarColor", "(I)V")
    MID(Window_getDecorView, Window, "getDecorView", "()Landroid/view/View;")
    MID(Window_addFlags, Window, "addFlags", "(I)V") MID(Window_clearFlags, Window, "clearFlags", "(I)V")
    MID(Handler_postDelayed, Handler, "postDelayed", "(Ljava/lang/Runnable;J)Z")
    MID(Intent_initUri, Intent, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V") MID(Intent_initAction, Intent, "<init>", "(Ljava/lang/String;)V")
    MID(Intent_setType, Intent, "setType", "(Ljava/lang/String;)Landroid/content/Intent;")
    MID(Intent_putExtra, Intent, "putExtra", "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;")
    SMID(Intent_createChooser, Intent, "createChooser", "(Landroid/content/Intent;Ljava/lang/CharSequence;)Landroid/content/Intent;")
    SMID(Uri_parse, Uri, "parse", "(Ljava/lang/String;)Landroid/net/Uri;")
    MID(Activity_startActivity, Activity, "startActivity", "(Landroid/content/Intent;)V")
    MID(Activity_setContentView, Activity, "setContentView", "(Landroid/view/View;)V")
    MID(Activity_getIntent, Activity, "getIntent", "()Landroid/content/Intent;") MID(Intent_getDataString, Intent, "getDataString", "()Ljava/lang/String;")
    MID(Activity_onCreate, Activity, "onCreate", "(Landroid/os/Bundle;)V") MID(Activity_onBackPressed, Activity, "onBackPressed", "()V")
    MID(Activity_onDestroy, Activity, "onDestroy", "()V") M.Activity_onPause = env->GetMethodID(C.Activity, "onPause", "()V"); if (!M.Activity_onPause) { ClearExc(env); return false; }
    MID(Activity_onConfigurationChanged, Activity, "onConfigurationChanged", "(Landroid/content/res/Configuration;)V")
    MID(Activity_getResources, Activity, "getResources", "()Landroid/content/res/Resources;")
    MID(Activity_getWindow, Activity, "getWindow", "()Landroid/view/Window;")
    MID(Activity_requestWindowFeature, Activity, "requestWindowFeature", "(I)Z")
    MID(Res_getDisplayMetrics, Resources, "getDisplayMetrics", "()Landroid/util/DisplayMetrics;")
    MID(Res_getConfiguration, Resources, "getConfiguration", "()Landroid/content/res/Configuration;")
    FID(DM_density, DisplayMetrics, "density", "F") FID(Cfg_uiMode, Configuration, "uiMode", "I")
    MID(Activity_getSystemService, Activity, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;")
    MID(IMM_hide, InputMethodManager, "hideSoftInputFromWindow", "(Landroid/os/IBinder;I)Z")
    MID(IMM_show, InputMethodManager, "showSoftInput", "(Landroid/view/View;I)Z")
    MID(Cb_init, Cb, "<init>", "()V") FID(Cb_id, Cb, "id", "I") MID(PV_init, PageView, "<init>", "(Landroid/content/Context;)V")
    MID(Obj_toString, Object, "toString", "()Ljava/lang/String;")
    MID(CM_init, CookieManager, "<init>", "(Ljava/net/CookieStore;Ljava/net/CookiePolicy;)V")
    SMID(CH_setDefault, CookieHandler, "setDefault", "(Ljava/net/CookieHandler;)V")
    SMID(Toast_makeText, Toast, "makeText", "(Landroid/content/Context;Ljava/lang/CharSequence;I)Landroid/widget/Toast;")
    MID(Toast_show, Toast, "show", "()V")
    SMID(SC_uptimeMillis, SystemClock, "uptimeMillis", "()J")
    SMID(Clip_newPlainText, ClipData, "newPlainText", "(Ljava/lang/CharSequence;Ljava/lang/CharSequence;)Landroid/content/ClipData;")
    MID(CBM_setPrimaryClip, ClipboardManager, "setPrimaryClip", "(Landroid/content/ClipData;)V")

    M.Argb8888 = SObj(C.BitmapConfig, "ARGB_8888", "Landroid/graphics/Bitmap$Config;");
    M.StyleFill = SObj(C.PaintStyle, "FILL", "Landroid/graphics/Paint$Style;");
    M.StyleStroke = SObj(C.PaintStyle, "STROKE", "Landroid/graphics/Paint$Style;");
    M.CapRound = SObj(C.PaintCap, "ROUND", "Landroid/graphics/Paint$Cap;");
    M.JoinRound = SObj(C.PaintJoin, "ROUND", "Landroid/graphics/Paint$Join;");
    M.DirCW = SObj(C.PathDirection, "CW", "Landroid/graphics/Path$Direction;");
    M.TileClamp = SObj(C.TileMode, "CLAMP", "Landroid/graphics/Shader$TileMode;");
    M.BlurNormal = SObj(C.BlurStyle, "NORMAL", "Landroid/graphics/BlurMaskFilter$Blur;");
    M.ModeSrcIn = SObj(C.PorterDuffMode, "SRC_IN", "Landroid/graphics/PorterDuff$Mode;");
    M.TfSans = SObj(C.Typeface, "SANS_SERIF", "Landroid/graphics/Typeface;");
    M.TfSerif = SObj(C.Typeface, "SERIF", "Landroid/graphics/Typeface;");
    M.TfMono = SObj(C.Typeface, "MONOSPACE", "Landroid/graphics/Typeface;");
    M.PolicyOriginal = SObj(C.CookiePolicy, "ACCEPT_ORIGINAL_SERVER", "Ljava/net/CookiePolicy;");
    return M.Argb8888 && M.StyleFill && M.StyleStroke && M.CapRound && M.JoinRound && M.DirCW && M.TileClamp && M.TfSans;
#undef CLS
#undef MID
#undef SMID
#undef FID
}

} // namespace

// ---------------- Platform API ----------------
namespace mer {
namespace android {

JNIEnv* Env() {
    JNIEnv* env = nullptr;
    if (!g_vm) return nullptr;
    if (g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_OK) return env;
    if (g_vm->AttachCurrentThread(reinterpret_cast<void**>(&env), nullptr) != JNI_OK) return nullptr;
    pthread_setspecific(g_detachKey, reinterpret_cast<void*>(1));
    return env;
}

jstring JStr(JNIEnv* env, const std::wstring& s) {
    std::vector<jchar> u;
    u.reserve(s.size());
    for (wchar_t c : s) {
        uint32_t cp = uint32_t(c);
        if (cp > 0xFFFF) { cp -= 0x10000; u.push_back(jchar(0xD800 + (cp >> 10))); u.push_back(jchar(0xDC00 + (cp & 0x3FF))); }
        else u.push_back(jchar(cp));
    }
    return env->NewString(u.data(), jsize(u.size()));
}

std::wstring WStr(JNIEnv* env, jstring js) {
    if (!js) return L"";
    const jchar* p = env->GetStringChars(js, nullptr);
    jsize n = env->GetStringLength(js);
    std::wstring w;
    w.reserve(size_t(n));
    for (jsize i = 0; i < n; i++) {
        uint32_t c = p[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && p[i + 1] >= 0xDC00 && p[i + 1] < 0xE000) {
            c = 0x10000 + ((c - 0xD800) << 10) + (uint32_t(p[i + 1]) - 0xDC00);
            i++;
        }
        w += wchar_t(c);
    }
    env->ReleaseStringChars(js, p);
    return w;
}

int HttpRequest(const std::wstring& url, const std::wstring& method, const std::wstring& headers, const std::string& body,
                size_t maxBytes, std::string& out, std::wstring& finalUrl, std::wstring& contentType, bool& truncated,
                const std::function<void(uint64_t, uint64_t)>* progress) {
    out.clear();
    truncated = false;
    JNIEnv* env = Env();
    if (!env) return 0;
    Frame fr(env, 64);
    jobject u = env->NewObject(C.URL, M.URL_init, JStr(env, url));
    if (Failed(env) || !u) return 0;
    jobject conn = env->CallObjectMethod(u, M.URL_openConnection);
    if (Failed(env) || !conn || !env->IsInstanceOf(conn, C.HttpURLConnection)) return 0;
    env->CallVoidMethod(conn, M.Conn_setConnectTimeout, jint(15000));
    env->CallVoidMethod(conn, M.Conn_setReadTimeout, jint(30000));
    env->CallVoidMethod(conn, M.Conn_setFollow, jboolean(true));
    env->CallVoidMethod(conn, M.Conn_setRequestMethod, JStr(env, method.empty() ? L"GET" : method));
    if (Failed(env)) return 0;
    bool hasUa = false;
    size_t i = 0;
    while (i < headers.size()) {
        size_t e = headers.find(L"\r\n", i);
        if (e == std::wstring::npos) e = headers.size();
        std::wstring line = headers.substr(i, e - i);
        i = e + 2;
        size_t c = line.find(L':');
        if (c == std::wstring::npos) continue;
        std::wstring k = Trim(line.substr(0, c)), v = Trim(line.substr(c + 1));
        if (ToLower(k) == L"user-agent") hasUa = true;
        env->CallVoidMethod(conn, M.Conn_setRequestProperty, JStr(env, k), JStr(env, v));
        Failed(env);
    }
    if (!hasUa)
        env->CallVoidMethod(conn, M.Conn_setRequestProperty, JStr(env, L"User-Agent"),
                            JStr(env, L"Mozilla/5.0 (Linux; Android 14) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/130.0.0.0 Mobile Safari/537.36 merOSShield/0.6"));
    if (!body.empty()) {
        env->CallVoidMethod(conn, M.Conn_setDoOutput, jboolean(true));
        jobject os = env->CallObjectMethod(conn, M.Conn_getOutputStream);
        if (Failed(env) || !os) return 0;
        jbyteArray b = env->NewByteArray(jsize(body.size()));
        env->SetByteArrayRegion(b, 0, jsize(body.size()), reinterpret_cast<const jbyte*>(body.data()));
        env->CallVoidMethod(os, M.OS_write, b);
        env->CallVoidMethod(os, M.OS_close);
        if (Failed(env)) return 0;
    }
    jint code = env->CallIntMethod(conn, M.Conn_getResponseCode);
    if (Failed(env)) { env->CallVoidMethod(conn, M.Conn_disconnect); Failed(env); return 0; }
    jobject fu = env->CallObjectMethod(conn, M.Conn_getURL);
    if (!Failed(env) && fu) finalUrl = WStr(env, static_cast<jstring>(env->CallObjectMethod(fu, M.URL_toString)));
    Failed(env);
    jstring ct = static_cast<jstring>(env->CallObjectMethod(conn, M.Conn_getContentType));
    if (!Failed(env)) contentType = WStr(env, ct);
    jobject is = env->CallObjectMethod(conn, code >= 400 ? M.Conn_getErrorStream : M.Conn_getInputStream);
    if (Failed(env)) is = nullptr;
    uint64_t total = 0;
    if (progress && *progress) { jlong cl = env->CallLongMethod(conn, M.Conn_getContentLengthLong); if (!Failed(env) && cl > 0) total = uint64_t(cl); }
    if (is) {
        jbyteArray buf = env->NewByteArray(65536);
        for (;;) {
            jint n = env->CallIntMethod(is, M.IS_read, buf);
            if (Failed(env) || n < 0) break;
            if (out.size() + size_t(n) > maxBytes) { truncated = true; break; }
            size_t at = out.size();
            out.resize(at + size_t(n));
            env->GetByteArrayRegion(buf, 0, n, reinterpret_cast<jbyte*>(&out[at]));
            if (progress && *progress) (*progress)(out.size(), total);
        }
        env->CallVoidMethod(is, M.IS_close);
        Failed(env);
    }
    env->CallVoidMethod(conn, M.Conn_disconnect);
    Failed(env);
    return code > 0 ? int(code) : 0;
}

} // namespace android
} // namespace mer

// ---------------- Yazi tipleri ----------------
namespace {

struct FontInfo { jobject paint = nullptr; jobject measurePaint = nullptr; float baseline = 0; };
std::mutex g_fontMu;
std::vector<FontInfo> g_fonts;

jobject MakePaint(JNIEnv* env, jobject base, float size, int weight, bool italic) {
    jobject tf = env->CallStaticObjectMethod(C.Typeface, M.Typeface_create, base, jint(std::max(1, std::min(1000, weight))), jboolean(italic));
    if (Failed(env)) tf = base;
    jobject p = env->NewObject(C.Paint, M.Paint_init, jint(1 | 0x80));   // ANTI_ALIAS | SUBPIXEL_TEXT
    env->CallObjectMethod(p, M.Paint_setTypeface, tf);
    env->CallVoidMethod(p, M.Paint_setTextSize, jfloat(size));
    Failed(env);
    jobject g = env->NewGlobalRef(p);
    env->DeleteLocalRef(p);
    return g;
}

jobject FamilyBase(const std::wstring& family) {
    std::wstring f = ToLower(family);
    if (f.find(L"mono") != std::wstring::npos || f.find(L"courier") != std::wstring::npos || f.find(L"consolas") != std::wstring::npos) return M.TfMono;
    if ((f.find(L"serif") != std::wstring::npos && f.find(L"sans") == std::wstring::npos) || f.find(L"times") != std::wstring::npos ||
        f.find(L"georgia") != std::wstring::npos)
        return M.TfSerif;
    return M.TfSans;
}

} // namespace

namespace mer {
namespace android {

void FontCreated(int id, const std::wstring& family, float size, int weight, bool italic, float& baseline, float& height, float& space) {
    JNIEnv* env = Env();
    if (!env) return;
    Frame fr(env, 16);
    FontInfo fi;
    fi.paint = MakePaint(env, FamilyBase(family), size, weight, italic);
    fi.measurePaint = MakePaint(env, FamilyBase(family), size, weight, italic);
    jobject fm = env->CallObjectMethod(fi.measurePaint, M.Paint_getFontMetrics);
    if (!Failed(env) && fm) {
        float asc = env->GetFloatField(fm, M.FM_ascent), desc = env->GetFloatField(fm, M.FM_descent), lead = env->GetFloatField(fm, M.FM_leading);
        baseline = -asc;
        height = desc - asc + lead;
    }
    space = env->CallFloatMethod(fi.measurePaint, M.Paint_measureText, JStr(env, L" "));
    Failed(env);
    fi.baseline = baseline;
    std::lock_guard<std::mutex> g(g_fontMu);
    if (size_t(id) >= g_fonts.size()) g_fonts.resize(size_t(id) + 1);
    g_fonts[size_t(id)] = fi;
}

float MeasureText(int id, const std::wstring& text) {
    JNIEnv* env = Env();
    if (!env) return 0;
    jobject p;
    {
        std::lock_guard<std::mutex> g(g_fontMu);
        if (id < 0 || size_t(id) >= g_fonts.size() || !g_fonts[size_t(id)].measurePaint) return 0;
        p = g_fonts[size_t(id)].measurePaint;
    }
    Frame fr(env, 4);
    // Paint Java tarafinda is parcacigi guvenli degil: olcum kilitle
    static std::mutex measureMu;
    std::lock_guard<std::mutex> g(measureMu);
    float w = env->CallFloatMethod(p, M.Paint_measureText, JStr(env, text));
    if (Failed(env)) return 0;
    return w;
}

} // namespace android
} // namespace mer

// ---------------- Arayuz ----------------
namespace {

// Tema renkleri (sistem acik/koyu temasini izler)
struct Theme {
    uint32_t bar, line, pill, text, muted, icon, accent, chip, sheet, scrim;
};
Theme Light() { return {0xFFFFFFFF, 0xFFE6E8EE, 0xFFEFF1F5, 0xFF171A21, 0xFF6B7280, 0xFF2F3440, 0xFF3550F0, 0xFFE8EDFF, 0xFFFFFFFF, 0x66000000}; }
Theme Dark() { return {0xFF15171C, 0xFF262A33, 0xFF23262D, 0xFFE8EAF0, 0xFF9AA1AD, 0xFFD4D7DE, 0xFF8EA6FF, 0xFF1F2A4D, 0xFF1B1E24, 0x88000000}; }

enum IconId { IcBack, IcFwd, IcReload, IcHome, IcMenu, IcLock, IcInfo, IcShare, IcCopy, IcExternal, IcSearch, IcClose, IcStar, IcBookmarks, IcHistory };

enum Btn { BtnNone = 0, BtnBack = 1, BtnPill = 2, BtnReload = 3, BtnMenu = 4,
           MnFwd = 11, MnReload = 12, MnHome = 13, MnShare = 14, MnCopy = 21, MnExternal = 22, MnAbout = 23,
           MnBookmark = 24, MnBookmarks = 25, MnHistory = 26 };

struct NavEntry { std::wstring url, method, ctype; std::string body; };

struct Ui {
    jobject activity = nullptr, view = nullptr, urlEdit = nullptr, handler = nullptr, runnable = nullptr;
    jobject cookieMgr = nullptr;   // java.net.CookieManager (global ref)
    std::wstring filesDir;         // uygulamaya ozel klasor
    jobject scroller = nullptr, velocity = nullptr, imm = nullptr;
    jobject paint = nullptr, icon = nullptr, tTitle = nullptr, tBody = nullptr, tSmall = nullptr, rectF = nullptr, rect = nullptr, path = nullptr;
    float density = 2.f;
    float viewWpx = 0, viewHpx = 0;
    bool dark = false;
    Theme th = Light();
    long long page = 0;
    std::shared_ptr<const PageLayout> layout;
    std::shared_ptr<const std::vector<std::wstring>> links;
    float scrollY = 0;
    // yukleme gostergesi
    bool loading = false;
    long long loadStart = 0, loadEnd = 0;
    std::vector<NavEntry> history;
    int histIdx = -1;
    std::wstring currentUrl, title;
    // dokunma
    enum TouchMode { TNone, TPage, TBar, TMenu, TScrim } touch = TNone;
    float downX = 0, downY = 0, lastY = 0;
    bool dragging = false;
    int pressed = BtnNone;
    float pull = 0;                // asagi cekip yenileme (px)
    float barShift = 0;            // kaydirirken gizlenen alt cubuk (px, 0 = tam gorunur)
    // menu ve adres duzenleme
    bool menuOpen = false;
    long long menuT0 = 0;
    bool editing = false;
    long long inputPage = 0;
} U;

std::mutex g_uiMu;
std::deque<std::function<void()>> g_uiQ;
std::atomic<bool> g_uiPosted{false};

std::mutex g_bmpMu;
std::unordered_map<std::wstring, jobject> g_bitmaps;   // adres -> Bitmap (global ref)

// Video: oynatici is parcacigi son kareyi birakir, arayuz is parcacigi Bitmap'e kopyalar
struct VidTex { jobject bmp = nullptr; int w = 0, h = 0; };
struct VidPending { long long page = 0; int w = 0, h = 0; std::shared_ptr<std::vector<uint8_t>> px; };
std::unordered_map<std::wstring, VidTex> g_vtex;          // yalnizca arayuz is parcacigi
std::mutex g_vidMu;
std::unordered_map<std::wstring, VidPending> g_vidPending;
std::atomic<bool> g_vidPosted{false};

// Video oynarken ekran kararmasin (FLAG_KEEP_SCREEN_ON); 10 sn kare gelmezse birakilir
bool g_keepOn = false;
long long g_lastVideoFrame = 0;
jobject g_keepCheck = nullptr;
void KeepScreen(JNIEnv* env, bool on);

void ClearVideo(JNIEnv* env) {
    KeepScreen(env, false);
    for (auto& kv : g_vtex) if (kv.second.bmp) env->DeleteGlobalRef(kv.second.bmp);
    g_vtex.clear();
}

long long Now(JNIEnv* env) { return env->CallStaticLongMethod(C.SystemClock, M.SC_uptimeMillis); }

float Dp(float v) { return v * U.density; }
float BarH() { return Dp(64); }
float BarTop() { return U.viewHpx - BarH() + U.barShift; }

float MaxScroll() {
    if (!U.layout) return 0;
    return std::max(0.f, U.layout->height - (U.viewHpx - BarH()) / U.density);
}

void Invalidate(JNIEnv* env) { if (U.view) { env->CallVoidMethod(U.view, M.View_invalidate); Failed(env); } }
void Animate(JNIEnv* env) { if (U.view) { env->CallVoidMethod(U.view, M.View_postInvalidateOnAnimation); Failed(env); } }

jobject NewCb(JNIEnv* env, int id) {
    jobject o = env->NewObject(C.Cb, M.Cb_init);
    env->SetIntField(o, M.Cb_id, jint(id));
    jobject g = env->NewGlobalRef(o);
    env->DeleteLocalRef(o);
    return g;
}

void Toast(JNIEnv* env, const std::wstring& msg) {
    Frame fr(env, 8);
    jobject t = env->CallStaticObjectMethod(C.Toast, M.Toast_makeText, U.activity, android::JStr(env, msg), jint(0));
    if (!Failed(env) && t) { env->CallVoidMethod(t, M.Toast_show); Failed(env); }
}

void HideKeyboard(JNIEnv* env) {
    if (!U.imm || !U.view) return;
    jobject tok = env->CallObjectMethod(U.view, M.View_getWindowToken);
    env->CallBooleanMethod(U.imm, M.IMM_hide, tok, jint(0));
    Failed(env);
}

std::wstring HostOf(const std::wstring& url) {
    Url u = ParseUrl(url);
    if (!u.ok || u.host.empty()) return url;
    std::wstring h = u.host;
    if (StartsWith(h, L"www.")) h = h.substr(4);
    return h;
}

bool IsHome() { return U.currentUrl.empty() || StartsWith(ToLower(U.currentUrl), L"about:"); }

std::wstring NormalizeInput(const std::wstring& in) {
    std::wstring t = Trim(in);
    if (t.empty()) return L"";
    std::wstring lower = ToLower(t);
    if (StartsWith(lower, L"about:")) return lower;
    if (lower.find(L"://") != std::wstring::npos) return t;
    bool host = t.find(L' ') == std::wstring::npos && (t.find(L'.') != std::wstring::npos || StartsWith(lower, L"localhost"));
    if (!host) return L"https://html.duckduckgo.com/html/?q=" + UrlEncodeComponent(t);
    return L"https://" + t;
}

// --- sistem cubuklari: durum cubugu sayfanin rengini, gezinme cubugu alt cubugun rengini alir
void UpdateSystemBars(JNIEnv* env) {
    if (!U.activity) return;
    Frame fr(env, 8);
    jobject w = env->CallObjectMethod(U.activity, M.Activity_getWindow);
    if (Failed(env) || !w) return;
    uint32_t top = U.layout ? U.layout->background : (IsHome() ? (U.dark ? 0xFF0D0F14 : 0xFFF5F6FA) : 0xFFFFFFFF);
    if (!(top >> 24)) top = 0xFFFFFFFF;
    top |= 0xFF000000;
    float lum = (0.299f * float((top >> 16) & 255) + 0.587f * float((top >> 8) & 255) + 0.114f * float(top & 255)) / 255.f;
    env->CallVoidMethod(w, M.Window_setStatusBarColor, jint(top));
    env->CallVoidMethod(w, M.Window_setNavigationBarColor, jint(U.th.bar));
    jobject decor = env->CallObjectMethod(w, M.Window_getDecorView);
    int flags = 0;
    if (lum > 0.6f) flags |= 0x2000;     // SYSTEM_UI_FLAG_LIGHT_STATUS_BAR
    if (!U.dark) flags |= 0x10;          // SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR
    if (decor) env->CallVoidMethod(decor, M.View_setSystemUiVisibility, jint(flags));
    Failed(env);
}

void StyleEdit(JNIEnv* env) {
    if (!U.urlEdit) return;
    jobject gd = env->NewObject(C.GradientDrawable, M.GD_init);
    env->CallVoidMethod(gd, M.GD_setColor, jint(U.th.pill));
    env->CallVoidMethod(gd, M.GD_setCornerRadius, jfloat(Dp(24)));
    env->CallVoidMethod(gd, M.GD_setStroke, jint(Dp(2)), jint(U.th.accent));
    env->CallVoidMethod(U.urlEdit, M.View_setBackground, gd);
    env->CallVoidMethod(U.urlEdit, M.TV_setTextColor, jint(U.th.text));
    env->CallVoidMethod(U.urlEdit, M.TV_setHintTextColor, jint(U.th.muted));
    env->DeleteLocalRef(gd);
    Failed(env);
}

void ApplyTheme(JNIEnv* env, bool dark) {
    U.dark = dark;
    U.th = dark ? Dark() : Light();
    engine::SetDark(dark);
    StyleEdit(env);
    UpdateSystemBars(env);
    Invalidate(env);
}

bool ReadDark(JNIEnv* env, jobject cfg) {
    if (!cfg) return false;
    int mode = env->GetIntField(cfg, M.Cfg_uiMode);
    return (mode & 0x30) == 0x20;   // UI_MODE_NIGHT_YES
}

void OpenEntry(JNIEnv* env, const NavEntry& e) {
    if (U.page) engine::ClosePage(U.page);
    ClearVideo(env);
    U.layout.reset();
    U.links.reset();
    U.scrollY = 0;
    U.barShift = 0;
    U.pull = 0;
    U.loading = true;
    U.loadStart = Now(env);
    U.currentUrl = e.url;
    U.title.clear();
    if (U.scroller) { env->CallVoidMethod(U.scroller, M.OS_forceFinished, jboolean(true)); Failed(env); }
    float vw = U.viewWpx > 0 ? U.viewWpx / U.density : 400, vh = U.viewHpx > 0 ? U.viewHpx / U.density : 700;
    U.page = engine::OpenPage(e.url, e.method, e.body, e.ctype, vw, vh);
    UpdateSystemBars(env);
    Animate(env);
}

void StartEdit(JNIEnv* env);

void Navigate(JNIEnv* env, const std::wstring& input, const std::wstring& method = L"GET", const std::string& body = "", const std::wstring& ctype = L"") {
    std::wstring lower = ToLower(Trim(input));
    if (StartsWith(lower, L"meros:")) {   // ic komutlar (ana sayfadaki arama kutusu)
        if (lower == L"meros:ara") StartEdit(env);
        return;
    }
    std::wstring url = NormalizeInput(input);
    if (url.empty()) return;
    Url u = ParseUrl(url);
    if (u.ok && u.scheme != L"http" && u.scheme != L"https" && u.scheme != L"about") {
        android::OpenExternal(url);   // tel:, mailto:, intent: ... sistem uygulamalarina
        return;
    }
    NavEntry e{url, method, ctype, body};
    if (U.histIdx + 1 < int(U.history.size())) U.history.resize(size_t(U.histIdx + 1));
    U.history.push_back(e);
    U.histIdx = int(U.history.size()) - 1;
    OpenEntry(env, e);
}

bool GoTo(JNIEnv* env, int idx) {
    if (idx < 0 || idx >= int(U.history.size())) return false;
    U.histIdx = idx;
    NavEntry e = U.history[size_t(idx)];
    e.method = L"GET";   // gecmiste gezinme: POST yeniden gonderilmez
    e.body.clear();
    OpenEntry(env, e);
    return true;
}
bool GoBack(JNIEnv* env) { return GoTo(env, U.histIdx - 1); }
bool GoForward(JNIEnv* env) { return GoTo(env, U.histIdx + 1); }
void Reload(JNIEnv* env) { if (U.histIdx >= 0) OpenEntry(env, U.history[size_t(U.histIdx)]); }

// ---------------- Adres duzenleme ----------------
void StartEdit(JNIEnv* env) {
    if (!U.urlEdit || U.editing) return;
    U.editing = true;
    U.menuOpen = false;
    env->CallVoidMethod(U.urlEdit, M.TV_setText, android::JStr(env, IsHome() ? L"" : U.currentUrl));
    env->CallVoidMethod(U.urlEdit, M.View_setVisibility, jint(0));
    env->CallBooleanMethod(U.urlEdit, M.View_requestFocus);
    env->CallVoidMethod(U.urlEdit, M.TV_selectAll);
    env->CallBooleanMethod(U.imm, M.IMM_show, U.urlEdit, jint(1));   // SHOW_IMPLICIT
    Failed(env);
    // klavye bazen gorunum yerlestirildikten sonra acilir: bir kez daha dene
    android::RunOnUi([]() {
        JNIEnv* e = android::Env();
        if (U.editing) { e->CallBooleanMethod(U.imm, M.IMM_show, U.urlEdit, jint(1)); Failed(e); }
    });
    Invalidate(env);
}

void EndEdit(JNIEnv* env) {
    if (!U.editing) return;
    U.editing = false;
    HideKeyboard(env);
    env->CallVoidMethod(U.urlEdit, M.View_setVisibility, jint(8));
    env->CallBooleanMethod(U.view, M.View_requestFocus);
    Failed(env);
    Invalidate(env);
}

// ---------------- Ikonlar (24 birimlik kutuda cizgi ikonlar) ----------------
// Komutlar: M x y | L x y | Q cx cy x y | O cx cy r (daire) | D cx cy r (dolu daire) | R x0 y0 x1 y1 r | A x0 y0 x1 y1 baslangic tarama | E
enum : int { OpM = 1, OpL, OpQ, OpO, OpD, OpR, OpA, OpE };
const float kIcons[][56] = {
    /*Back*/ {OpM, 20, 12, OpL, 4, 12, OpM, 10.5f, 5.5f, OpL, 4, 12, OpL, 10.5f, 18.5f, OpE},
    /*Fwd*/ {OpM, 4, 12, OpL, 20, 12, OpM, 13.5f, 5.5f, OpL, 20, 12, OpL, 13.5f, 18.5f, OpE},
    /*Reload*/ {OpA, 5, 5, 19, 19, 40, 290, OpM, 19.2f, 4.6f, OpL, 18.6f, 9.0f, OpL, 14.2f, 8.4f, OpE},
    /*Home*/ {OpM, 3.5f, 11, OpL, 12, 3.8f, OpL, 20.5f, 11, OpM, 6, 9.5f, OpL, 6, 20, OpL, 18, 20, OpL, 18, 9.5f, OpM, 10, 20, OpL, 10, 14.5f, OpL, 14, 14.5f, OpL, 14, 20, OpE},
    /*Menu*/ {OpD, 12, 5, 1.9f, OpD, 12, 12, 1.9f, OpD, 12, 19, 1.9f, OpE},
    /*Lock*/ {OpR, 5.5f, 10.5f, 18.5f, 20.5f, 2.5f, OpM, 8.5f, 10.5f, OpL, 8.5f, 7.5f, OpA, 8.5f, 4, 15.5f, 11, 180, 180, OpL, 15.5f, 10.5f, OpE},
    /*Info*/ {OpO, 12, 12, 9, OpM, 12, 11, OpL, 12, 16.5f, OpD, 12, 7.8f, 1.2f, OpE},
    /*Share*/ {OpO, 18, 5.5f, 2.6f, OpO, 6, 12, 2.6f, OpO, 18, 18.5f, 2.6f, OpM, 8.4f, 10.7f, OpL, 15.6f, 6.8f, OpM, 8.4f, 13.3f, OpL, 15.6f, 17.2f, OpE},
    /*Copy*/ {OpR, 8.5f, 8.5f, 19.5f, 19.5f, 2.5f, OpM, 15.5f, 5.5f, OpQ, 15.5f, 4.5f, 14.5f, 4.5f, OpL, 6.5f, 4.5f, OpQ, 4.5f, 4.5f, 4.5f, 6.5f, OpL, 4.5f, 14.5f, OpQ, 4.5f, 15.5f, 5.5f, 15.5f, OpE},
    /*External*/ {OpM, 14, 4, OpL, 20, 4, OpL, 20, 10, OpM, 20, 4, OpL, 11, 13, OpM, 18, 14, OpL, 18, 18.5f, OpQ, 18, 20, 16.5f, 20, OpL, 5.5f, 20, OpQ, 4, 20, 4, 18.5f, OpL, 4, 7.5f, OpQ, 4, 6, 5.5f, 6, OpL, 10, 6, OpE},
    /*Search*/ {OpO, 10.5f, 10.5f, 6.5f, OpM, 15.3f, 15.3f, OpL, 20, 20, OpE},
    /*Close*/ {OpM, 6, 6, OpL, 18, 18, OpM, 18, 6, OpL, 6, 18, OpE},
    /*Star*/ {OpM, 12.0f, 3.5f, OpL, 14.35f, 9.56f, OpL, 20.84f, 9.93f, OpL, 15.8f, 14.04f, OpL, 17.47f, 20.32f, OpL, 12.0f, 16.8f, OpL, 6.53f, 20.32f,
              OpL, 8.2f, 14.04f, OpL, 3.16f, 9.93f, OpL, 9.65f, 9.56f, OpL, 12.0f, 3.5f, OpE},
    /*Bookmarks*/ {OpM, 6.5f, 4, OpL, 17.5f, 4, OpL, 17.5f, 20.5f, OpL, 12, 16.2f, OpL, 6.5f, 20.5f, OpL, 6.5f, 4, OpE},
    /*History*/ {OpO, 12, 12, 8.5f, OpM, 12, 7, OpL, 12, 12, OpL, 15.5f, 14.2f, OpE},
};

void Icon(JNIEnv* env, jobject canvas, int id, float cx, float cy, float size, uint32_t color, float stroke = 2.0f) {
    const float* p = kIcons[id];
    float s = size / 24.f;
    auto X = [&](float x) { return cx + (x - 12) * s; };
    auto Y = [&](float y) { return cy + (y - 12) * s; };
    jobject ip = U.icon;
    env->CallVoidMethod(ip, M.Paint_setColor, jint(color));
    env->CallVoidMethod(ip, M.Paint_setStrokeWidth, jfloat(stroke * s));
    env->CallVoidMethod(U.path, M.Path_reset);
    bool any = false;
    for (int i = 0; i < 56 && int(p[i]) != OpE;) {
        switch (int(p[i])) {
        case OpM: env->CallVoidMethod(U.path, M.Path_moveTo, X(p[i + 1]), Y(p[i + 2])); i += 3; any = true; break;
        case OpL: env->CallVoidMethod(U.path, M.Path_lineTo, X(p[i + 1]), Y(p[i + 2])); i += 3; break;
        case OpQ: env->CallVoidMethod(U.path, M.Path_quadTo, X(p[i + 1]), Y(p[i + 2]), X(p[i + 3]), Y(p[i + 4])); i += 5; break;
        case OpO: env->CallVoidMethod(U.path, M.Path_addCircle, X(p[i + 1]), Y(p[i + 2]), p[i + 3] * s, M.DirCW); i += 4; any = true; break;
        case OpR:
            env->CallVoidMethod(U.path, M.Path_addRoundRect, X(p[i + 1]), Y(p[i + 2]), X(p[i + 3]), Y(p[i + 4]), p[i + 5] * s, p[i + 5] * s, M.DirCW);
            i += 6; any = true; break;
        case OpA:
            env->CallVoidMethod(U.rectF, M.RectF_set, X(p[i + 1]), Y(p[i + 2]), X(p[i + 3]), Y(p[i + 4]));
            env->CallVoidMethod(U.path, M.Path_arcTo, U.rectF, p[i + 5], p[i + 6], jboolean(!any));
            i += 7; any = true; break;
        case OpD:
            env->CallVoidMethod(U.paint, M.Paint_setColor, jint(color));
            env->CallVoidMethod(canvas, M.Canvas_drawCircle, X(p[i + 1]), Y(p[i + 2]), p[i + 3] * s, U.paint);
            i += 4; break;
        default: i = 56; break;
        }
    }
    if (any) env->CallVoidMethod(canvas, M.Canvas_drawPath, U.path, ip);
}

uint32_t WithAlpha(uint32_t c, float a) { return (uint32_t(std::max(0.f, std::min(1.f, a)) * float(c >> 24)) << 24) | (c & 0xFFFFFF); }

void Text(JNIEnv* env, jobject canvas, jobject paint, const std::wstring& s, float x, float y, uint32_t color) {
    env->CallVoidMethod(paint, M.Paint_setColor, jint(color));
    jstring js = android::JStr(env, s);
    env->CallVoidMethod(canvas, M.Canvas_drawText, js, x, y, paint);
    env->DeleteLocalRef(js);
}

float Measure(JNIEnv* env, jobject paint, const std::wstring& s) {
    jstring js = android::JStr(env, s);
    float w = env->CallFloatMethod(paint, M.Paint_measureText, js);
    env->DeleteLocalRef(js);
    return w;
}

std::wstring Ellipsize(JNIEnv* env, jobject paint, const std::wstring& s, float maxW) {
    if (Measure(env, paint, s) <= maxW) return s;
    size_t lo = 0, hi = s.size();
    while (lo < hi) {
        size_t mid = (lo + hi + 1) / 2;
        if (Measure(env, paint, s.substr(0, mid) + L"…") <= maxW) lo = mid; else hi = mid - 1;
    }
    return s.substr(0, lo) + L"…";
}

void Fill(JNIEnv* env, jobject canvas, float x0, float y0, float x1, float y1, float r, uint32_t color) {
    env->CallVoidMethod(U.paint, M.Paint_setColor, jint(color));
    if (r > 0) env->CallVoidMethod(canvas, M.Canvas_drawRoundRect, x0, y0, x1, y1, r, r, U.paint);
    else env->CallVoidMethod(canvas, M.Canvas_drawRect, x0, y0, x1, y1, U.paint);
}

float Ease(float t) { t = std::max(0.f, std::min(1.f, t)); return 1 - (1 - t) * (1 - t) * (1 - t); }

// ---------------- Alt cubuk ve menu geometrisi ----------------
struct BarGeo { float top, backX, menuX, pillL, pillR, pillT, pillB, cy; };
BarGeo Bar() {
    BarGeo g;
    g.top = BarTop();
    g.cy = g.top + Dp(32);
    g.backX = Dp(30);
    g.menuX = U.viewWpx - Dp(30);
    g.pillL = Dp(58);
    g.pillR = U.viewWpx - Dp(58);
    g.pillT = g.cy - Dp(22);
    g.pillB = g.cy + Dp(22);
    return g;
}

int BarHit(float x, float y) {
    BarGeo g = Bar();
    if (y < g.top) return BtnNone;
    if (x < g.pillL - Dp(2)) return BtnBack;
    if (x > g.pillR + Dp(2)) return BtnMenu;
    if (x > g.pillR - Dp(44)) return BtnReload;
    return BtnPill;
}

const float kMenuMs = 220.f;
float MenuT(JNIEnv* env) {
    float t = float(Now(env) - U.menuT0) / kMenuMs;
    t = std::max(0.f, std::min(1.f, t));
    return U.menuOpen ? Ease(t) : 1 - Ease(t);
}
const int kMenuRows = 6;
float SheetH() { return Dp(180 + kMenuRows * 52 + 24); }
float SheetTop(float t) { return U.viewHpx - SheetH() * t; }

int MenuHit(float x, float y) {
    float top = SheetTop(1);
    if (y < top) return -1;   // disari: kapat
    float ry = y - top;
    if (ry >= Dp(88) && ry < Dp(170)) {
        int col = int(x / (U.viewWpx / 4));
        static const int q[4] = {MnFwd, MnReload, MnHome, MnShare};
        return q[std::max(0, std::min(3, col))];
    }
    if (ry >= Dp(180)) {
        int row = int((ry - Dp(180)) / Dp(52));
        static const int r[kMenuRows] = {MnBookmark, MnBookmarks, MnHistory, MnCopy, MnExternal, MnAbout};
        if (row >= 0 && row < kMenuRows) return r[row];
    }
    return BtnNone;
}

void SetMenu(JNIEnv* env, bool open) {
    if (U.menuOpen == open) return;
    float elapsed = std::max(0.f, std::min(1.f, float(Now(env) - U.menuT0) / kMenuMs));
    U.menuOpen = open;
    // animasyon ortasinda tersine donus: kalan yoldan devam
    U.menuT0 = Now(env) - (long long)((1 - elapsed) * kMenuMs);
    Animate(env);
}

// ---------------- Sayfa cizimi ----------------
void DrawPage(JNIEnv* env, jobject canvas) {
    const PageLayout& L = *U.layout;
    float d = U.density;
    float top = U.scrollY, bottom = U.scrollY + U.viewHpx / d;
    env->CallIntMethod(canvas, M.Canvas_save);
    env->CallVoidMethod(canvas, M.Canvas_scale, d, d);
    env->CallVoidMethod(canvas, M.Canvas_translate, 0.f, -U.scrollY);
    jobject paint = U.paint;
    env->CallObjectMethod(paint, M.Paint_setShader, nullptr);
    env->CallObjectMethod(paint, M.Paint_setMaskFilter, nullptr);
    env->CallVoidMethod(paint, M.Paint_setStyle, M.StyleFill);
    int clipDepth = 0;
    int localCount = 0;
    for (const DisplayItem& it : L.items) {
        if (++localCount > 200) { env->PopLocalFrame(nullptr); env->PushLocalFrame(256); localCount = 0; }
        if (it.kind == DisplayItem::ClipPush) {
            env->CallIntMethod(canvas, M.Canvas_save);
            env->CallBooleanMethod(canvas, M.Canvas_clipRect, it.x, it.y, it.x + it.w, it.y + it.h);
            clipDepth++;
            continue;
        }
        if (it.kind == DisplayItem::ClipPop) {
            if (clipDepth > 0) { env->CallVoidMethod(canvas, M.Canvas_restore); clipDepth--; }
            continue;
        }
        float ext = it.kind == DisplayItem::Shadow ? 2 * it.blur : 0;
        if (it.y - ext > bottom || it.y + it.h + ext < top) continue;
        switch (it.kind) {
        case DisplayItem::Fill:
        case DisplayItem::HLine:
            if (!(it.color >> 24)) break;
            env->CallVoidMethod(paint, M.Paint_setColor, jint(it.color));
            if (it.radius > 0.4f) env->CallVoidMethod(canvas, M.Canvas_drawRoundRect, it.x, it.y, it.x + it.w, it.y + it.h, it.radius, it.radius, paint);
            else env->CallVoidMethod(canvas, M.Canvas_drawRect, it.x, it.y, it.x + it.w, it.y + it.h, paint);
            break;
        case DisplayItem::Stroke: {
            env->CallVoidMethod(paint, M.Paint_setColor, jint(it.color));
            env->CallVoidMethod(paint, M.Paint_setStyle, M.StyleStroke);
            float sw = it.role == DisplayItem::None ? it.sw : 1.f;
            env->CallVoidMethod(paint, M.Paint_setStrokeWidth, sw);
            float h2 = sw / 2;
            if (it.radius > 0.4f) env->CallVoidMethod(canvas, M.Canvas_drawRoundRect, it.x + h2, it.y + h2, it.x + it.w - h2, it.y + it.h - h2, it.radius, it.radius, paint);
            else env->CallVoidMethod(canvas, M.Canvas_drawRect, it.x + h2, it.y + h2, it.x + it.w - h2, it.y + it.h - h2, paint);
            env->CallVoidMethod(paint, M.Paint_setStyle, M.StyleFill);
            break;
        }
        case DisplayItem::Text: {
            jobject fp = nullptr;
            float base = 0;
            {
                std::lock_guard<std::mutex> g(g_fontMu);
                if (it.font >= 0 && size_t(it.font) < g_fonts.size()) { fp = g_fonts[size_t(it.font)].paint; base = g_fonts[size_t(it.font)].baseline; }
            }
            if (!fp || it.text.empty()) break;
            env->CallVoidMethod(fp, M.Paint_setColor, jint(it.color));
            bool clip = it.role == DisplayItem::TextInput;
            if (clip) { env->CallIntMethod(canvas, M.Canvas_save); env->CallBooleanMethod(canvas, M.Canvas_clipRect, it.x, it.y - 2, it.x + it.w, it.y + it.h + 2); }
            jstring s = android::JStr(env, it.text);
            env->CallVoidMethod(canvas, M.Canvas_drawText, s, it.x, it.y + base, fp);
            env->DeleteLocalRef(s);
            if (clip) env->CallVoidMethod(canvas, M.Canvas_restore);
            break;
        }
        case DisplayItem::Image:
        case DisplayItem::BgImage: {
            if (IsVideoKey(it.text)) {
                env->CallVoidMethod(paint, M.Paint_setColor, jint(0xFF000000));
                env->CallVoidMethod(canvas, M.Canvas_drawRect, it.x, it.y, it.x + it.w, it.y + it.h, paint);
                auto vt = g_vtex.find(it.text);
                if (vt != g_vtex.end() && vt->second.bmp && vt->second.w > 0 && it.w > 0 && it.h > 0) {
                    // object-fit: contain (kenarlar siyah)
                    float sc = std::min(it.w / float(vt->second.w), it.h / float(vt->second.h));
                    float dw = float(vt->second.w) * sc, dh = float(vt->second.h) * sc;
                    float dx = it.x + (it.w - dw) / 2, dy = it.y + (it.h - dh) / 2;
                    env->CallVoidMethod(U.rect, M.Rect_set, 0, 0, vt->second.w, vt->second.h);
                    env->CallVoidMethod(U.rectF, M.RectF_set, dx, dy, dx + dw, dy + dh);
                    env->CallVoidMethod(canvas, M.Canvas_drawBitmap, vt->second.bmp, U.rect, U.rectF, U.paint);
                }
                break;
            }
            jobject bmp = nullptr;
            {
                std::lock_guard<std::mutex> g(g_bmpMu);
                auto f = g_bitmaps.find(it.text);
                if (f != g_bitmaps.end()) bmp = f->second;
            }
            if (!bmp) break;
            jobject ip = nullptr;
            if (it.tint) {
                jobject cf = env->NewObject(C.PorterDuffColorFilter, M.PDCF_init, jint(it.tint), M.ModeSrcIn);
                ip = env->NewObject(C.Paint, M.Paint_init, jint(1 | 2));   // ANTI_ALIAS | FILTER
                env->CallObjectMethod(ip, M.Paint_setColorFilter, cf);
            }
            jint bw = env->CallIntMethod(bmp, M.Bitmap_getWidth), bh = env->CallIntMethod(bmp, M.Bitmap_getHeight);
            env->CallVoidMethod(U.rect, M.Rect_set, 0, 0, bw, bh);
            if (it.kind == DisplayItem::Image) {
                bool rounded = it.radius > 0.4f;
                if (rounded) {
                    env->CallIntMethod(canvas, M.Canvas_save);
                    env->CallVoidMethod(U.path, M.Path_reset);
                    env->CallVoidMethod(U.path, M.Path_addRoundRect, it.x, it.y, it.x + it.w, it.y + it.h, it.radius, it.radius, M.DirCW);
                    env->CallBooleanMethod(canvas, M.Canvas_clipPath, U.path);
                }
                env->CallVoidMethod(U.rectF, M.RectF_set, it.x, it.y, it.x + it.w, it.y + it.h);
                env->CallVoidMethod(canvas, M.Canvas_drawBitmap, bmp, U.rect, U.rectF, ip ? ip : U.paint);
                if (rounded) env->CallVoidMethod(canvas, M.Canvas_restore);
            } else {
                if (it.iw < 0.5f || it.ih < 0.5f) break;
                env->CallIntMethod(canvas, M.Canvas_save);
                env->CallBooleanMethod(canvas, M.Canvas_clipRect, it.x, it.y, it.x + it.w, it.y + it.h);
                bool rx = it.repeat == 0 || it.repeat == 2, ry = it.repeat == 0 || it.repeat == 3;
                float x0 = it.ix, y0 = it.iy;
                if (rx) while (x0 > it.x) x0 -= it.iw;
                if (ry) while (y0 > it.y) y0 -= it.ih;
                int tiles = 0;
                for (float yy = y0; (ry ? yy < it.y + it.h : yy == y0) && tiles < 400; yy += it.ih) {
                    for (float xx = x0; (rx ? xx < it.x + it.w : xx == x0) && tiles < 400; xx += it.iw) {
                        env->CallVoidMethod(U.rectF, M.RectF_set, xx, yy, xx + it.iw, yy + it.ih);
                        env->CallVoidMethod(canvas, M.Canvas_drawBitmap, bmp, U.rect, U.rectF, ip ? ip : U.paint);
                        tiles++;
                        if (!rx) break;
                    }
                    if (!ry) break;
                }
                env->CallVoidMethod(canvas, M.Canvas_restore);
            }
            if (ip) env->DeleteLocalRef(ip);
            break;
        }
        case DisplayItem::Gradient: {
            if (!it.grad || it.grad->stops.size() < 2) break;
            const Gradient& g = *it.grad;
            float cx = it.x + it.w / 2, cy = it.y + it.h / 2;
            float dx = 0, dy = 1, len = it.h;
            if (g.radial) len = std::sqrt(it.w * it.w + it.h * it.h) / 2;
            else {
                if (g.corner) {
                    dx = float(g.cornerX) * it.h; dy = float(g.cornerY) * it.w;
                    float n = std::sqrt(dx * dx + dy * dy);
                    if (n < 1e-4f) { dx = 0; dy = 1; } else { dx /= n; dy /= n; }
                } else { float a = g.angle * 3.14159265f / 180.f; dx = std::sin(a); dy = -std::cos(a); }
                len = std::fabs(it.w * dx) + std::fabs(it.h * dy);
            }
            if (len < 0.01f) break;
            size_t n = g.stops.size();
            std::vector<float> pos(n, -1.f);
            for (size_t i = 0; i < n; i++) {
                if (g.stops[i].unit == 1) pos[i] = g.stops[i].pos;
                else if (g.stops[i].unit == 2) pos[i] = g.stops[i].pos / len;
            }
            if (g.stops[0].unit == 0) pos[0] = 0;
            if (g.stops[n - 1].unit == 0) pos[n - 1] = 1;
            for (size_t i = 1; i + 1 < n; i++) if (pos[i] < 0) pos[i] = pos[i - 1] + (1.f - pos[i - 1]) / float(n - i);
            for (size_t i = 1; i < n; i++) pos[i] = std::max(pos[i], pos[i - 1]);
            std::vector<jint> cols(n);
            std::vector<jfloat> ps(n);
            float alpha = float(it.color >> 24) / 255.f;
            for (size_t i = 0; i < n; i++) {
                uint32_t c = g.stops[i].color;
                cols[i] = jint((uint32_t(float(c >> 24) * alpha) << 24) | (c & 0xFFFFFF));
                ps[i] = std::max(0.f, std::min(1.f, pos[i]));
            }
            jintArray ca = env->NewIntArray(jsize(n));
            env->SetIntArrayRegion(ca, 0, jsize(n), cols.data());
            jfloatArray pa = env->NewFloatArray(jsize(n));
            env->SetFloatArrayRegion(pa, 0, jsize(n), ps.data());
            jobject sh;
            if (g.radial) {
                float r = g.circle ? len : std::max(it.w, it.h) / 2 * 1.41421356f;
                sh = env->NewObject(C.RadialGradient, M.RadialGradient_init, cx, cy, std::max(1.f, r), ca, pa, M.TileClamp);
            } else {
                sh = env->NewObject(C.LinearGradient, M.LinearGradient_init, cx - dx * len / 2, cy - dy * len / 2, cx + dx * len / 2, cy + dy * len / 2, ca, pa, M.TileClamp);
            }
            if (Failed(env) || !sh) break;
            env->CallObjectMethod(paint, M.Paint_setShader, sh);
            env->CallVoidMethod(paint, M.Paint_setColor, jint(0xFF000000));
            if (it.radius > 0.4f) env->CallVoidMethod(canvas, M.Canvas_drawRoundRect, it.x, it.y, it.x + it.w, it.y + it.h, it.radius, it.radius, paint);
            else env->CallVoidMethod(canvas, M.Canvas_drawRect, it.x, it.y, it.x + it.w, it.y + it.h, paint);
            env->CallObjectMethod(paint, M.Paint_setShader, nullptr);
            break;
        }
        case DisplayItem::Shadow: {
            if (!(it.color >> 24)) break;
            bool clipOut = !it.tint;
            if (clipOut) { env->CallIntMethod(canvas, M.Canvas_save); env->CallBooleanMethod(canvas, M.Canvas_clipOutRect, it.ix, it.iy, it.ix + it.iw, it.iy + it.ih); }
            jobject mf = nullptr;
            if (it.blur >= 0.5f) {
                mf = env->NewObject(C.BlurMaskFilter, M.BlurMaskFilter_init, it.blur / 2 * d, M.BlurNormal);
                env->CallObjectMethod(paint, M.Paint_setMaskFilter, mf);
            }
            env->CallVoidMethod(paint, M.Paint_setColor, jint(it.color));
            if (it.radius > 0.4f) env->CallVoidMethod(canvas, M.Canvas_drawRoundRect, it.x, it.y, it.x + it.w, it.y + it.h, it.radius, it.radius, paint);
            else env->CallVoidMethod(canvas, M.Canvas_drawRect, it.x, it.y, it.x + it.w, it.y + it.h, paint);
            if (mf) env->CallObjectMethod(paint, M.Paint_setMaskFilter, nullptr);
            if (clipOut) env->CallVoidMethod(canvas, M.Canvas_restore);
            break;
        }
        default:
            break;
        }
        if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); }
    }
    while (clipDepth-- > 0) env->CallVoidMethod(canvas, M.Canvas_restore);
    env->CallVoidMethod(canvas, M.Canvas_restore);
    // ince kaydirma gostergesi
    float maxS = MaxScroll();
    if (maxS > 0) {
        float vh = BarTop();
        float barH = std::max(Dp(36), vh * vh / (vh + maxS * d));
        float y = (vh - barH) * (U.scrollY / maxS);
        Fill(env, canvas, U.viewWpx - Dp(4.5f), y + Dp(2), U.viewWpx - Dp(1.5f), y + barH - Dp(2), Dp(1.5f), U.dark ? 0x55FFFFFF : 0x44000000);
    }
}

void DrawPull(JNIEnv* env, jobject canvas) {
    if (U.pull <= 0) return;
    float trig = Dp(80);
    float p = std::min(1.f, U.pull / trig);
    float cy = std::min(U.pull, Dp(110)) - Dp(26);
    float cx = U.viewWpx / 2;
    env->CallVoidMethod(U.paint, M.Paint_setShadowLayer, jfloat(Dp(6)), 0.f, jfloat(Dp(2)), jint(0x40000000));
    Fill(env, canvas, cx - Dp(20), cy - Dp(20), cx + Dp(20), cy + Dp(20), Dp(20), U.th.sheet);
    env->CallVoidMethod(U.paint, M.Paint_clearShadowLayer);
    env->CallIntMethod(canvas, M.Canvas_save);
    env->CallVoidMethod(canvas, M.Canvas_rotate, jfloat(p * 270.f), cx, cy);
    Icon(env, canvas, IcReload, cx, cy, Dp(22), WithAlpha(U.th.accent, 0.35f + 0.65f * p), 2.4f);
    env->CallVoidMethod(canvas, M.Canvas_restore);
}

void DrawBar(JNIEnv* env, jobject canvas) {
    const Theme& t = U.th;
    BarGeo g = Bar();
    // golge + arka plan
    env->CallVoidMethod(U.paint, M.Paint_setShadowLayer, jfloat(Dp(10)), 0.f, jfloat(-Dp(1)), jint(U.dark ? 0x60000000 : 0x18000000));
    Fill(env, canvas, 0, g.top, U.viewWpx, U.viewHpx + Dp(40), 0, t.bar);
    env->CallVoidMethod(U.paint, M.Paint_clearShadowLayer);
    // yukleme cizgisi (ust kenar)
    long long now = Now(env);
    float prog = -1;
    float alpha = 1;
    if (U.loading) {
        float s = float(now - U.loadStart) / 1000.f;
        prog = 0.08f + 0.84f * (1 - std::exp(-s / 2.2f));
    } else if (U.loadEnd && now - U.loadEnd < 450) {
        prog = 1;
        alpha = 1 - float(now - U.loadEnd) / 450.f;
    }
    if (prog >= 0) {
        Fill(env, canvas, 0, g.top, U.viewWpx * prog, g.top + Dp(2.5f), 0, WithAlpha(t.accent, alpha));
        Animate(env);
    }
    // basilan dugme vurgusu
    auto pressBg = [&](int btn, float cx) {
        if (U.pressed == btn && U.touch == Ui::TBar) Fill(env, canvas, cx - Dp(22), g.cy - Dp(22), cx + Dp(22), g.cy + Dp(22), Dp(22), t.pill);
    };
    pressBg(BtnBack, g.backX);
    pressBg(BtnMenu, g.menuX);
    bool canBack = U.histIdx > 0;
    Icon(env, canvas, IcBack, g.backX, g.cy, Dp(24), canBack ? t.icon : WithAlpha(t.icon, 0.35f));
    Icon(env, canvas, IcMenu, g.menuX, g.cy, Dp(24), t.icon);
    // adres hapi
    uint32_t pillCol = U.pressed == BtnPill && U.touch == Ui::TBar ? (U.dark ? 0xFF2C3038 : 0xFFE3E6EC) : t.pill;
    Fill(env, canvas, g.pillL, g.pillT, g.pillR, g.pillB, Dp(22), pillCol);
    float textL = g.pillL + Dp(42), textR = g.pillR - Dp(46);
    float base = g.cy + Dp(5.5f);
    if (IsHome()) {
        Icon(env, canvas, IcSearch, g.pillL + Dp(22), g.cy, Dp(19), t.muted);
        Text(env, canvas, U.tBody, Ellipsize(env, U.tBody, L"Ara ya da adres yaz", textR - textL), textL, base, t.muted);
    } else {
        Url u = ParseUrl(U.currentUrl);
        bool secure = u.ok && u.IsSecure();
        Icon(env, canvas, secure ? IcLock : IcInfo, g.pillL + Dp(22), g.cy, Dp(17), secure ? t.muted : 0xFFE0A100, 2.2f);
        std::wstring shown = Ellipsize(env, U.tBody, HostOf(U.currentUrl), textR - textL);
        float tw = Measure(env, U.tBody, shown);
        float x = std::max(textL, (g.pillL + g.pillR) / 2 - tw / 2);   // ortala (yer varsa)
        Text(env, canvas, U.tBody, shown, x, base, t.text);
    }
    if (U.pressed == BtnReload && U.touch == Ui::TBar)
        Fill(env, canvas, g.pillR - Dp(42), g.cy - Dp(18), g.pillR - Dp(6), g.cy + Dp(18), Dp(18), U.dark ? 0xFF33373F : 0xFFDDE1E8);
    Icon(env, canvas, U.loading ? IcClose : IcReload, g.pillR - Dp(24), g.cy, Dp(19), t.icon);
}

void DrawMenu(JNIEnv* env, jobject canvas, float tt) {
    const Theme& t = U.th;
    Fill(env, canvas, 0, 0, U.viewWpx, U.viewHpx, 0, WithAlpha(t.scrim, tt));
    float top = SheetTop(tt);
    env->CallVoidMethod(U.paint, M.Paint_setShadowLayer, jfloat(Dp(16)), 0.f, 0.f, jint(0x30000000));
    Fill(env, canvas, 0, top, U.viewWpx, U.viewHpx + Dp(40), Dp(28), t.sheet);
    env->CallVoidMethod(U.paint, M.Paint_clearShadowLayer);
    Fill(env, canvas, U.viewWpx / 2 - Dp(18), top + Dp(10), U.viewWpx / 2 + Dp(18), top + Dp(14), Dp(2), t.line);
    // baslik: sayfa adi + alan adi
    float pad = Dp(24);
    std::wstring title = IsHome() ? L"merOS Shield" : (U.title.empty() ? HostOf(U.currentUrl) : U.title);
    std::wstring sub = IsHome() ? L"Yeni sekme" : HostOf(U.currentUrl);
    Text(env, canvas, U.tTitle, Ellipsize(env, U.tTitle, title, U.viewWpx - 2 * pad), pad, top + Dp(48), t.text);
    Text(env, canvas, U.tSmall, Ellipsize(env, U.tSmall, sub, U.viewWpx - 2 * pad), pad, top + Dp(70), t.muted);
    Fill(env, canvas, pad, top + Dp(84), U.viewWpx - pad, top + Dp(85), 0, t.line);
    // hizli eylemler
    struct Q { int id, icon; const wchar_t* label; bool on; };
    Q qs[4] = {{MnFwd, IcFwd, L"İleri", U.histIdx + 1 < int(U.history.size())}, {MnReload, IcReload, L"Yenile", true},
               {MnHome, IcHome, L"Ana sayfa", true}, {MnShare, IcShare, L"Paylaş", !IsHome()}};
    float colW = U.viewWpx / 4;
    for (int i = 0; i < 4; i++) {
        float cx = colW * (float(i) + 0.5f), cy = top + Dp(118);
        bool pr = U.pressed == qs[i].id && U.touch == Ui::TMenu;
        Fill(env, canvas, cx - Dp(26), cy - Dp(26), cx + Dp(26), cy + Dp(26), Dp(26), pr ? WithAlpha(t.accent, 0.25f) : t.chip);
        Icon(env, canvas, qs[i].icon, cx, cy, Dp(22), qs[i].on ? t.accent : WithAlpha(t.accent, 0.35f));
        float lw = Measure(env, U.tSmall, qs[i].label);
        Text(env, canvas, U.tSmall, qs[i].label, cx - lw / 2, cy + Dp(46), qs[i].on ? t.text : t.muted);
    }
    // satirlar
    struct R { int id, icon; const wchar_t* label; };
    bool yeni = upd::Get().state == upd::State::Available || upd::Get().state == upd::State::Ready;
    bool yerimi = !IsHome() && engine::IsBookmarked(U.currentUrl);
    R rs[kMenuRows] = {{MnBookmark, IcStar, yerimi ? L"Yer iminden çıkar" : L"Yer imine ekle"},
                       {MnBookmarks, IcBookmarks, L"Yer imleri"},
                       {MnHistory, IcHistory, L"Geçmiş"},
                       {MnCopy, IcCopy, L"Bağlantıyı kopyala"}, {MnExternal, IcExternal, L"Başka uygulamada aç"},
                       {MnAbout, IcInfo, yeni ? L"Hakkında  ●  Güncelleme var" : L"merOS Shield hakkında / güncelleme"}};
    for (int i = 0; i < kMenuRows; i++) {
        float y0 = top + Dp(180) + Dp(52) * float(i), cy = y0 + Dp(26);
        if (U.pressed == rs[i].id && U.touch == Ui::TMenu) Fill(env, canvas, Dp(10), y0 + Dp(2), U.viewWpx - Dp(10), y0 + Dp(50), Dp(14), t.pill);
        bool dim = (rs[i].id == MnBookmark || rs[i].id == MnCopy || rs[i].id == MnExternal) && IsHome();
        Icon(env, canvas, rs[i].icon, pad + Dp(12), cy, Dp(22), (rs[i].id == MnBookmark && yerimi) ? t.accent : dim ? WithAlpha(t.icon, 0.35f) : t.icon);
        Text(env, canvas, U.tBody, rs[i].label, pad + Dp(44), cy + Dp(5.5f), dim ? t.muted : t.text);
    }
}

void Draw(JNIEnv* env, jobject canvas) {
    Frame fr(env, 256);
    uint32_t bg = U.layout ? U.layout->background : (U.dark ? 0xFF0D0F14 : 0xFFFFFFFF);
    if (!(bg >> 24)) bg = 0xFFFFFFFF;
    env->CallVoidMethod(canvas, M.Canvas_drawColor, jint(bg | 0xFF000000));
    if (U.layout) DrawPage(env, canvas);
    DrawPull(env, canvas);
    DrawBar(env, canvas);
    if (U.editing) Fill(env, canvas, 0, 0, U.viewWpx, U.viewHpx, 0, U.th.scrim);
    float mt = MenuT(env);
    if (mt > 0.001f) DrawMenu(env, canvas, mt);
    if (Now(env) - U.menuT0 < (long long)kMenuMs + 20) Animate(env);
    Failed(env);
}

void SetScroll(JNIEnv* env, float y) {
    U.scrollY = std::max(0.f, std::min(y, MaxScroll()));
    if (U.page) engine::Scroll(U.page, U.scrollY);
    Invalidate(env);
}

// Kaydirma yonune gore alt cubugu gizle/goster (px)
void ShiftBar(float dyContentPx) {
    if (U.scrollY <= 0.5f || MaxScroll() < 1 || U.loading) { U.barShift = 0; return; }
    U.barShift = std::max(0.f, std::min(BarH(), U.barShift + dyContentPx));
}

void MenuAction(JNIEnv* env, int id) {
    SetMenu(env, false);
    switch (id) {
    case MnFwd: if (!GoForward(env)) Toast(env, L"İleri gidilecek sayfa yok"); break;
    case MnReload: Reload(env); break;
    case MnHome: Navigate(env, L"about:home"); break;
    case MnShare: {
        if (IsHome()) break;
        Frame fr(env, 8);
        jobject in = env->NewObject(C.Intent, M.Intent_initAction, android::JStr(env, L"android.intent.action.SEND"));
        env->CallObjectMethod(in, M.Intent_setType, android::JStr(env, L"text/plain"));
        env->CallObjectMethod(in, M.Intent_putExtra, android::JStr(env, L"android.intent.extra.TEXT"), android::JStr(env, U.currentUrl));
        jobject ch = env->CallStaticObjectMethod(C.Intent, M.Intent_createChooser, in, android::JStr(env, L"Bağlantıyı paylaş"));
        env->CallVoidMethod(U.activity, M.Activity_startActivity, ch);
        Failed(env);
        break;
    }
    case MnCopy: {
        Frame fr(env, 8);
        jobject cbm = env->CallObjectMethod(U.activity, M.Activity_getSystemService, android::JStr(env, L"clipboard"));
        jobject clip = env->CallStaticObjectMethod(C.ClipData, M.Clip_newPlainText, android::JStr(env, L"URL"), android::JStr(env, U.currentUrl));
        if (cbm && clip) env->CallVoidMethod(cbm, M.CBM_setPrimaryClip, clip);
        if (!Failed(env)) Toast(env, L"Bağlantı kopyalandı");
        break;
    }
    case MnExternal: if (!IsHome()) android::OpenExternal(U.currentUrl); break;
    case MnAbout: Navigate(env, L"about:update"); break;
    case MnBookmark:
        if (IsHome()) break;
        Toast(env, engine::BookmarkToggle(U.currentUrl, U.title) ? L"Yer imlerine eklendi" : L"Yer imlerinden çıkarıldı");
        break;
    case MnBookmarks: Navigate(env, L"about:bookmarks"); break;
    case MnHistory: Navigate(env, L"about:history"); break;
    default: break;
    }
}

// ---------------- Yerel yontemler ----------------
// ---------------- Kalici cerezler: CookieStore <-> filesDir/cerezler.txt ----------------
// Giris yapilan siteler uygulama kapanip acilinca da acik kalsin. Yalnizca bu uygulamanin ozel klasorunde durur.
std::mutex g_cookieMu;
std::map<std::string, long long> g_cookieExpiry;   // anahtar -> mutlak bitis (ms, -1: oturum cerezi)

long long WallNowMs() {
    return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
bool CookiesReady() {
    return U.cookieMgr && M.CM_getCookieStore && M.CS_getURIs && M.CS_get && M.CS_add && M.List_size && M.List_get && M.URI_create && M.HC_init &&
           M.HC_getName && M.HC_getValue && M.HC_getDomain && M.HC_getPath && M.HC_getMaxAge && M.HC_getSecure && M.HC_hasExpired &&
           M.HC_setDomain && M.HC_setPath && M.HC_setMaxAge && M.HC_setSecure && !U.filesDir.empty();
}
std::string CookieFile() { return ToUtf8(U.filesDir) + "/cerezler.txt"; }
std::string JU(JNIEnv* env, jobject s) { return s ? ToUtf8(android::WStr(env, static_cast<jstring>(s))) : std::string(); }
bool HasCtl(const std::string& s) { for (char c : s) if (c == '\t' || c == '\n' || c == '\r') return true; return false; }
std::vector<std::string> SplitTab(const std::string& line) {
    std::vector<std::string> v;
    size_t p = 0;
    for (;;) { size_t e = line.find('\t', p); v.push_back(line.substr(p, e == std::string::npos ? std::string::npos : e - p)); if (e == std::string::npos) break; p = e + 1; }
    return v;
}

void LoadCookies(JNIEnv* env) {
    std::lock_guard<std::mutex> lk(g_cookieMu);
    if (!CookiesReady()) return;
    FILE* f = fopen(CookieFile().c_str(), "rb");
    if (!f) return;
    std::string all;
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && all.size() < (4u << 20)) all.append(buf, n);
    fclose(f);
    Frame fr(env, 16);
    jobject store = env->CallObjectMethod(U.cookieMgr, M.CM_getCookieStore);
    if (Failed(env) || !store) return;
    long long now = WallNowMs();
    size_t p = 0;
    while (p < all.size()) {
        size_t e = all.find('\n', p);
        std::string line = all.substr(p, e == std::string::npos ? std::string::npos : e - p);
        p = e == std::string::npos ? all.size() : e + 1;
        auto v = SplitTab(line);
        if (v.size() < 9 || v[1].empty()) continue;
        long long exp = std::atoll(v[5].c_str());
        if (exp != -1 && exp <= now) continue;   // suresi dolmus
        Frame f2(env, 16);
        auto J = [&](const std::string& x) { return android::JStr(env, FromUtf8(reinterpret_cast<const uint8_t*>(x.data()), x.size())); };
        jobject c = env->NewObject(M.HttpCookie, M.HC_init, J(v[1]), J(v[2]));
        if (Failed(env) || !c) continue;
        if (!v[3].empty()) env->CallVoidMethod(c, M.HC_setDomain, J(v[3]));
        if (!v[4].empty()) env->CallVoidMethod(c, M.HC_setPath, J(v[4]));
        env->CallVoidMethod(c, M.HC_setMaxAge, jlong(exp == -1 ? -1 : std::max(1LL, (exp - now) / 1000)));
        env->CallVoidMethod(c, M.HC_setSecure, jboolean(v[6] == "1"));
        if (M.HC_setHttpOnly) env->CallVoidMethod(c, M.HC_setHttpOnly, jboolean(v[7] == "1"));
        if (M.HC_setVersion) env->CallVoidMethod(c, M.HC_setVersion, jint(std::atoi(v[8].c_str())));
        jobject uri = env->CallStaticObjectMethod(M.URI, M.URI_create, J(v[0]));
        if (Failed(env) || !uri) continue;
        env->CallVoidMethod(store, M.CS_add, uri, c);
        if (Failed(env)) continue;
        g_cookieExpiry[v[0] + "|" + v[1] + "|" + v[3] + "|" + v[4] + "|" + v[2]] = exp;
    }
}

void SaveCookies(JNIEnv* env) {
    std::lock_guard<std::mutex> lk(g_cookieMu);
    if (!CookiesReady()) return;
    Frame fr(env, 32);
    jobject store = env->CallObjectMethod(U.cookieMgr, M.CM_getCookieStore);
    jobject uris = store ? env->CallObjectMethod(store, M.CS_getURIs) : nullptr;
    if (Failed(env) || !uris) return;
    long long now = WallNowMs();
    std::string out;
    std::map<std::string, long long> keep;
    std::set<std::string> seen;
    jint nu = env->CallIntMethod(uris, M.List_size);
    for (jint i = 0; i < nu && out.size() < (2u << 20); i++) {
        Frame f2(env, 32);
        jobject uri = env->CallObjectMethod(uris, M.List_get, i);
        if (Failed(env) || !uri) continue;
        std::string us = JU(env, env->CallObjectMethod(uri, M.Obj_toString));
        jobject list = env->CallObjectMethod(store, M.CS_get, uri);
        if (Failed(env) || !list || us.empty() || HasCtl(us)) continue;
        jint nc = env->CallIntMethod(list, M.List_size);
        for (jint k = 0; k < nc; k++) {
            Frame f3(env, 16);
            jobject c = env->CallObjectMethod(list, M.List_get, k);
            if (Failed(env) || !c) continue;
            if (env->CallBooleanMethod(c, M.HC_hasExpired)) { Failed(env); continue; }
            std::string name = JU(env, env->CallObjectMethod(c, M.HC_getName)), value = JU(env, env->CallObjectMethod(c, M.HC_getValue)),
                        domain = JU(env, env->CallObjectMethod(c, M.HC_getDomain)), path = JU(env, env->CallObjectMethod(c, M.HC_getPath));
            long long maxAge = env->CallLongMethod(c, M.HC_getMaxAge);
            bool secure = env->CallBooleanMethod(c, M.HC_getSecure);
            bool httpOnly = M.HC_isHttpOnly ? env->CallBooleanMethod(c, M.HC_isHttpOnly) : false;
            int version = M.HC_getVersion ? env->CallIntMethod(c, M.HC_getVersion) : 0;
            if (Failed(env) || name.empty() || HasCtl(name + value + domain + path)) continue;
            std::string dedupe = name + "|" + domain + "|" + path + "|" + (domain.empty() ? us : std::string());
            if (!seen.insert(dedupe).second) continue;
            std::string key = us + "|" + name + "|" + domain + "|" + path + "|" + value;
            auto it = g_cookieExpiry.find(key);
            long long exp = it != g_cookieExpiry.end() ? it->second : (maxAge < 0 ? -1 : now + maxAge * 1000);
            keep[key] = exp;
            out += us + "\t" + name + "\t" + value + "\t" + domain + "\t" + path + "\t" + std::to_string(exp) + "\t" + (secure ? "1" : "0") + "\t" +
                   (httpOnly ? "1" : "0") + "\t" + std::to_string(version) + "\n";
        }
    }
    g_cookieExpiry.swap(keep);
    std::string tmp = CookieFile() + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return;
    fwrite(out.data(), 1, out.size(), f);
    fclose(f);
    rename(tmp.c_str(), CookieFile().c_str());
}

void JNICALL Main_onCreate(JNIEnv* env, jobject self, jobject bundle) {
    env->CallBooleanMethod(self, M.Activity_requestWindowFeature, jint(1));   // FEATURE_NO_TITLE
    Failed(env);
    env->CallNonvirtualVoidMethod(self, C.Activity, M.Activity_onCreate, bundle);
    Frame fr(env, 64);
    U.activity = env->NewGlobalRef(self);
    jobject res = env->CallObjectMethod(self, M.Activity_getResources);
    jobject dm = env->CallObjectMethod(res, M.Res_getDisplayMetrics);
    U.density = env->GetFloatField(dm, M.DM_density);
    if (!(U.density > 0.5f)) U.density = 2.f;
    bool dark = ReadDark(env, env->CallObjectMethod(res, M.Res_getConfiguration));
    Failed(env);
    jobject looper = env->CallStaticObjectMethod(C.Looper, M.Looper_getMainLooper);
    U.handler = env->NewGlobalRef(env->NewObject(C.Handler, M.Handler_init, looper));
    U.runnable = NewCb(env, 1);
    U.imm = env->NewGlobalRef(env->CallObjectMethod(self, M.Activity_getSystemService, android::JStr(env, L"input_method")));
    // cerezler: bellekte, yalnizca ilk taraf (ACCEPT_ORIGINAL_SERVER)
    jobject cm = env->NewObject(C.CookieManager, M.CM_init, nullptr, M.PolicyOriginal);
    env->CallStaticVoidMethod(C.CookieHandler, M.CH_setDefault, cm);
    Failed(env);
    if (cm) { if (U.cookieMgr) env->DeleteGlobalRef(U.cookieMgr); U.cookieMgr = env->NewGlobalRef(cm); }
    if (M.Act_getFilesDir && M.File_getAbsolutePath) {   // uygulamaya ozel klasor: cerezler, yer imleri, gecmis
        jobject fd = env->CallObjectMethod(self, M.Act_getFilesDir);
        jobject ap = (!Failed(env) && fd) ? env->CallObjectMethod(fd, M.File_getAbsolutePath) : nullptr;
        if (!Failed(env) && ap) U.filesDir = android::WStr(env, static_cast<jstring>(ap));
        engine::SetDataDir(U.filesDir);
    }
    LoadCookies(env);
    // cizim nesneleri
    U.paint = env->NewGlobalRef(env->NewObject(C.Paint, M.Paint_init, jint(1 | 2)));
    U.icon = env->NewGlobalRef(env->NewObject(C.Paint, M.Paint_init, jint(1)));
    env->CallVoidMethod(U.icon, M.Paint_setStyle, M.StyleStroke);
    env->CallVoidMethod(U.icon, M.Paint_setStrokeCap, M.CapRound);
    env->CallVoidMethod(U.icon, M.Paint_setStrokeJoin, M.JoinRound);
    U.tTitle = MakePaint(env, M.TfSans, Dp(17), 600, false);
    U.tBody = MakePaint(env, M.TfSans, Dp(15), 500, false);
    U.tSmall = MakePaint(env, M.TfSans, Dp(12.5f), 400, false);
    U.rectF = env->NewGlobalRef(env->NewObject(C.RectF, M.RectF_init));
    U.rect = env->NewGlobalRef(env->NewObject(C.Rect, M.Rect_init));
    U.path = env->NewGlobalRef(env->NewObject(C.Path, M.Path_init));
    Failed(env);
    // gorunumler: tam ekran sayfa (cerceve dahil Canvas'a cizilir) + duzenlerken adres kutusu
    jobject root = env->NewObject(C.FrameLayout, M.FL_init, self);
    jobject view = env->NewObject(C.PageView, M.PV_init, self);
    env->CallVoidMethod(view, M.View_setFocusableInTouchMode, jboolean(true));
    env->CallVoidMethod(root, M.VG_addView, view, env->NewObject(C.FrameLP, M.FLP_init, jint(-1), jint(-1), jint(0x33)));
    U.view = env->NewGlobalRef(view);
    jobject edit = env->NewObject(C.EditText, M.EditText_init, self);
    env->CallVoidMethod(edit, M.TV_setSingleLine, jboolean(true));
    env->CallVoidMethod(edit, M.TV_setImeOptions, jint(2 | 0x2000000));   // IME_ACTION_GO | IME_FLAG_NO_EXTRACT_UI
    env->CallVoidMethod(edit, M.TV_setInputType, jint(0x11));              // TYPE_CLASS_TEXT | TYPE_TEXT_VARIATION_URI
    env->CallVoidMethod(edit, M.TV_setHint, android::JStr(env, L"Ara ya da adres yaz"));
    env->CallVoidMethod(edit, M.TV_setTextSize, jfloat(16));
    env->CallVoidMethod(edit, M.TV_setGravity, jint(16));                  // CENTER_VERTICAL
    env->CallVoidMethod(edit, M.View_setPadding, jint(Dp(20)), 0, jint(Dp(20)), 0);
    env->CallVoidMethod(edit, M.View_setElevation, jfloat(Dp(6)));
    env->CallVoidMethod(edit, M.TV_setOnEditorActionListener, NewCb(env, 2));
    env->CallVoidMethod(edit, M.View_setVisibility, jint(8));
    jobject lp = env->NewObject(C.FrameLP, M.FLP_init, jint(-1), jint(Dp(48)), jint(0x50));   // alt
    env->CallVoidMethod(lp, M.MLP_setMargins, jint(Dp(12)), 0, jint(Dp(12)), jint(Dp(8)));
    env->CallVoidMethod(root, M.VG_addView, edit, lp);
    U.urlEdit = env->NewGlobalRef(edit);
    U.scroller = env->NewGlobalRef(env->NewObject(C.OverScroller, M.OS_init, self));
    U.velocity = env->NewGlobalRef(env->CallStaticObjectMethod(C.VelocityTracker, M.VT_obtain));
    env->CallVoidMethod(self, M.Activity_setContentView, root);
    Failed(env);
    ApplyTheme(env, dark);
    // baslangic adresi: baska uygulamadan gelen baglanti ya da ana sayfa
    std::wstring start = L"about:home";
    jobject intent = env->CallObjectMethod(self, M.Activity_getIntent);
    if (intent) {
        jstring ds = static_cast<jstring>(env->CallObjectMethod(intent, M.Intent_getDataString));
        if (!Failed(env) && ds) start = android::WStr(env, ds);
    }
    Failed(env);
    Navigate(env, start);
    // GitHub Releases: arka planda sessiz denetim (yeni surum varsa menude isaret)
    static bool updInit = false;
    if (!updInit) { updInit = true; upd::Init(); upd::CheckAsync(true); }
}

void JNICALL Main_onPause(JNIEnv* env, jobject self) {
    env->CallNonvirtualVoidMethod(self, C.Activity, M.Activity_onPause);
    Failed(env);
    SaveCookies(env);   // uygulama arka plana gecince (Android sonra kapatabilir)
}

void JNICALL Main_onDestroy(JNIEnv* env, jobject self) {
    SaveCookies(env);
    if (U.page) { engine::ClosePage(U.page); U.page = 0; }
    env->CallNonvirtualVoidMethod(self, C.Activity, M.Activity_onDestroy);
}

void JNICALL Main_onBackPressed(JNIEnv* env, jobject self) {
    if (U.menuOpen) { SetMenu(env, false); return; }
    if (U.editing) { EndEdit(env); return; }
    if (!GoBack(env)) env->CallNonvirtualVoidMethod(self, C.Activity, M.Activity_onBackPressed);
}

void JNICALL Main_onNewIntent(JNIEnv* env, jobject, jobject intent) {
    if (!intent) return;
    jstring ds = static_cast<jstring>(env->CallObjectMethod(intent, M.Intent_getDataString));
    if (!Failed(env) && ds) { EndEdit(env); SetMenu(env, false); Navigate(env, android::WStr(env, ds)); }
}

void JNICALL Main_onConfigurationChanged(JNIEnv* env, jobject self, jobject cfg) {
    env->CallNonvirtualVoidMethod(self, C.Activity, M.Activity_onConfigurationChanged, cfg);
    Failed(env);
    bool dark = ReadDark(env, cfg);
    if (dark != U.dark) {
        ApplyTheme(env, dark);
        if (IsHome() && U.histIdx >= 0) Reload(env);   // ana sayfa yeni temayla
    }
}

void JNICALL View_onDraw(JNIEnv* env, jobject, jobject canvas) { Draw(env, canvas); }

void JNICALL View_onSizeChanged(JNIEnv*, jobject, jint w, jint h, jint, jint) {
    bool widthChanged = std::fabs(float(w) - U.viewWpx) > 0.5f;
    U.viewWpx = float(w);
    U.viewHpx = float(h);
    U.barShift = 0;
    // klavye acilip kapanirken (yalniz yukseklik degisir) sayfa yeniden yerlesmesin
    if (U.page && (widthChanged || !U.editing)) engine::Viewport(U.page, U.viewWpx / U.density, U.viewHpx / U.density);
}

jboolean JNICALL View_onTouchEvent(JNIEnv* env, jobject, jobject ev) {
    int action = env->CallIntMethod(ev, M.ME_getActionMasked);
    float x = env->CallFloatMethod(ev, M.ME_getX), y = env->CallFloatMethod(ev, M.ME_getY);
    float slop = Dp(8);
    if (action == 0) {   // DOWN
        U.downX = x; U.downY = y; U.lastY = y;
        U.dragging = false;
        U.pressed = BtnNone;
        if (U.menuOpen) { U.touch = Ui::TMenu; U.pressed = MenuHit(x, y); }
        else if (U.editing) U.touch = Ui::TScrim;
        else if (y >= BarTop()) { U.touch = Ui::TBar; U.pressed = BarHit(x, y); }
        else {
            U.touch = Ui::TPage;
            env->CallVoidMethod(U.velocity, M.VT_clear);
            env->CallVoidMethod(U.scroller, M.OS_forceFinished, jboolean(true));
        }
        Invalidate(env);
    }
    if (U.touch == Ui::TPage) env->CallVoidMethod(U.velocity, M.VT_addMovement, ev);
    bool moved = std::fabs(y - U.downY) > slop || std::fabs(x - U.downX) > slop;
    switch (action) {
    case 2:   // MOVE
        if (U.touch == Ui::TPage) {
            if (!U.dragging && moved) U.dragging = true;
            if (U.dragging) {
                float dy = y - U.lastY;   // + : parmak asagi (icerik asagi gelir)
                U.lastY = y;
                if (U.pull > 0 || (U.scrollY <= 0 && dy > 0)) {
                    U.pull = std::max(0.f, U.pull + dy * (dy > 0 ? 0.55f : 1.f));
                    Invalidate(env);
                } else {
                    float before = U.scrollY;
                    SetScroll(env, U.scrollY - dy / U.density);
                    ShiftBar((U.scrollY - before) * U.density);
                }
            }
        } else if (moved && U.pressed != BtnNone) { U.pressed = BtnNone; Invalidate(env); }
        break;
    case 1: {   // UP
        Ui::TouchMode mode = U.touch;
        int pressed = U.pressed;
        U.touch = Ui::TNone;
        U.pressed = BtnNone;
        if (mode == Ui::TPage) {
            if (U.pull > 0) {
                bool go = U.pull >= Dp(80);
                U.pull = 0;
                if (go) Reload(env);
            } else if (U.dragging) {
                env->CallVoidMethod(U.velocity, M.VT_computeCurrentVelocity, jint(1000));
                float vy = env->CallFloatMethod(U.velocity, M.VT_getYVelocity);
                int maxPx = int(MaxScroll() * U.density);
                env->CallVoidMethod(U.scroller, M.OS_fling, jint(0), jint(U.scrollY * U.density), jint(0), jint(-vy), jint(0), jint(0), jint(0), jint(maxPx));
                Animate(env);
            } else if (U.page) {
                engine::Tap(U.page, x / U.density, y / U.density + U.scrollY);
            }
        } else if (mode == Ui::TScrim) {
            EndEdit(env);
        } else if (mode == Ui::TBar && !moved) {
            switch (pressed) {
            case BtnBack: if (!GoBack(env)) Toast(env, L"Geri gidilecek sayfa yok"); break;
            case BtnPill: StartEdit(env); break;
            case BtnReload: Reload(env); break;
            case BtnMenu: SetMenu(env, true); break;
            default: break;
            }
        } else if (mode == Ui::TMenu && !moved) {
            if (pressed < 0) SetMenu(env, false);
            else if (pressed != BtnNone) MenuAction(env, pressed);
        }
        U.dragging = false;
        Invalidate(env);
        break;
    }
    case 3:   // CANCEL
        U.dragging = false;
        U.touch = Ui::TNone;
        U.pressed = BtnNone;
        U.pull = 0;
        Invalidate(env);
        break;
    }
    Failed(env);
    return jboolean(true);
}

void JNICALL View_computeScroll(JNIEnv* env, jobject) {
    if (!U.scroller) return;
    if (env->CallBooleanMethod(U.scroller, M.OS_computeScrollOffset)) {
        int cy = env->CallIntMethod(U.scroller, M.OS_getCurrY);
        float before = U.scrollY;
        U.scrollY = std::max(0.f, std::min(float(cy) / U.density, MaxScroll()));
        ShiftBar((U.scrollY - before) * U.density);
        if (U.page) engine::Scroll(U.page, U.scrollY);
        Animate(env);
    }
    Failed(env);
}

void DrainUi(JNIEnv*) {
    g_uiPosted = false;
    std::deque<std::function<void()>> q;
    { std::lock_guard<std::mutex> g(g_uiMu); q.swap(g_uiQ); }
    for (auto& f : q) f();
}

void KeepScreen(JNIEnv* env, bool on) {
    if (on == g_keepOn || !U.activity) return;
    g_keepOn = on;
    Frame fr(env, 4);
    jobject w = env->CallObjectMethod(U.activity, M.Activity_getWindow);
    if (w) env->CallVoidMethod(w, on ? M.Window_addFlags : M.Window_clearFlags, jint(0x80));   // FLAG_KEEP_SCREEN_ON
    if (on) {
        if (!g_keepCheck) g_keepCheck = NewCb(env, 8);
        env->CallBooleanMethod(U.handler, M.Handler_postDelayed, g_keepCheck, jlong(10000));
    }
    Failed(env);
}

void JNICALL Cb_run(JNIEnv* env, jobject self) {
    int id = env->GetIntField(self, M.Cb_id);
    if (id == 1) DrainUi(env);
    else if (id == 8 && g_keepOn) {
        if (Now(env) - g_lastVideoFrame >= 10000) KeepScreen(env, false);
        else { env->CallBooleanMethod(U.handler, M.Handler_postDelayed, g_keepCheck, jlong(10000)); Failed(env); }
    }
}

void JNICALL Cb_afterTextChanged(JNIEnv* env, jobject self, jobject editable) {
    int id = env->GetIntField(self, M.Cb_id);
    if (id == 5 && U.inputPage) {
        jstring s = static_cast<jstring>(env->CallObjectMethod(editable, M.Obj_toString));
        if (!Failed(env)) engine::InputValue(U.inputPage, android::WStr(env, s));
    }
}
void JNICALL Cb_beforeTextChanged(JNIEnv*, jobject, jobject, jint, jint, jint) {}
void JNICALL Cb_onTextChanged(JNIEnv*, jobject, jobject, jint, jint, jint) {}

jboolean JNICALL Cb_onEditorAction(JNIEnv* env, jobject self, jobject tv, jint, jobject) {
    int id = env->GetIntField(self, M.Cb_id);
    if (id == 2) {
        jobject cs = env->CallObjectMethod(tv, M.TV_getText);
        jstring s = static_cast<jstring>(env->CallObjectMethod(cs, M.Obj_toString));
        if (!Failed(env)) {
            std::wstring text = android::WStr(env, s);
            EndEdit(env);
            Navigate(env, text);
        }
        return jboolean(true);
    }
    return jboolean(false);
}

void JNICALL Cb_onClickView(JNIEnv*, jobject, jobject) {}

void JNICALL Cb_onClickDialog(JNIEnv* env, jobject self, jobject, jint) {
    int id = env->GetIntField(self, M.Cb_id);
    if (id == 6 && U.inputPage) engine::InputSubmit(U.inputPage);
}

} // namespace

// ---------------- Platform API (arayuz kuyrugu ve bildirimler) ----------------
namespace mer {
namespace android {

void RunOnUi(std::function<void()> f) {
    { std::lock_guard<std::mutex> g(g_uiMu); g_uiQ.push_back(std::move(f)); }
    if (g_uiPosted.exchange(true)) return;
    JNIEnv* env = Env();
    if (!env || !U.handler || !U.runnable) { g_uiPosted = false; return; }
    env->CallBooleanMethod(U.handler, M.Handler_post, U.runnable);
    Failed(env);
}

void PageLayoutReady(long long page, std::shared_ptr<const PageLayout> layout, std::shared_ptr<const std::vector<std::wstring>> links) {
    RunOnUi([page, layout, links]() {
        if (page != U.page) return;
        JNIEnv* env = Env();
        bool first = !U.layout;
        U.layout = layout;
        U.links = links;
        if (U.loading) { U.loading = false; U.loadEnd = Now(env); }
        U.scrollY = std::min(U.scrollY, MaxScroll());
        if (first) UpdateSystemBars(env);
        Animate(env);
    });
}

void PageTitle(long long page, const std::wstring& title) {
    RunOnUi([page, title]() {
        if (page != U.page) return;
        U.title = title;
        engine::HistoryAdd(U.currentUrl, title);
    });
}

void PageUrl(long long page, const std::wstring& url) {
    RunOnUi([page, url]() {
        if (page != U.page) return;
        U.currentUrl = url;
        if (U.histIdx >= 0 && size_t(U.histIdx) < U.history.size()) U.history[size_t(U.histIdx)].url = url;
        engine::HistoryAdd(url, L"");
        Invalidate(Env());
    });
}

void PageNavigate(long long page, const std::wstring& url, const std::wstring& method, const std::string& body, const std::wstring& ctype) {
    RunOnUi([page, url, method, body, ctype]() {
        if (page != U.page) return;
        Navigate(Env(), url, method, body, ctype);
    });
}

void PageLog(long long, int, const std::wstring&) {}

void PageFocusInput(long long page, const std::wstring& value, bool textarea, const std::wstring& type, const std::wstring& placeholder) {
    RunOnUi([page, value, textarea, type, placeholder]() {
        if (page != U.page) return;
        JNIEnv* env = Env();
        Frame fr(env, 32);
        U.inputPage = page;
        jobject edit = env->NewObject(C.EditText, M.EditText_init, U.activity);
        env->CallVoidMethod(edit, M.TV_setText, JStr(env, value));
        env->CallVoidMethod(edit, M.TV_setSingleLine, jboolean(!textarea));
        int it = 1;   // TYPE_CLASS_TEXT
        if (textarea) it |= 0x20000;                           // MULTI_LINE
        else if (type == L"password") it |= 0x80;             // PASSWORD
        else if (type == L"email") it |= 0x20;
        else if (type == L"url") it |= 0x10;
        else if (type == L"number" || type == L"tel") it = type == L"tel" ? 3 : 2;
        env->CallVoidMethod(edit, M.TV_setInputType, jint(it));
        env->CallVoidMethod(edit, M.TV_addTextChangedListener, NewCb(env, 5));
        jobject b = env->NewObject(C.AlertDialogBuilder, M.ADB_init, U.activity);
        env->CallObjectMethod(b, M.ADB_setTitle, JStr(env, placeholder.empty() ? std::wstring(L"Metin gir") : placeholder));
        env->CallObjectMethod(b, M.ADB_setView, edit);
        env->CallObjectMethod(b, M.ADB_setPositive, JStr(env, L"Tamam"), NewCb(env, 6));
        env->CallObjectMethod(b, M.ADB_setNegative, JStr(env, L"Kapat"), nullptr);
        jobject dlg = env->CallObjectMethod(b, M.ADB_show);
        if (!Failed(env) && dlg) {
            jobject w = env->CallObjectMethod(dlg, M.Dialog_getWindow);
            if (w) env->CallVoidMethod(w, M.Window_setSoftInputMode, jint(5));   // STATE_ALWAYS_VISIBLE
            env->CallBooleanMethod(edit, M.View_requestFocus);
            env->CallVoidMethod(edit, M.TV_selectAll);
        }
        Failed(env);
    });
}

void OpenExternal(const std::wstring& url) {
    RunOnUi([url]() {
        JNIEnv* env = Env();
        Frame fr(env, 8);
        jobject uri = env->CallStaticObjectMethod(C.Uri, M.Uri_parse, JStr(env, url));
        jobject in = env->NewObject(C.Intent, M.Intent_initUri, JStr(env, L"android.intent.action.VIEW"), uri);
        env->CallVoidMethod(U.activity, M.Activity_startActivity, in);
        if (Failed(env)) Toast(env, L"Açacak uygulama bulunamadı");
    });
}

// Guncelleme: dogrulanmis APK'yi Indirilenler/merOS Shield klasorune yaz (MediaStore, izin gerekmez) ve yukleyiciyi ac.
// Android yeni APK'nin ayni anahtarla imzalandigini ayrica denetler; kullanici "Guncelle"ye dokunur.
std::mutex g_apkMu;
jobject g_apkUri = nullptr;   // global ref

bool OpenApkInstaller(std::wstring& err) {
    std::lock_guard<std::mutex> lk(g_apkMu);
    if (!g_apkUri) { err = L"İndirilen güncelleme bulunamadı."; return false; }
    if (!M.Intent_setDataAndType || !M.Intent_addFlags) { err = L"Bu Android sürümünde yükleyici açılamadı."; return false; }
    jobject uriRef = g_apkUri;
    RunOnUi([uriRef]() {
        JNIEnv* env = Env();
        Frame fr(env, 8);
        jobject in = env->NewObject(C.Intent, M.Intent_initAction, JStr(env, L"android.intent.action.VIEW"));
        env->CallObjectMethod(in, M.Intent_setDataAndType, uriRef, JStr(env, L"application/vnd.android.package-archive"));
        env->CallObjectMethod(in, M.Intent_addFlags, jint(0x1 | 0x10000000));   // GRANT_READ_URI_PERMISSION | NEW_TASK
        env->CallVoidMethod(U.activity, M.Activity_startActivity, in);
        if (Failed(env)) Toast(env, L"Yükleyici açılamadı. APK İndirilenler > merOS Shield klasöründe.");
    });
    return true;
}

bool InstallApk(const std::string& data, const std::wstring& name, std::wstring& err) {
    if (!M.CV_init || !M.CV_putStr || !M.Act_getContentResolver || !M.CR_insert || !M.CR_openOutputStream || !M.DownloadsUri) {
        err = L"Bu Android sürümünde güncelleme kaydedilemedi; sürüm sayfasından elle indirin.";
        return false;
    }
    JNIEnv* env = Env();
    if (!env || !U.activity) { err = L"Uygulama hazır değil."; return false; }
    Frame fr(env, 32);
    jobject cv = env->NewObject(M.ContentValues, M.CV_init);
    env->CallVoidMethod(cv, M.CV_putStr, JStr(env, L"_display_name"), JStr(env, name.empty() ? std::wstring(L"merOS-Shield.apk") : name));
    env->CallVoidMethod(cv, M.CV_putStr, JStr(env, L"mime_type"), JStr(env, L"application/vnd.android.package-archive"));
    env->CallVoidMethod(cv, M.CV_putStr, JStr(env, L"relative_path"), JStr(env, L"Download/merOS Shield"));
    jobject cr = env->CallObjectMethod(U.activity, M.Act_getContentResolver);
    if (Failed(env) || !cr) { err = L"Dosya sistemi açılamadı."; return false; }
    jobject uri = env->CallObjectMethod(cr, M.CR_insert, M.DownloadsUri, cv);
    if (Failed(env) || !uri) { err = L"İndirilenler klasörüne yazılamadı."; return false; }
    jobject os = env->CallObjectMethod(cr, M.CR_openOutputStream, uri);
    if (Failed(env) || !os) { err = L"İndirilenler klasörüne yazılamadı."; return false; }
    const size_t chunk = 1 << 20;
    jbyteArray b = env->NewByteArray(jsize(chunk));
    bool ok = b != nullptr;
    for (size_t off = 0; ok && off < data.size(); off += chunk) {
        size_t n = std::min(chunk, data.size() - off);
        if (n != chunk) { env->DeleteLocalRef(b); b = env->NewByteArray(jsize(n)); if (!b) { ok = false; break; } }
        env->SetByteArrayRegion(b, 0, jsize(n), reinterpret_cast<const jbyte*>(data.data() + off));
        env->CallVoidMethod(os, M.OS_write, b);
        if (Failed(env)) ok = false;
    }
    env->CallVoidMethod(os, M.OS_close);
    if (Failed(env)) ok = false;
    if (!ok) { err = L"Güncelleme dosyası yazılamadı (depolama dolu olabilir)."; return false; }
    {
        std::lock_guard<std::mutex> lk(g_apkMu);
        if (g_apkUri) env->DeleteGlobalRef(g_apkUri);
        g_apkUri = env->NewGlobalRef(uri);
    }
    return OpenApkInstaller(err);
}

// ---------------- TCP/TLS soket (WebSocket tasiyicisi) ----------------
struct JSock {
    jobject sock = nullptr, in = nullptr, out = nullptr;   // global ref
    std::mutex mu;
    std::atomic<bool> closed{false};
    ~JSock() {
        JNIEnv* env = Env();
        if (!env) return;
        if (sock) env->DeleteGlobalRef(sock);
        if (in) env->DeleteGlobalRef(in);
        if (out) env->DeleteGlobalRef(out);
    }
};

std::shared_ptr<JSock> SockConnect(const std::wstring& host, int port, bool tls, int timeoutMs, std::wstring& err) {
    JNIEnv* env = Env();
    if (!env || !M.Sock_init || !M.Sock_connect || !M.ISA_init || !M.Sock_getIn || !M.Sock_getOut || !M.IS_readOff || !M.OS_writeOff ||
        (tls && (!M.SSF_getDefault || !M.SSF_createLayered || !M.SSL_startHandshake || !M.Https_defaultVerifier || !M.HV_verify))) {
        err = L"Bu Android sürümünde soket açılamadı.";
        return nullptr;
    }
    Frame fr(env, 32);
    jobject raw = env->NewObject(M.Socket, M.Sock_init);
    jobject addr = env->NewObject(M.InetSockAddr, M.ISA_init, JStr(env, host), jint(port));
    if (Failed(env) || !raw || !addr) { err = L"Adres çözülemedi."; return nullptr; }
    env->CallVoidMethod(raw, M.Sock_connect, addr, jint(timeoutMs));
    if (Failed(env)) { err = L"Sunucuya bağlanılamadı."; env->CallVoidMethod(raw, M.Sock_close); Failed(env); return nullptr; }
    if (M.Sock_setNoDelay) { env->CallVoidMethod(raw, M.Sock_setNoDelay, jboolean(true)); Failed(env); }
    env->CallVoidMethod(raw, M.Sock_setSoTimeout, jint(timeoutMs));
    Failed(env);
    jobject sock = raw;
    if (tls) {
        jobject f = env->CallStaticObjectMethod(M.SSLSockFactory, M.SSF_getDefault);
        if (Failed(env) || !f) { err = L"TLS hazırlanamadı."; env->CallVoidMethod(raw, M.Sock_close); Failed(env); return nullptr; }
        // katmanli TLS soketi: ana makine adi SNI olarak gider
        sock = env->CallObjectMethod(f, M.SSF_createLayered, raw, JStr(env, host), jint(port), jboolean(true));
        if (Failed(env) || !sock) { err = L"TLS bağlantısı kurulamadı."; env->CallVoidMethod(raw, M.Sock_close); Failed(env); return nullptr; }
        env->CallVoidMethod(sock, M.SSL_startHandshake);
        if (Failed(env)) { err = L"TLS el sıkışması başarısız (sertifika geçersiz olabilir)."; env->CallVoidMethod(sock, M.Sock_close); Failed(env); return nullptr; }
        // sertifika ana makine adiyla eslesmeli (SSLSocket bunu kendisi denetlemez)
        jobject ver = env->CallStaticObjectMethod(M.HttpsConn, M.Https_defaultVerifier);
        jobject sess = env->CallObjectMethod(sock, M.SSL_getSession);
        jboolean ok = (!Failed(env) && ver && sess) ? env->CallBooleanMethod(ver, M.HV_verify, JStr(env, host), sess) : jboolean(false);
        if (Failed(env) || !ok) { err = L"Sertifika bu siteye ait değil."; env->CallVoidMethod(sock, M.Sock_close); Failed(env); return nullptr; }
    }
    jobject in = env->CallObjectMethod(sock, M.Sock_getIn);
    jobject out = env->CallObjectMethod(sock, M.Sock_getOut);
    if (Failed(env) || !in || !out) { err = L"Bağlantı akışları açılamadı."; env->CallVoidMethod(sock, M.Sock_close); Failed(env); return nullptr; }
    auto s = std::make_shared<JSock>();
    s->sock = env->NewGlobalRef(sock);
    s->in = env->NewGlobalRef(in);
    s->out = env->NewGlobalRef(out);
    return s;
}

void SockSetTimeout(JSock& s, int ms) {
    JNIEnv* env = Env();
    if (!env || s.closed.load()) return;
    env->CallVoidMethod(s.sock, M.Sock_setSoTimeout, jint(ms));
    Failed(env);
}

int SockRead(JSock& s, char* buf, int n) {
    JNIEnv* env = Env();
    if (!env || s.closed.load() || n <= 0) return -1;
    Frame fr(env, 4);
    jbyteArray b = env->NewByteArray(n);
    if (!b) { Failed(env); return -1; }
    jint got = env->CallIntMethod(s.in, M.IS_readOff, b, jint(0), jint(n));
    if (Failed(env) || got <= 0) return -1;
    env->GetByteArrayRegion(b, 0, got, reinterpret_cast<jbyte*>(buf));
    return got;
}

bool SockWrite(JSock& s, const char* data, size_t n) {
    JNIEnv* env = Env();
    if (!env || s.closed.load()) return false;
    std::lock_guard<std::mutex> lk(s.mu);
    Frame fr(env, 4);
    jbyteArray b = env->NewByteArray(jsize(n));
    if (!b) { Failed(env); return false; }
    env->SetByteArrayRegion(b, 0, jsize(n), reinterpret_cast<const jbyte*>(data));
    env->CallVoidMethod(s.out, M.OS_writeOff, b, jint(0), jint(n));
    if (Failed(env)) return false;
    if (M.OS_flush) { env->CallVoidMethod(s.out, M.OS_flush); if (Failed(env)) return false; }
    return true;
}

void SockClose(JSock& s) {
    if (s.closed.exchange(true)) return;
    JNIEnv* env = Env();
    if (!env) return;
    env->CallVoidMethod(s.sock, M.Sock_close);   // bekleyen read SocketException ile doner
    Failed(env);
}

void ClearCookies() {
    JNIEnv* env = Env();
    if (!env) return;
    std::lock_guard<std::mutex> lk(g_cookieMu);
    if (U.cookieMgr && M.CM_getCookieStore && M.CS_removeAll) {
        Frame fr(env, 4);
        jobject store = env->CallObjectMethod(U.cookieMgr, M.CM_getCookieStore);
        if (!Failed(env) && store) { env->CallBooleanMethod(store, M.CS_removeAll); Failed(env); }
    }
    g_cookieExpiry.clear();
    if (!U.filesDir.empty()) remove(CookieFile().c_str());
}

void ShowToast(const std::wstring& msg) {
    RunOnUi([msg]() { Toast(Env(), msg); });
}

void VideoFrame(long long page, const std::wstring& key, int w, int h, std::shared_ptr<std::vector<uint8_t>> rgba) {
    if (w <= 0 || h <= 0 || !rgba || rgba->size() < size_t(w) * size_t(h) * 4) return;
    {
        std::lock_guard<std::mutex> g(g_vidMu);
        VidPending& p = g_vidPending[key];
        p.page = page;
        p.w = w;
        p.h = h;
        p.px = std::move(rgba);
    }
    if (g_vidPosted.exchange(true)) return;   // arayuz henuz onceki kareyi almadi: yalniz en sonuncusu cizilir
    RunOnUi([]() {
        g_vidPosted = false;
        std::unordered_map<std::wstring, VidPending> work;
        { std::lock_guard<std::mutex> g(g_vidMu); work.swap(g_vidPending); }
        JNIEnv* env = Env();
        bool any = false;
        for (auto& kv : work) {
            VidPending& p = kv.second;
            if (p.page != U.page) continue;
            Frame fr(env, 8);
            VidTex& t = g_vtex[kv.first];
            if (!t.bmp || t.w != p.w || t.h != p.h) {
                if (t.bmp) env->DeleteGlobalRef(t.bmp);
                jobject b = env->CallStaticObjectMethod(C.Bitmap, M.Bitmap_create, jint(p.w), jint(p.h), M.Argb8888);
                if (Failed(env) || !b) { t = VidTex(); continue; }
                t.bmp = env->NewGlobalRef(b);
                t.w = p.w;
                t.h = p.h;
            }
            jobject buf = env->NewDirectByteBuffer(p.px->data(), jlong(size_t(p.w) * size_t(p.h) * 4));
            if (buf) env->CallVoidMethod(t.bmp, M.Bitmap_copyFromBuffer, buf);
            if (!Failed(env)) any = true;
        }
        if (any) {
            g_lastVideoFrame = Now(env);
            KeepScreen(env, true);
            Invalidate(env);
        }
    });
}

void RequestImage(long long page, const std::wstring& url, const std::wstring& pageUrl) {
    {
        std::lock_guard<std::mutex> g(g_bmpMu);
        auto it = g_bitmaps.find(url);
        if (it != g_bitmaps.end()) {
            JNIEnv* env = Env();
            int w = env->CallIntMethod(it->second, M.Bitmap_getWidth), h = env->CallIntMethod(it->second, M.Bitmap_getHeight);
            engine::ImageReady(page, url, w, h, true);
            return;
        }
    }
    std::thread([page, url, pageUrl]() {
        JNIEnv* env = Env();
        std::string bytes;
        if (StartsWith(ToLower(url.substr(0, 5)), L"data:")) {
            size_t comma = url.find(L',');
            bool b64 = url.find(L";base64") < comma;
            std::wstring dat = comma == std::wstring::npos ? L"" : url.substr(comma + 1);
            if (b64) {
                static const std::string tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
                int val = 0, bits = -8;
                for (wchar_t c : dat) {
                    size_t p = c < 128 ? tbl.find(char(c)) : std::string::npos;
                    if (p == std::string::npos) continue;
                    val = (val << 6) + int(p);
                    bits += 6;
                    if (bits >= 0) { bytes += char((val >> bits) & 0xFF); bits -= 8; }
                }
            }
        } else {
            std::wstring fin, ct;
            bool tr = false;
            Url pu = ParseUrl(pageUrl), iu = ParseUrl(url);
            std::wstring hdr;
            if (pu.ok && iu.ok) hdr = L"Referer: " + (pu.Origin() == iu.Origin() ? pageUrl : pu.Origin() + L"/") + L"\r\n";
            int st = HttpRequest(url, L"GET", hdr, "", 12u << 20, bytes, fin, ct, tr);
            if (st < 200 || st >= 400 || tr) bytes.clear();
        }
        int w = 0, h = 0;
        bool ok = false;
        if (!bytes.empty() && env) {
            Frame fr(env, 16);
            jbyteArray arr = env->NewByteArray(jsize(bytes.size()));
            env->SetByteArrayRegion(arr, 0, jsize(bytes.size()), reinterpret_cast<const jbyte*>(bytes.data()));
            jobject opt = env->NewObject(C.BFOptions, M.BFO_init);
            env->SetBooleanField(opt, M.BFO_inJustDecodeBounds, jboolean(true));
            env->CallStaticObjectMethod(C.BitmapFactory, M.BF_decodeByteArray, arr, 0, jint(bytes.size()), opt);
            Failed(env);
            w = env->GetIntField(opt, M.BFO_outWidth);
            h = env->GetIntField(opt, M.BFO_outHeight);
            if (w > 0 && h > 0) {
                int sample = 1;
                while (w / sample > 1600 || h / sample > 1600) sample *= 2;
                env->SetBooleanField(opt, M.BFO_inJustDecodeBounds, jboolean(false));
                env->SetIntField(opt, M.BFO_inSampleSize, jint(sample));
                jobject bmp = env->CallStaticObjectMethod(C.BitmapFactory, M.BF_decodeByteArray, arr, 0, jint(bytes.size()), opt);
                if (!Failed(env) && bmp) {
                    jobject g = env->NewGlobalRef(bmp);
                    std::lock_guard<std::mutex> lk(g_bmpMu);
                    if (g_bitmaps.size() > 600) {   // basit sinir: hepsini birak
                        for (auto& kv : g_bitmaps) env->DeleteGlobalRef(kv.second);
                        g_bitmaps.clear();
                    }
                    auto it = g_bitmaps.find(url);
                    if (it != g_bitmaps.end()) env->DeleteGlobalRef(it->second);
                    g_bitmaps[url] = g;
                    ok = true;
                }
            }
        }
        engine::ImageReady(page, url, w, h, ok);
        if (ok) RunOnUi([]() { Invalidate(Env()); });
    }).detach();
}

} // namespace android
} // namespace mer

// ---------------- Kayit ----------------
extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    g_vm = vm;
    pthread_key_create(&g_detachKey, DetachThread);
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
    if (!InitJni(env)) return JNI_ERR;
    JNINativeMethod mainM[] = {
        {const_cast<char*>("onCreate"), const_cast<char*>("(Landroid/os/Bundle;)V"), reinterpret_cast<void*>(Main_onCreate)},
        {const_cast<char*>("onDestroy"), const_cast<char*>("()V"), reinterpret_cast<void*>(Main_onDestroy)},
        {const_cast<char*>("onPause"), const_cast<char*>("()V"), reinterpret_cast<void*>(Main_onPause)},
        {const_cast<char*>("onBackPressed"), const_cast<char*>("()V"), reinterpret_cast<void*>(Main_onBackPressed)},
        {const_cast<char*>("onNewIntent"), const_cast<char*>("(Landroid/content/Intent;)V"), reinterpret_cast<void*>(Main_onNewIntent)},
        {const_cast<char*>("onConfigurationChanged"), const_cast<char*>("(Landroid/content/res/Configuration;)V"),
         reinterpret_cast<void*>(Main_onConfigurationChanged)},
    };
    JNINativeMethod viewM[] = {
        {const_cast<char*>("onDraw"), const_cast<char*>("(Landroid/graphics/Canvas;)V"), reinterpret_cast<void*>(View_onDraw)},
        {const_cast<char*>("onTouchEvent"), const_cast<char*>("(Landroid/view/MotionEvent;)Z"), reinterpret_cast<void*>(View_onTouchEvent)},
        {const_cast<char*>("onSizeChanged"), const_cast<char*>("(IIII)V"), reinterpret_cast<void*>(View_onSizeChanged)},
        {const_cast<char*>("computeScroll"), const_cast<char*>("()V"), reinterpret_cast<void*>(View_computeScroll)},
    };
    JNINativeMethod cbM[] = {
        {const_cast<char*>("run"), const_cast<char*>("()V"), reinterpret_cast<void*>(Cb_run)},
        {const_cast<char*>("afterTextChanged"), const_cast<char*>("(Landroid/text/Editable;)V"), reinterpret_cast<void*>(Cb_afterTextChanged)},
        {const_cast<char*>("beforeTextChanged"), const_cast<char*>("(Ljava/lang/CharSequence;III)V"), reinterpret_cast<void*>(Cb_beforeTextChanged)},
        {const_cast<char*>("onTextChanged"), const_cast<char*>("(Ljava/lang/CharSequence;III)V"), reinterpret_cast<void*>(Cb_onTextChanged)},
        {const_cast<char*>("onEditorAction"), const_cast<char*>("(Landroid/widget/TextView;ILandroid/view/KeyEvent;)Z"), reinterpret_cast<void*>(Cb_onEditorAction)},
        {const_cast<char*>("onClick"), const_cast<char*>("(Landroid/view/View;)V"), reinterpret_cast<void*>(Cb_onClickView)},
        {const_cast<char*>("onClick"), const_cast<char*>("(Landroid/content/DialogInterface;I)V"), reinterpret_cast<void*>(Cb_onClickDialog)},
    };
    if (env->RegisterNatives(C.Main, mainM, 6) != 0 || env->RegisterNatives(C.PageView, viewM, 4) != 0 || env->RegisterNatives(C.Cb, cbM, 7) != 0) {
        ClearExc(env);
        return JNI_ERR;
    }
    return JNI_VERSION_1_6;
}
