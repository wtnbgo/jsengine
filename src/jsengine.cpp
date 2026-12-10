#include "jsengine.hpp"
#ifdef JSENGINE_USE_POCKET
#include "pocketui.h"
#endif
#include "app.hpp"
#include "screen.h"
#ifdef JSENGINE_RENDER_GPU
#include "gpu2d.h"
#else
#include "webgl.h"
#endif
#include "webaudio.h"
#include "webgamepad.h"
#include "canvas2d.h"
#include "image_decode_pool.h"
#ifdef JSENGINE_USE_MOVIE_PLAYER
#include "video.h"
#endif
#ifndef JSENGINE_RENDER_GPU
#include "glad/gles2.h"
#endif
#include <quickjs.h>
#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <cstring>
#include <vector>
#include <string>
#include <algorithm>
#include <mutex>

// ============================================================
// ヘルパー: JSValue の例外チェックとログ出力
// ============================================================
static void log_exception(JSContext *ctx, const char *label = nullptr) {
    JSValue ex = JS_GetException(ctx);
    const char *str = JS_ToCString(ctx, ex);
    if (label) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "%s: %s", label, str ? str : "unknown");
    } else {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "JS error: %s", str ? str : "unknown");
    }
    // スタックトレースを出力
    if (JS_IsObject(ex)) {
        JSValue stack = JS_GetPropertyStr(ctx, ex, "stack");
        if (!JS_IsUndefined(stack)) {
            const char *stackStr = JS_ToCString(ctx, stack);
            if (stackStr && stackStr[0]) {
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "  stack: %s", stackStr);
            }
            JS_FreeCString(ctx, stackStr);
        }
        JS_FreeValue(ctx, stack);
    }
    JS_FreeCString(ctx, str);
    JS_FreeValue(ctx, ex);
}

// console.log バインディング
static JSValue native_console_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    std::string result;
    for (int i = 0; i < argc; i++) {
        if (i > 0) result += ' ';
        const char *s = JS_ToCString(ctx, argv[i]);
        if (s) {
            result += s;
            JS_FreeCString(ctx, s);
        }
    }
    SDL_Log("JS: %s", result.c_str());
    return JS_UNDEFINED;
}

// console.error バインディング
static JSValue native_console_error(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    std::string result;
    for (int i = 0; i < argc; i++) {
        if (i > 0) result += ' ';
        const char *s = JS_ToCString(ctx, argv[i]);
        if (s) {
            result += s;
            JS_FreeCString(ctx, s);
        }
    }
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "JS: %s", result.c_str());
    return JS_UNDEFINED;
}

// SDL3 経由でファイルを読み込み、文字列として返す（呼び出し側で SDL_free）
static char* load_file_sdl(const char *path, size_t *out_size) {
    size_t size = 0;
    void *data = SDL_LoadFile(path, &size);
    if (!data) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to load file '%s': %s", path, SDL_GetError());
        return nullptr;
    }
    if (out_size) *out_size = size;
    return (char*)data;
}

// ベースパスからの相対パスを解決するヘルパー（static 関数からアクセス用）
static std::string resolve_path(const char *path) {
    JsEngine *engine = JsEngine::getInstance();
    if (engine) return engine->resolvePath(path);
    return path;
}

// JS から呼び出せる loadScript("path") バインディング
static JSValue native_load_script(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowInternalError(ctx, "loadScript requires a path argument");
    const char *path = JS_ToCString(ctx, argv[0]);
    if (!path) return JS_EXCEPTION;
    std::string resolved = resolve_path(path);
    size_t size = 0;
    char *source = load_file_sdl(resolved.c_str(), &size);
    if (!source) {
        JSValue err = JS_ThrowInternalError(ctx, "Cannot load file: %s", resolved.c_str());
        JS_FreeCString(ctx, path);
        return err;
    }
    // ファイル名付きで eval
    JSValue result = JS_Eval(ctx, source, size, path, JS_EVAL_TYPE_GLOBAL);
    SDL_free(source);
    JS_FreeCString(ctx, path);
    if (JS_IsException(result)) {
        log_exception(ctx, "JS loadScript error");
        return JS_EXCEPTION;
    }
    return result;
}

// ============================================================
// ES Module ローダー
// ============================================================

// モジュール名の正規化（相対パス解決）
static char *js_module_normalize(JSContext *ctx, const char *base_name,
                                  const char *name, void *opaque) {
    (void)opaque;
    // 相対パス（./ or ../）の場合、base_name のディレクトリからの相対パスに解決
    if (name[0] == '.') {
        const char *p = strrchr(base_name, '/');
        if (!p) p = strrchr(base_name, '\\');
        size_t dir_len = p ? (size_t)(p - base_name + 1) : 0;
        size_t name_len = strlen(name);
        // 結合してから ../ を正規化
        std::string combined;
        combined.append(base_name, dir_len);
        combined.append(name, name_len);
        // ../ の解決
        size_t pos;
        while ((pos = combined.find("/../")) != std::string::npos) {
            if (pos == 0) break;
            size_t parent = combined.rfind('/', pos - 1);
            if (parent == std::string::npos) parent = 0;
            combined.erase(parent, pos + 3 - parent);
        }
        // ./ の除去
        while ((pos = combined.find("/./")) != std::string::npos) {
            combined.erase(pos, 2);
        }
        return js_strdup(ctx, combined.c_str());
    }
    // ベアスペシファイア（パッケージ名）のマッピング
    // "three" → lib/three.module.min.js
    JsEngine *engine = JsEngine::getInstance();
    if (strcmp(name, "three") == 0 && engine) {
        std::string resolved = engine->resolvePath("lib/three.module.min.js");
        return js_strdup(ctx, resolved.c_str());
    }

    // そのまま使えるか（既に解決済みパス）をチェック
    {
        SDL_PathInfo info;
        if (SDL_GetPathInfo(name, &info) && info.type == SDL_PATHTYPE_FILE) {
            return js_strdup(ctx, name);
        }
    }
    // ベアスペシファイア — ベースパスからの解決を試行
    if (engine) {
        std::string resolved = engine->resolvePath(name);
        return js_strdup(ctx, resolved.c_str());
    }
    return js_strdup(ctx, name);
}

// モジュールファイルの読み込み・コンパイル
static JSModuleDef *js_module_loader(JSContext *ctx, const char *module_name,
                                      void *opaque) {
    (void)opaque;
    size_t buf_len = 0;
    char *buf = (char*)SDL_LoadFile(module_name, &buf_len);
    if (!buf) {
        JS_ThrowReferenceError(ctx, "could not load module '%s': %s", module_name, SDL_GetError());
        return nullptr;
    }
    // モジュールとしてコンパイル
    JSValue func_val = JS_Eval(ctx, buf, buf_len, module_name,
                               JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    SDL_free(buf);
    if (JS_IsException(func_val))
        return nullptr;
    // コンパイル済みモジュールから JSModuleDef を取得
    JSModuleDef *m = (JSModuleDef *)JS_VALUE_GET_PTR(func_val);
    JS_FreeValue(ctx, func_val);
    return m;
}

// loadModule(path) — ESM ファイルを読み込み、export された名前空間オブジェクトを返す
static JSValue native_loadModule(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowInternalError(ctx, "loadModule requires a path argument");
    const char *path = JS_ToCString(ctx, argv[0]);
    if (!path) return JS_EXCEPTION;
    std::string resolved = resolve_path(path);
    JS_FreeCString(ctx, path);

    size_t size = 0;
    char *source = load_file_sdl(resolved.c_str(), &size);
    if (!source) {
        return JS_ThrowInternalError(ctx, "Cannot load module: %s", resolved.c_str());
    }

    // モジュールとしてコンパイル
    JSValue func_val = JS_Eval(ctx, source, size, resolved.c_str(),
                               JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    SDL_free(source);
    if (JS_IsException(func_val)) {
        log_exception(ctx, "Module compile error");
        return JS_EXCEPTION;
    }

    // JSModuleDef を取得（EvalFunction で消費される前に）
    JSModuleDef *m = (JSModuleDef *)JS_VALUE_GET_PTR(func_val);

    // モジュールを評価（func_val の所有権は EvalFunction に移る）
    // TLA (Top-Level Await) モジュールの場合 Promise が返る
    JSValue result = JS_EvalFunction(ctx, func_val);
    if (JS_IsException(result)) {
        log_exception(ctx, "Module eval error");
        return JS_EXCEPTION;
    }

    // TLA 対応: result が Promise の場合、ペンディングジョブを処理して解決を待つ
    if (JS_IsPromise(result)) {
        JSRuntime *rt = JS_GetRuntime(ctx);
        // Promise が settled (fulfilled/rejected) になるまでジョブを実行
        int max_iterations = 1000000; // 無限ループ防止
        while (max_iterations-- > 0) {
            JSPromiseStateEnum state = JS_PromiseState(ctx, result);
            if (state == JS_PROMISE_FULFILLED) break;
            if (state == JS_PROMISE_REJECTED) {
                JSValue reason = JS_PromiseResult(ctx, result);
                const char *msg = JS_ToCString(ctx, reason);
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                    "Module evaluation rejected: %s", msg ? msg : "unknown");
                if (msg) JS_FreeCString(ctx, msg);
                JS_FreeValue(ctx, reason);
                JS_FreeValue(ctx, result);
                return JS_ThrowInternalError(ctx, "Module evaluation rejected: %s", resolved.c_str());
            }
            // PENDING — ペンディングジョブを1つ実行
            JSContext *ctx2;
            int ret = JS_ExecutePendingJob(rt, &ctx2);
            if (ret < 0) {
                log_exception(ctx2 ? ctx2 : ctx, "Pending job error");
                break;
            }
            if (ret == 0) {
                // ジョブがなくなったが Promise がまだ pending
                // 外部非同期操作待ちの可能性 — これ以上待てない
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "Module Promise still pending with no jobs left: %s", resolved.c_str());
                break;
            }
        }
    } else {
        // 非 Promise（TLA なしモジュール）— ペンディングジョブを念のため処理
        JSContext *ctx2;
        while (JS_ExecutePendingJob(JS_GetRuntime(ctx), &ctx2) > 0) {}
    }

    JS_FreeValue(ctx, result);

    // モジュール名前空間（全 export を含むオブジェクト）を返す
    return JS_GetModuleNamespace(ctx, m);
}

// awaitPromise(promise) — Promise をペンディングジョブ処理で同期的に解決し、結果を返す
static JSValue native_awaitPromise(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_UNDEFINED;
    JSValue promise = argv[0];

    // Promise でなければそのまま返す
    if (!JS_IsPromise(promise)) return JS_DupValue(ctx, promise);

    JSRuntime *rt = JS_GetRuntime(ctx);
    int max_iterations = 1000000;
    while (max_iterations-- > 0) {
        JSPromiseStateEnum state = JS_PromiseState(ctx, promise);
        if (state == JS_PROMISE_FULFILLED) {
            return JS_PromiseResult(ctx, promise);
        }
        if (state == JS_PROMISE_REJECTED) {
            JSValue reason = JS_PromiseResult(ctx, promise);
            JSValue err = JS_Throw(ctx, reason);
            return err;
        }
        JSContext *ctx2;
        int ret = JS_ExecutePendingJob(rt, &ctx2);
        if (ret < 0) {
            log_exception(ctx2 ? ctx2 : ctx, "awaitPromise job error");
            return JS_EXCEPTION;
        }
        if (ret == 0) break; // ジョブ枯渇
    }
    // まだ pending の場合は undefined を返す（外部 async 待ち）
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "awaitPromise: promise still pending");
    return JS_UNDEFINED;
}

// ============================================================
// setTimeout / setInterval / requestAnimationFrame
// ============================================================

struct TimerEntry {
    int id;
    uint32_t fireTime;   // SDL_GetTicks ベースの発火時刻
    bool interval;
    uint32_t delay;
    bool cancelled;
    JSValue callback;    // JS_DupValue で保持
};

static int g_timerNextId = 1;
static std::vector<TimerEntry> g_timers;
static uint32_t g_currentTime = 0;

// setTimeout(callback, delay) — isInterval フラグで setInterval と共用
static JSValue native_setTimeout_impl(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, bool isInterval) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return JS_ThrowInternalError(ctx, "setTimeout/setInterval requires a function argument");
    }
    uint32_t delay = 0;
    if (argc > 1) {
        int32_t d = 0;
        JS_ToInt32(ctx, &d, argv[1]);
        if (d > 0) delay = (uint32_t)d;
    }

    int id = g_timerNextId++;
    TimerEntry entry;
    entry.id = id;
    entry.fireTime = g_currentTime + delay;
    entry.interval = isInterval;
    entry.delay = delay;
    entry.cancelled = false;
    entry.callback = JS_DupValue(ctx, argv[0]);
    g_timers.push_back(entry);

    return JS_NewInt32(ctx, id);
}

static JSValue native_setTimeout(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    return native_setTimeout_impl(ctx, this_val, argc, argv, false);
}

static JSValue native_setInterval(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    return native_setTimeout_impl(ctx, this_val, argc, argv, true);
}

static JSValue native_clearTimeout(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_UNDEFINED;
    int32_t id = 0;
    JS_ToInt32(ctx, &id, argv[0]);
    for (auto &t : g_timers) {
        if (t.id == id) {
            t.cancelled = true;
            JS_FreeValue(ctx, t.callback);
            t.callback = JS_UNDEFINED;
            break;
        }
    }
    return JS_UNDEFINED;
}

// requestAnimationFrame(callback) => id
// RAF コールバックはグローバル __rafCallbacks 配列に格納
static JSValue native_requestAnimationFrame(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return JS_ThrowInternalError(ctx, "requestAnimationFrame requires a function argument");
    }
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue arr = JS_GetPropertyStr(ctx, global, "__rafCallbacks");

    JSValue lenVal = JS_GetPropertyStr(ctx, arr, "length");
    uint32_t len = 0;
    JS_ToUint32(ctx, &len, lenVal);
    JS_FreeValue(ctx, lenVal);

    JS_SetPropertyUint32(ctx, arr, len, JS_DupValue(ctx, argv[0]));
    JS_FreeValue(ctx, arr);
    JS_FreeValue(ctx, global);

    return JS_NewUint32(ctx, len + 1);
}

static JSValue native_cancelAnimationFrame(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)ctx; (void)this_val; (void)argc; (void)argv;
    return JS_UNDEFINED;
}

// performance.now()
static JSValue native_performance_now(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    return JS_NewFloat64(ctx, (double)SDL_GetTicks());
}

// window.resizeTo(w, h) の実体: SDL_Window をリサイズし GL viewport を更新する。
// JS から window.resizeTo() 経由で呼ばれる (sysinit.js でラップ)。
static JSValue native_windowResize(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_UNDEFINED;
    int32_t w = 0, h = 0;
    JS_ToInt32(ctx, &w, argv[0]);
    JS_ToInt32(ctx, &h, argv[1]);
    if (w <= 0 || h <= 0) return JS_UNDEFINED;

    App *app = App::getInstance();
    SDL_Window *win = app ? app->getWindow() : nullptr;
    if (!win) return JS_UNDEFINED;

    // 画面の論理サイズを変え、 ウィンドウもその大きさにする (ウィンドウマネージャが違う大きさに
    // したときは論理サイズのまま拡大縮小して出す。 screen.h)
    screen_set_logical_size(w, h);
    SDL_SetWindowSize(win, w, h);
#ifndef JSENGINE_RENDER_GPU
    glViewport(0, 0, w, h);
#endif
    return JS_UNDEFINED;
}

// ============================================================
// createImageBitmap(path) => ImageBitmap
// ImageBitmap: { width, height, data (ArrayBuffer, RGBA) }
// ============================================================

static JSValue native_createImageBitmap(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowInternalError(ctx, "createImageBitmap requires a path argument");
    const char *path = JS_ToCString(ctx, argv[0]);
    if (!path) return JS_EXCEPTION;
    std::string resolved = resolve_path(path);
    JS_FreeCString(ctx, path);

    // SDL_image で画像読み込み
    SDL_Surface *surface = IMG_Load(resolved.c_str());
    if (!surface) {
        return JS_ThrowInternalError(ctx, "Cannot load image: %s (%s)", resolved.c_str(), SDL_GetError());
    }

    // RGBA8888 に変換
    SDL_Surface *rgba = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(surface);
    if (!rgba) {
        return JS_ThrowInternalError(ctx, "Failed to convert image to RGBA: %s", SDL_GetError());
    }

    int w = rgba->w;
    int h = rgba->h;
    size_t dataSize = (size_t)w * h * 4;

    // ImageBitmap オブジェクト作成
    JSValue obj = JS_NewObject(ctx);

    JS_SetPropertyStr(ctx, obj, "width", JS_NewInt32(ctx, w));
    JS_SetPropertyStr(ctx, obj, "height", JS_NewInt32(ctx, h));

    // ピクセルデータをバッファにコピー
    uint8_t *buf = nullptr;
    if (rgba->pitch == w * 4) {
        JSValue ab = JS_NewArrayBufferCopy(ctx, (const uint8_t*)rgba->pixels, dataSize);
        JS_SetPropertyStr(ctx, obj, "data", ab);
    } else {
        // 行ごとにコピー
        buf = (uint8_t*)SDL_malloc(dataSize);
        for (int y = 0; y < h; y++) {
            memcpy(buf + y * w * 4,
                   (char*)rgba->pixels + y * rgba->pitch,
                   w * 4);
        }
        JSValue ab = JS_NewArrayBufferCopy(ctx, buf, dataSize);
        SDL_free(buf);
        JS_SetPropertyStr(ctx, obj, "data", ab);
    }

    SDL_DestroySurface(rgba);
    return obj;
}

// decodeImageBuffer(arrayBuffer) => { width, height, data (ArrayBuffer, RGBA) }
// メモリ上の PNG/JPEG データをデコードして RGBA ピクセルデータを返す
static JSValue native_decodeImageBuffer(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowInternalError(ctx, "decodeImageBuffer requires an ArrayBuffer argument");

    size_t bufSize = 0;
    uint8_t *bufData = JS_GetArrayBuffer(ctx, &bufSize, argv[0]);
    if (!bufData || bufSize == 0) {
        return JS_ThrowInternalError(ctx, "decodeImageBuffer: invalid ArrayBuffer");
    }

    // SDL_image でメモリから画像読み込み
    SDL_IOStream *io = SDL_IOFromConstMem(bufData, bufSize);
    if (!io) {
        return JS_ThrowInternalError(ctx, "decodeImageBuffer: SDL_IOFromConstMem failed");
    }
    SDL_Surface *surface = IMG_Load_IO(io, 1); // 1 = close IO
    if (!surface) {
        return JS_ThrowInternalError(ctx, "decodeImageBuffer: image decode failed: %s", SDL_GetError());
    }

    // RGBA8888 に変換
    SDL_Surface *rgba = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(surface);
    if (!rgba) {
        return JS_ThrowInternalError(ctx, "decodeImageBuffer: RGBA conversion failed");
    }

    int w = rgba->w;
    int h = rgba->h;
    size_t dataSize = (size_t)w * h * 4;

    JSValue obj = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, obj, "width", JS_NewInt32(ctx, w));
    JS_SetPropertyStr(ctx, obj, "height", JS_NewInt32(ctx, h));

    if (rgba->pitch == w * 4) {
        JS_SetPropertyStr(ctx, obj, "data", JS_NewArrayBufferCopy(ctx, (const uint8_t*)rgba->pixels, dataSize));
    } else {
        uint8_t *tmp = (uint8_t*)SDL_malloc(dataSize);
        for (int y = 0; y < h; y++) {
            memcpy(tmp + y * w * 4, (char*)rgba->pixels + y * rgba->pitch, w * 4);
        }
        JS_SetPropertyStr(ctx, obj, "data", JS_NewArrayBufferCopy(ctx, tmp, dataSize));
        SDL_free(tmp);
    }

    SDL_DestroySurface(rgba);
    return obj;
}

// decodeImageBufferAsync(arrayBuffer) => Promise<{ width, height, data }>
// 同期版 decodeImageBuffer と並存。 ワーカースレッドプールで並列デコードして
// Promise で返す。 GLTFLoader 等が複数画像を Promise.all で読む経路で効く。
static JSValue native_decodeImageBufferAsync(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowInternalError(ctx, "decodeImageBufferAsync requires an ArrayBuffer argument");
    size_t bufSize = 0;
    uint8_t *bufData = JS_GetArrayBuffer(ctx, &bufSize, argv[0]);
    if (!bufData || bufSize == 0) {
        return JS_ThrowInternalError(ctx, "decodeImageBufferAsync: invalid ArrayBuffer");
    }
    return jsengine::submit_decode_async(ctx, bufData, bufSize);
}

// ============================================================
// addEventListener / removeEventListener
// ============================================================
// イベントリスナーは QuickJS のグローバル隠しオブジェクト __eventListeners に格納
// __eventListeners[type] = [callback, callback, ...]

// addEventListener(type, callback)
static JSValue native_addEventListener(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_UNDEFINED;
    const char *type = JS_ToCString(ctx, argv[0]);
    if (!type) return JS_EXCEPTION;

    // callback が null/undefined の場合は無視（passive event detection 等）
    if (!JS_IsFunction(ctx, argv[1])) {
        JS_FreeCString(ctx, type);
        return JS_UNDEFINED;
    }

    // __eventListeners を取得（なければ作成）
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue listeners = JS_GetPropertyStr(ctx, global, "__eventListeners");
    if (JS_IsUndefined(listeners)) {
        JS_FreeValue(ctx, listeners);
        listeners = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, global, "__eventListeners", JS_DupValue(ctx, listeners));
    }

    // __eventListeners[type] を取得（なければ配列作成）
    JSValue arr = JS_GetPropertyStr(ctx, listeners, type);
    if (JS_IsUndefined(arr)) {
        JS_FreeValue(ctx, arr);
        arr = JS_NewArray(ctx);
        JS_SetPropertyStr(ctx, listeners, type, JS_DupValue(ctx, arr));
    }

    // 配列の末尾に callback を追加
    JSValue lenVal = JS_GetPropertyStr(ctx, arr, "length");
    uint32_t len = 0;
    JS_ToUint32(ctx, &len, lenVal);
    JS_FreeValue(ctx, lenVal);

    JS_SetPropertyUint32(ctx, arr, len, JS_DupValue(ctx, argv[1]));

    JS_FreeValue(ctx, arr);
    JS_FreeValue(ctx, listeners);
    JS_FreeValue(ctx, global);
    JS_FreeCString(ctx, type);
    return JS_UNDEFINED;
}

// removeEventListener(type, callback)
static JSValue native_removeEventListener(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_UNDEFINED;
    const char *type = JS_ToCString(ctx, argv[0]);
    if (!type) return JS_EXCEPTION;

    if (!JS_IsFunction(ctx, argv[1])) {
        JS_FreeCString(ctx, type);
        return JS_UNDEFINED;
    }

    JSValue global = JS_GetGlobalObject(ctx);
    JSValue listeners = JS_GetPropertyStr(ctx, global, "__eventListeners");
    if (JS_IsUndefined(listeners)) {
        JS_FreeValue(ctx, listeners);
        JS_FreeValue(ctx, global);
        JS_FreeCString(ctx, type);
        return JS_UNDEFINED;
    }

    JSValue arr = JS_GetPropertyStr(ctx, listeners, type);
    if (JS_IsUndefined(arr)) {
        JS_FreeValue(ctx, arr);
        JS_FreeValue(ctx, listeners);
        JS_FreeValue(ctx, global);
        JS_FreeCString(ctx, type);
        return JS_UNDEFINED;
    }

    JSValue lenVal = JS_GetPropertyStr(ctx, arr, "length");
    uint32_t len = 0;
    JS_ToUint32(ctx, &len, lenVal);
    JS_FreeValue(ctx, lenVal);

    for (uint32_t i = 0; i < len; i++) {
        JSValue elem = JS_GetPropertyUint32(ctx, arr, i);
        // QuickJS では関数の同一性を比較（同じ JSValue かどうか）
        // JS_StrictEq は QuickJS にないので、JS_VALUE_GET_PTR で比較
        // ただし QuickJS の公開 API では直接比較が難しいため、
        // JS 側で === を使って比較する
        // ここでは簡易的に JS_Eval で比較
        bool match = false;
        {
            // argv[1] と elem を === で比較
            JSValue args[2] = { argv[1], elem };
            JSValue cmpFunc = JS_Eval(ctx,
                "(function(a,b){return a===b;})", 30, "<cmp>", JS_EVAL_TYPE_GLOBAL);
            if (!JS_IsException(cmpFunc)) {
                JSValue result = JS_Call(ctx, cmpFunc, JS_UNDEFINED, 2, args);
                if (!JS_IsException(result)) {
                    match = JS_ToBool(ctx, result) != 0;
                }
                JS_FreeValue(ctx, result);
            }
            JS_FreeValue(ctx, cmpFunc);
        }
        JS_FreeValue(ctx, elem);

        if (match) {
            // 配列要素を削除（後ろを詰める）
            for (uint32_t j = i; j < len - 1; j++) {
                JSValue next = JS_GetPropertyUint32(ctx, arr, j + 1);
                JS_SetPropertyUint32(ctx, arr, j, next);
            }
            {
                JSAtom atom = JS_NewAtomUInt32(ctx, (uint32_t)(len - 1));
                JS_DeleteProperty(ctx, arr, atom, 0);
                JS_FreeAtom(ctx, atom);
            }
            // length を更新
            JS_SetPropertyStr(ctx, arr, "length", JS_NewUint32(ctx, len - 1));
            break;
        }
    }

    JS_FreeValue(ctx, arr);
    JS_FreeValue(ctx, listeners);
    JS_FreeValue(ctx, global);
    JS_FreeCString(ctx, type);
    return JS_UNDEFINED;
}

// ============================================================
// SDL_Keycode → ブラウザ key 文字列変換
// ============================================================

static const char* sdl_keycode_to_js_key(SDL_Keycode key) {
    // 特殊キー
    switch (key) {
    case SDLK_RETURN:       return "Enter";
    case SDLK_ESCAPE:       return "Escape";
    case SDLK_BACKSPACE:    return "Backspace";
    case SDLK_TAB:          return "Tab";
    case SDLK_SPACE:        return " ";
    case SDLK_DELETE:       return "Delete";
    case SDLK_INSERT:       return "Insert";
    case SDLK_HOME:         return "Home";
    case SDLK_END:          return "End";
    case SDLK_PAGEUP:       return "PageUp";
    case SDLK_PAGEDOWN:     return "PageDown";
    case SDLK_LEFT:         return "ArrowLeft";
    case SDLK_RIGHT:        return "ArrowRight";
    case SDLK_UP:           return "ArrowUp";
    case SDLK_DOWN:         return "ArrowDown";
    case SDLK_CAPSLOCK:     return "CapsLock";
    case SDLK_LSHIFT:       return "Shift";
    case SDLK_RSHIFT:       return "Shift";
    case SDLK_LCTRL:        return "Control";
    case SDLK_RCTRL:        return "Control";
    case SDLK_LALT:         return "Alt";
    case SDLK_RALT:         return "Alt";
    case SDLK_LGUI:         return "Meta";
    case SDLK_RGUI:         return "Meta";
    case SDLK_F1:           return "F1";
    case SDLK_F2:           return "F2";
    case SDLK_F3:           return "F3";
    case SDLK_F4:           return "F4";
    case SDLK_F5:           return "F5";
    case SDLK_F6:           return "F6";
    case SDLK_F7:           return "F7";
    case SDLK_F8:           return "F8";
    case SDLK_F9:           return "F9";
    case SDLK_F10:          return "F10";
    case SDLK_F11:          return "F11";
    case SDLK_F12:          return "F12";
    default:
        break;
    }
    // 通常文字キーは SDL_GetKeyName で取得
    return nullptr;
}

static const char* sdl_scancode_to_js_code(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_A: return "KeyA";
    case SDL_SCANCODE_B: return "KeyB";
    case SDL_SCANCODE_C: return "KeyC";
    case SDL_SCANCODE_D: return "KeyD";
    case SDL_SCANCODE_E: return "KeyE";
    case SDL_SCANCODE_F: return "KeyF";
    case SDL_SCANCODE_G: return "KeyG";
    case SDL_SCANCODE_H: return "KeyH";
    case SDL_SCANCODE_I: return "KeyI";
    case SDL_SCANCODE_J: return "KeyJ";
    case SDL_SCANCODE_K: return "KeyK";
    case SDL_SCANCODE_L: return "KeyL";
    case SDL_SCANCODE_M: return "KeyM";
    case SDL_SCANCODE_N: return "KeyN";
    case SDL_SCANCODE_O: return "KeyO";
    case SDL_SCANCODE_P: return "KeyP";
    case SDL_SCANCODE_Q: return "KeyQ";
    case SDL_SCANCODE_R: return "KeyR";
    case SDL_SCANCODE_S: return "KeyS";
    case SDL_SCANCODE_T: return "KeyT";
    case SDL_SCANCODE_U: return "KeyU";
    case SDL_SCANCODE_V: return "KeyV";
    case SDL_SCANCODE_W: return "KeyW";
    case SDL_SCANCODE_X: return "KeyX";
    case SDL_SCANCODE_Y: return "KeyY";
    case SDL_SCANCODE_Z: return "KeyZ";
    case SDL_SCANCODE_0: return "Digit0";
    case SDL_SCANCODE_1: return "Digit1";
    case SDL_SCANCODE_2: return "Digit2";
    case SDL_SCANCODE_3: return "Digit3";
    case SDL_SCANCODE_4: return "Digit4";
    case SDL_SCANCODE_5: return "Digit5";
    case SDL_SCANCODE_6: return "Digit6";
    case SDL_SCANCODE_7: return "Digit7";
    case SDL_SCANCODE_8: return "Digit8";
    case SDL_SCANCODE_9: return "Digit9";
    case SDL_SCANCODE_RETURN:    return "Enter";
    case SDL_SCANCODE_ESCAPE:    return "Escape";
    case SDL_SCANCODE_BACKSPACE: return "Backspace";
    case SDL_SCANCODE_TAB:       return "Tab";
    case SDL_SCANCODE_SPACE:     return "Space";
    case SDL_SCANCODE_MINUS:     return "Minus";
    case SDL_SCANCODE_EQUALS:    return "Equal";
    case SDL_SCANCODE_LEFTBRACKET:  return "BracketLeft";
    case SDL_SCANCODE_RIGHTBRACKET: return "BracketRight";
    case SDL_SCANCODE_BACKSLASH: return "Backslash";
    case SDL_SCANCODE_SEMICOLON: return "Semicolon";
    case SDL_SCANCODE_APOSTROPHE: return "Quote";
    case SDL_SCANCODE_GRAVE:     return "Backquote";
    case SDL_SCANCODE_COMMA:     return "Comma";
    case SDL_SCANCODE_PERIOD:    return "Period";
    case SDL_SCANCODE_SLASH:     return "Slash";
    case SDL_SCANCODE_CAPSLOCK:  return "CapsLock";
    case SDL_SCANCODE_F1:  return "F1";
    case SDL_SCANCODE_F2:  return "F2";
    case SDL_SCANCODE_F3:  return "F3";
    case SDL_SCANCODE_F4:  return "F4";
    case SDL_SCANCODE_F5:  return "F5";
    case SDL_SCANCODE_F6:  return "F6";
    case SDL_SCANCODE_F7:  return "F7";
    case SDL_SCANCODE_F8:  return "F8";
    case SDL_SCANCODE_F9:  return "F9";
    case SDL_SCANCODE_F10: return "F10";
    case SDL_SCANCODE_F11: return "F11";
    case SDL_SCANCODE_F12: return "F12";
    case SDL_SCANCODE_INSERT:    return "Insert";
    case SDL_SCANCODE_HOME:      return "Home";
    case SDL_SCANCODE_PAGEUP:    return "PageUp";
    case SDL_SCANCODE_DELETE:    return "Delete";
    case SDL_SCANCODE_END:       return "End";
    case SDL_SCANCODE_PAGEDOWN:  return "PageDown";
    case SDL_SCANCODE_RIGHT:     return "ArrowRight";
    case SDL_SCANCODE_LEFT:      return "ArrowLeft";
    case SDL_SCANCODE_DOWN:      return "ArrowDown";
    case SDL_SCANCODE_UP:        return "ArrowUp";
    case SDL_SCANCODE_LCTRL:     return "ControlLeft";
    case SDL_SCANCODE_LSHIFT:    return "ShiftLeft";
    case SDL_SCANCODE_LALT:      return "AltLeft";
    case SDL_SCANCODE_LGUI:      return "MetaLeft";
    case SDL_SCANCODE_RCTRL:     return "ControlRight";
    case SDL_SCANCODE_RSHIFT:    return "ShiftRight";
    case SDL_SCANCODE_RALT:      return "AltRight";
    case SDL_SCANCODE_RGUI:      return "MetaRight";
    default:
        break;
    }
    return SDL_GetScancodeName(sc);
}

// ============================================================
// File System Access API (同期版)
// ============================================================

// --- ユーティリティ: options から create フラグ取得 ---
static bool get_create_option(JSContext *ctx, JSValueConst opt) {
    if (JS_IsObject(opt)) {
        JSValue val = JS_GetPropertyStr(ctx, opt, "create");
        bool create = JS_ToBool(ctx, val) != 0;
        JS_FreeValue(ctx, val);
        return create;
    }
    return false;
}

// --- ユーティリティ: ファイル名抽出 ---
static const char* extract_filename(const char *path) {
    const char *name = path;
    const char *p = path;
    while (*p) {
        if (*p == '/' || *p == '\\') name = p + 1;
        p++;
    }
    return name;
}

// --- ヘルパー: オブジェクトの _path プロパティを取得 ---
// 呼び出し側で JS_FreeCString すること
static const char* get_path_from_this(JSContext *ctx, JSValueConst this_val) {
    JSValue pathVal = JS_GetPropertyStr(ctx, this_val, "_path");
    const char *path = JS_ToCString(ctx, pathVal);
    JS_FreeValue(ctx, pathVal);
    return path;
}

// --- FileSystemFileHandle ---
static JSValue push_file_handle(JSContext *ctx, const char *path);
static JSValue push_directory_handle(JSContext *ctx, const char *path);

// getFile() => { name, size, text(), arrayBuffer() }
static JSValue filehandle_getFile(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const char *path = get_path_from_this(ctx, this_val);
    if (!path) return JS_EXCEPTION;

    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE) {
        JSValue err = JS_ThrowInternalError(ctx, "File not found: %s", path);
        JS_FreeCString(ctx, path);
        return err;
    }

    const char *name = extract_filename(path);

    JSValue obj = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, obj, "name", JS_NewString(ctx, name));
    JS_SetPropertyStr(ctx, obj, "size", JS_NewFloat64(ctx, (double)info.size));
    JS_SetPropertyStr(ctx, obj, "type", JS_NewString(ctx, ""));
    JS_SetPropertyStr(ctx, obj, "_path", JS_NewString(ctx, path));
    JS_FreeCString(ctx, path);

    // text() メソッド
    JS_SetPropertyStr(ctx, obj, "text",
        JS_NewCFunction(ctx, [](JSContext *c, JSValueConst tv, int, JSValueConst *) -> JSValue {
            const char *p = get_path_from_this(c, tv);
            if (!p) return JS_EXCEPTION;
            size_t sz = 0;
            void *data = SDL_LoadFile(p, &sz);
            if (!data) {
                JSValue err = JS_ThrowInternalError(c, "Cannot read file: %s", p);
                JS_FreeCString(c, p);
                return err;
            }
            JSValue s = JS_NewStringLen(c, (const char*)data, sz);
            SDL_free(data);
            JS_FreeCString(c, p);
            return s;
        }, "text", 0));

    // arrayBuffer() メソッド
    JS_SetPropertyStr(ctx, obj, "arrayBuffer",
        JS_NewCFunction(ctx, [](JSContext *c, JSValueConst tv, int, JSValueConst *) -> JSValue {
            const char *p = get_path_from_this(c, tv);
            if (!p) return JS_EXCEPTION;
            size_t sz = 0;
            void *data = SDL_LoadFile(p, &sz);
            if (!data) {
                JSValue err = JS_ThrowInternalError(c, "Cannot read file: %s", p);
                JS_FreeCString(c, p);
                return err;
            }
            JSValue ab = JS_NewArrayBufferCopy(c, (const uint8_t*)data, sz);
            SDL_free(data);
            JS_FreeCString(c, p);
            return ab;
        }, "arrayBuffer", 0));

    return obj;
}

// createWritable() => { _chunks: [], write(data), close() }
static JSValue filehandle_createWritable(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const char *path = get_path_from_this(ctx, this_val);
    if (!path) return JS_EXCEPTION;

    JSValue obj = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, obj, "_path", JS_NewString(ctx, path));
    JS_FreeCString(ctx, path);

    // _chunks 配列
    JS_SetPropertyStr(ctx, obj, "_chunks", JS_NewArray(ctx));

    // write(data) — 文字列またはバッファを _chunks に追加
    JS_SetPropertyStr(ctx, obj, "write",
        JS_NewCFunction(ctx, [](JSContext *c, JSValueConst tv, int ac, JSValueConst *av) -> JSValue {
            if (ac < 1) return JS_UNDEFINED;
            JSValue chunks = JS_GetPropertyStr(c, tv, "_chunks");
            JSValue lenVal = JS_GetPropertyStr(c, chunks, "length");
            uint32_t len = 0;
            JS_ToUint32(c, &len, lenVal);
            JS_FreeValue(c, lenVal);
            JS_SetPropertyUint32(c, chunks, len, JS_DupValue(c, av[0]));
            JS_FreeValue(c, chunks);
            return JS_UNDEFINED;
        }, "write", 1));

    // close() — _chunks を結合してファイルに書き出す
    JS_SetPropertyStr(ctx, obj, "close",
        JS_NewCFunction(ctx, [](JSContext *c, JSValueConst tv, int, JSValueConst *) -> JSValue {
            JSValue pathVal = JS_GetPropertyStr(c, tv, "_path");
            const char *p = JS_ToCString(c, pathVal);
            JS_FreeValue(c, pathVal);
            if (!p) return JS_EXCEPTION;

            JSValue chunks = JS_GetPropertyStr(c, tv, "_chunks");
            JSValue lenVal = JS_GetPropertyStr(c, chunks, "length");
            uint32_t len = 0;
            JS_ToUint32(c, &len, lenVal);
            JS_FreeValue(c, lenVal);

            // 全チャンクのサイズを計算
            size_t total = 0;
            for (uint32_t i = 0; i < len; i++) {
                JSValue chunk = JS_GetPropertyUint32(c, chunks, i);
                size_t sz = 0;
                uint8_t *buf = JS_GetArrayBuffer(c, &sz, chunk);
                if (!buf) JS_FreeValue(c, JS_GetException(c));   // 文字列のチャンク (例外を残さない)
                if (buf) {
                    total += sz;
                } else {
                    const char *s = JS_ToCString(c, chunk);
                    if (s) {
                        total += strlen(s);
                        JS_FreeCString(c, s);
                    }
                }
                JS_FreeValue(c, chunk);
            }

            // バッファに結合
            char *buf = (char*)SDL_malloc(total);
            if (!buf) {
                JS_FreeValue(c, chunks);
                JS_FreeCString(c, p);
                return JS_ThrowInternalError(c, "Out of memory");
            }
            size_t offset = 0;
            for (uint32_t i = 0; i < len; i++) {
                JSValue chunk = JS_GetPropertyUint32(c, chunks, i);
                size_t sz = 0;
                uint8_t *abuf = JS_GetArrayBuffer(c, &sz, chunk);
                if (!abuf) JS_FreeValue(c, JS_GetException(c));
                if (abuf) {
                    memcpy(buf + offset, abuf, sz);
                    offset += sz;
                } else {
                    const char *s = JS_ToCString(c, chunk);
                    if (s) {
                        size_t slen = strlen(s);
                        memcpy(buf + offset, s, slen);
                        offset += slen;
                        JS_FreeCString(c, s);
                    }
                }
                JS_FreeValue(c, chunk);
            }

            bool ok = SDL_SaveFile(p, buf, total);
            SDL_free(buf);
            JS_FreeValue(c, chunks);

            if (!ok) {
                JSValue err = JS_ThrowInternalError(c, "Failed to write file: %s", p);
                JS_FreeCString(c, p);
                return err;
            }
            JS_FreeCString(c, p);
            return JS_UNDEFINED;
        }, "close", 0));

    return obj;
}

static JSValue push_file_handle(JSContext *ctx, const char *path) {
    JSValue obj = JS_NewObject(ctx);

    JS_SetPropertyStr(ctx, obj, "_path", JS_NewString(ctx, path));
    JS_SetPropertyStr(ctx, obj, "kind", JS_NewString(ctx, "file"));

    const char *name = extract_filename(path);
    JS_SetPropertyStr(ctx, obj, "name", JS_NewString(ctx, name));

    JS_SetPropertyStr(ctx, obj, "getFile", JS_NewCFunction(ctx, filehandle_getFile, "getFile", 0));
    JS_SetPropertyStr(ctx, obj, "createWritable", JS_NewCFunction(ctx, filehandle_createWritable, "createWritable", 0));

    return obj;
}

// --- FileSystemDirectoryHandle ---

// entries() で使うコールバック用コンテキスト
struct EnumCtx {
    JSContext *ctx;
    JSValue arr;
    uint32_t count;
    const char *dirname;
};

static SDL_EnumerationResult dir_enum_callback(void *userdata, const char *dirname, const char *fname) {
    EnumCtx *ec = (EnumCtx*)userdata;
    JSContext *ctx = ec->ctx;

    // エントリ配列 [name, handle]
    JSValue entry = JS_NewArray(ctx);
    JS_SetPropertyUint32(ctx, entry, 0, JS_NewString(ctx, fname));

    // フルパス構築
    size_t len = strlen(dirname) + strlen(fname) + 2;
    char *fullpath = (char*)SDL_malloc(len);
    snprintf(fullpath, len, "%s/%s", dirname, fname);

    SDL_PathInfo info;
    if (SDL_GetPathInfo(fullpath, &info) && info.type == SDL_PATHTYPE_DIRECTORY) {
        JS_SetPropertyUint32(ctx, entry, 1, push_directory_handle(ctx, fullpath));
    } else {
        JS_SetPropertyUint32(ctx, entry, 1, push_file_handle(ctx, fullpath));
    }
    SDL_free(fullpath);

    // 外側の配列に追加
    JS_SetPropertyUint32(ctx, ec->arr, ec->count, entry);
    ec->count++;

    return SDL_ENUM_CONTINUE;
}

static JSValue dirhandle_entries(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const char *path = get_path_from_this(ctx, this_val);
    if (!path) return JS_EXCEPTION;

    JSValue arr = JS_NewArray(ctx);
    EnumCtx ec = { ctx, arr, 0, path };
    SDL_EnumerateDirectory(path, dir_enum_callback, &ec);
    JS_FreeCString(ctx, path);
    return arr;
}

// getFileHandle(name, options)
static JSValue dirhandle_getFileHandle(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const char *dir = get_path_from_this(ctx, this_val);
    if (!dir) return JS_EXCEPTION;
    if (argc < 1) {
        JS_FreeCString(ctx, dir);
        return JS_ThrowInternalError(ctx, "getFileHandle requires a name argument");
    }

    const char *name = JS_ToCString(ctx, argv[0]);
    if (!name) { JS_FreeCString(ctx, dir); return JS_EXCEPTION; }
    bool create = (argc > 1) ? get_create_option(ctx, argv[1]) : false;

    size_t len = strlen(dir) + strlen(name) + 2;
    char *fullpath = (char*)SDL_malloc(len);
    snprintf(fullpath, len, "%s/%s", dir, name);

    SDL_PathInfo info;
    if (!SDL_GetPathInfo(fullpath, &info) || info.type == SDL_PATHTYPE_NONE) {
        if (create) {
            SDL_SaveFile(fullpath, "", 0);
        } else {
            JSValue err = JS_ThrowInternalError(ctx, "File not found: %s/%s", dir, name);
            SDL_free(fullpath);
            JS_FreeCString(ctx, name);
            JS_FreeCString(ctx, dir);
            return err;
        }
    }

    JSValue handle = push_file_handle(ctx, fullpath);
    SDL_free(fullpath);
    JS_FreeCString(ctx, name);
    JS_FreeCString(ctx, dir);
    return handle;
}

// getDirectoryHandle(name, options)
static JSValue dirhandle_getDirectoryHandle(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const char *dir = get_path_from_this(ctx, this_val);
    if (!dir) return JS_EXCEPTION;
    if (argc < 1) {
        JS_FreeCString(ctx, dir);
        return JS_ThrowInternalError(ctx, "getDirectoryHandle requires a name argument");
    }

    const char *name = JS_ToCString(ctx, argv[0]);
    if (!name) { JS_FreeCString(ctx, dir); return JS_EXCEPTION; }
    bool create = (argc > 1) ? get_create_option(ctx, argv[1]) : false;

    size_t len = strlen(dir) + strlen(name) + 2;
    char *fullpath = (char*)SDL_malloc(len);
    snprintf(fullpath, len, "%s/%s", dir, name);

    SDL_PathInfo info;
    if (!SDL_GetPathInfo(fullpath, &info) || info.type != SDL_PATHTYPE_DIRECTORY) {
        if (create) {
            SDL_CreateDirectory(fullpath);
        } else {
            JSValue err = JS_ThrowInternalError(ctx, "Directory not found: %s/%s", dir, name);
            SDL_free(fullpath);
            JS_FreeCString(ctx, name);
            JS_FreeCString(ctx, dir);
            return err;
        }
    }

    JSValue handle = push_directory_handle(ctx, fullpath);
    SDL_free(fullpath);
    JS_FreeCString(ctx, name);
    JS_FreeCString(ctx, dir);
    return handle;
}

// removeEntry(name, options)
static JSValue dirhandle_removeEntry(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const char *dir = get_path_from_this(ctx, this_val);
    if (!dir) return JS_EXCEPTION;
    if (argc < 1) {
        JS_FreeCString(ctx, dir);
        return JS_ThrowInternalError(ctx, "removeEntry requires a name argument");
    }

    const char *name = JS_ToCString(ctx, argv[0]);
    if (!name) { JS_FreeCString(ctx, dir); return JS_EXCEPTION; }

    size_t len = strlen(dir) + strlen(name) + 2;
    char *fullpath = (char*)SDL_malloc(len);
    snprintf(fullpath, len, "%s/%s", dir, name);

    if (!SDL_RemovePath(fullpath)) {
        JSValue err = JS_ThrowInternalError(ctx, "Failed to remove: %s/%s", dir, name);
        SDL_free(fullpath);
        JS_FreeCString(ctx, name);
        JS_FreeCString(ctx, dir);
        return err;
    }
    SDL_free(fullpath);
    JS_FreeCString(ctx, name);
    JS_FreeCString(ctx, dir);
    return JS_UNDEFINED;
}

static JSValue push_directory_handle(JSContext *ctx, const char *path) {
    JSValue obj = JS_NewObject(ctx);

    JS_SetPropertyStr(ctx, obj, "_path", JS_NewString(ctx, path));
    JS_SetPropertyStr(ctx, obj, "kind", JS_NewString(ctx, "directory"));

    const char *name = extract_filename(path);
    JS_SetPropertyStr(ctx, obj, "name", JS_NewString(ctx, name));

    JS_SetPropertyStr(ctx, obj, "entries", JS_NewCFunction(ctx, dirhandle_entries, "entries", 0));
    JS_SetPropertyStr(ctx, obj, "getFileHandle", JS_NewCFunction(ctx, dirhandle_getFileHandle, "getFileHandle", 2));
    JS_SetPropertyStr(ctx, obj, "getDirectoryHandle", JS_NewCFunction(ctx, dirhandle_getDirectoryHandle, "getDirectoryHandle", 2));
    JS_SetPropertyStr(ctx, obj, "removeEntry", JS_NewCFunction(ctx, dirhandle_removeEntry, "removeEntry", 2));

    return obj;
}

// --- グローバル fs オブジェクト ---

// fs.getFileHandle(path, options)
static JSValue fs_getFileHandle(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowInternalError(ctx, "getFileHandle requires a path argument");
    const char *pathStr = JS_ToCString(ctx, argv[0]);
    if (!pathStr) return JS_EXCEPTION;
    std::string rpath = resolve_path(pathStr);
    JS_FreeCString(ctx, pathStr);
    bool create = (argc > 1) ? get_create_option(ctx, argv[1]) : false;

    SDL_PathInfo info;
    if (!SDL_GetPathInfo(rpath.c_str(), &info) || info.type == SDL_PATHTYPE_NONE) {
        if (create) {
            SDL_SaveFile(rpath.c_str(), "", 0);
        } else {
            return JS_ThrowInternalError(ctx, "File not found: %s", rpath.c_str());
        }
    }
    return push_file_handle(ctx, rpath.c_str());
}

// fs.getDirectoryHandle(path, options)
static JSValue fs_getDirectoryHandle(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowInternalError(ctx, "getDirectoryHandle requires a path argument");
    const char *pathStr = JS_ToCString(ctx, argv[0]);
    if (!pathStr) return JS_EXCEPTION;
    std::string rpath = resolve_path(pathStr);
    JS_FreeCString(ctx, pathStr);
    bool create = (argc > 1) ? get_create_option(ctx, argv[1]) : false;

    SDL_PathInfo info;
    if (!SDL_GetPathInfo(rpath.c_str(), &info) || info.type != SDL_PATHTYPE_DIRECTORY) {
        if (create) {
            SDL_CreateDirectory(rpath.c_str());
        } else {
            return JS_ThrowInternalError(ctx, "Directory not found: %s", rpath.c_str());
        }
    }
    return push_directory_handle(ctx, rpath.c_str());
}

// fs.exists(path) => boolean
static JSValue fs_exists(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_FALSE;
    const char *pathStr = JS_ToCString(ctx, argv[0]);
    if (!pathStr) return JS_EXCEPTION;
    std::string rpath = resolve_path(pathStr);
    JS_FreeCString(ctx, pathStr);
    SDL_PathInfo info;
    return JS_NewBool(ctx, SDL_GetPathInfo(rpath.c_str(), &info) && info.type != SDL_PATHTYPE_NONE);
}

// fs.stat(path) => { type, size, createTime, modifyTime, accessTime } | null
static JSValue fs_stat(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_NULL;
    const char *pathStr = JS_ToCString(ctx, argv[0]);
    if (!pathStr) return JS_EXCEPTION;
    std::string rpath = resolve_path(pathStr);
    JS_FreeCString(ctx, pathStr);
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(rpath.c_str(), &info) || info.type == SDL_PATHTYPE_NONE) {
        return JS_NULL;
    }
    JSValue obj = JS_NewObject(ctx);
    const char *typeStr = "other";
    if (info.type == SDL_PATHTYPE_FILE) typeStr = "file";
    else if (info.type == SDL_PATHTYPE_DIRECTORY) typeStr = "directory";
    JS_SetPropertyStr(ctx, obj, "type", JS_NewString(ctx, typeStr));
    JS_SetPropertyStr(ctx, obj, "size", JS_NewFloat64(ctx, (double)info.size));
    JS_SetPropertyStr(ctx, obj, "createTime", JS_NewFloat64(ctx, (double)info.create_time));
    JS_SetPropertyStr(ctx, obj, "modifyTime", JS_NewFloat64(ctx, (double)info.modify_time));
    JS_SetPropertyStr(ctx, obj, "accessTime", JS_NewFloat64(ctx, (double)info.access_time));
    return obj;
}

// fs.mkdir(path)
static JSValue fs_mkdir(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowInternalError(ctx, "mkdir requires a path argument");
    const char *pathStr = JS_ToCString(ctx, argv[0]);
    if (!pathStr) return JS_EXCEPTION;
    std::string rpath = resolve_path(pathStr);
    JS_FreeCString(ctx, pathStr);
    if (!SDL_CreateDirectory(rpath.c_str())) {
        return JS_ThrowInternalError(ctx, "Failed to create directory: %s", rpath.c_str());
    }
    return JS_UNDEFINED;
}

// fs.remove(path)
static JSValue fs_remove(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowInternalError(ctx, "remove requires a path argument");
    const char *pathStr = JS_ToCString(ctx, argv[0]);
    if (!pathStr) return JS_EXCEPTION;
    std::string rpath = resolve_path(pathStr);
    JS_FreeCString(ctx, pathStr);
    if (!SDL_RemovePath(rpath.c_str())) {
        return JS_ThrowInternalError(ctx, "Failed to remove: %s", rpath.c_str());
    }
    return JS_UNDEFINED;
}

// fs.rename(oldPath, newPath)
static JSValue fs_rename(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_ThrowInternalError(ctx, "rename requires oldPath and newPath arguments");
    const char *oldStr = JS_ToCString(ctx, argv[0]);
    const char *newStr = JS_ToCString(ctx, argv[1]);
    if (!oldStr || !newStr) {
        if (oldStr) JS_FreeCString(ctx, oldStr);
        if (newStr) JS_FreeCString(ctx, newStr);
        return JS_EXCEPTION;
    }
    std::string rold = resolve_path(oldStr);
    std::string rnew = resolve_path(newStr);
    JS_FreeCString(ctx, oldStr);
    JS_FreeCString(ctx, newStr);
    if (!SDL_RenamePath(rold.c_str(), rnew.c_str())) {
        return JS_ThrowInternalError(ctx, "Failed to rename: %s -> %s", rold.c_str(), rnew.c_str());
    }
    return JS_UNDEFINED;
}

// fs.readText(path) => string
static JSValue fs_readText(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowInternalError(ctx, "readText requires a path argument");
    const char *pathStr = JS_ToCString(ctx, argv[0]);
    if (!pathStr) return JS_EXCEPTION;
    std::string rpath = resolve_path(pathStr);
    JS_FreeCString(ctx, pathStr);
    size_t sz = 0;
    void *data = SDL_LoadFile(rpath.c_str(), &sz);
    if (!data) return JS_ThrowInternalError(ctx, "Cannot read file: %s", rpath.c_str());
    JSValue s = JS_NewStringLen(ctx, (const char*)data, sz);
    SDL_free(data);
    return s;
}

// fs.readBinary(path) => ArrayBuffer
static JSValue fs_readBinary(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowInternalError(ctx, "readBinary requires a path argument");
    const char *pathStr = JS_ToCString(ctx, argv[0]);
    if (!pathStr) return JS_EXCEPTION;
    std::string rpath = resolve_path(pathStr);
    JS_FreeCString(ctx, pathStr);
    size_t sz = 0;
    void *data = SDL_LoadFile(rpath.c_str(), &sz);
    if (!data) return JS_ThrowInternalError(ctx, "Cannot read file: %s", rpath.c_str());
    JSValue ab = JS_NewArrayBufferCopy(ctx, (const uint8_t*)data, sz);
    SDL_free(data);
    return ab;
}

// fs.writeText(path, text)
static JSValue fs_writeText(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_ThrowInternalError(ctx, "writeText requires path and text arguments");
    const char *pathStr = JS_ToCString(ctx, argv[0]);
    if (!pathStr) return JS_EXCEPTION;
    std::string rpath = resolve_path(pathStr);
    JS_FreeCString(ctx, pathStr);
    size_t len = 0;
    const char *text = JS_ToCStringLen(ctx, &len, argv[1]);
    if (!text) return JS_EXCEPTION;
    bool ok = SDL_SaveFile(rpath.c_str(), text, len);
    JS_FreeCString(ctx, text);
    if (!ok) {
        return JS_ThrowInternalError(ctx, "Failed to write file: %s", rpath.c_str());
    }
    return JS_UNDEFINED;
}

// fs.writeBinary(path, ArrayBuffer | TypedArray)
// REPL / agent からの screenshot ダンプ / 生データ書き出し用。
static JSValue fs_writeBinary(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_ThrowInternalError(ctx, "writeBinary requires path and buffer arguments");
    const char *pathStr = JS_ToCString(ctx, argv[0]);
    if (!pathStr) return JS_EXCEPTION;
    std::string rpath = resolve_path(pathStr);
    JS_FreeCString(ctx, pathStr);

    // ArrayBuffer / TypedArray のどちらでも受け付ける。 TypedArray は offset/length を尊重。
    size_t sz = 0;
    uint8_t *ptr = JS_GetArrayBuffer(ctx, &sz, argv[1]);
    std::vector<uint8_t> typedCopy;
    if (!ptr) {
        JS_FreeValue(ctx, JS_GetException(ctx));   // ArrayBuffer でない (例外を残さない)
        size_t offset = 0, byteLen = 0;
        JSValue ab = JS_GetTypedArrayBuffer(ctx, argv[1], &offset, &byteLen, nullptr);
        if (!JS_IsException(ab) && !JS_IsUndefined(ab)) {
            size_t abSz = 0;
            uint8_t *abPtr = JS_GetArrayBuffer(ctx, &abSz, ab);
            if (abPtr) {
                ptr = abPtr + offset;
                sz = byteLen;
            }
            JS_FreeValue(ctx, ab);
        } else {
            JS_FreeValue(ctx, JS_GetException(ctx));
        }
    }
    if (!ptr) return JS_ThrowTypeError(ctx, "writeBinary: argument must be ArrayBuffer or TypedArray");
    bool ok = SDL_SaveFile(rpath.c_str(), ptr, sz);
    if (!ok) {
        return JS_ThrowInternalError(ctx, "Failed to write file: %s", rpath.c_str());
    }
    return JS_UNDEFINED;
}

// ============================================================
// fs.showOpenFileDialog(filters?) => Promise<string|null>
//
// SDL_ShowOpenFileDialog によるネイティブの「ファイルを開く」ダイアログ。
// filters は [{ name: "PSD ファイル", pattern: "psd" }, ...] (pattern は
// SDL_DialogFileFilter 形式 = 拡張子を ';' 区切り、"*" で全ファイル)。
// 選択されたら絶対パス、キャンセル/エラーなら null で resolve する。
//
// SDL のコールバックは別スレッドから呼ばれる可能性があるため、結果は
// mutex 付きの slot に置き、メインスレッドの JsEngine::update 冒頭で
// drainFileDialog() が Promise を resolve する (repl の drain と同じ方式)。
// 同時に開けるダイアログは 1 つ。
// ============================================================
static std::mutex g_fileDialogMutex;
static bool g_fileDialogPending = false;   // ダイアログ表示中 (resolve 未了)
static bool g_fileDialogReady = false;     // コールバック済み・resolve 待ち
static std::string g_fileDialogResult;     // 選択されたパス (空 = キャンセル)
static JSValue g_fileDialogResolve = JS_UNDEFINED;
// SDL_DialogFileFilter はコールバックが呼ばれるまで生存が必要なので static 保持
static std::vector<SDL_DialogFileFilter> g_fileDialogFilters;
static std::vector<std::string> g_fileDialogFilterStrs;

static void file_dialog_callback(void *userdata, const char * const *filelist, int filter) {
    (void)userdata; (void)filter;
    std::lock_guard<std::mutex> lock(g_fileDialogMutex);
    if (!filelist) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "showOpenFileDialog error: %s", SDL_GetError());
        g_fileDialogResult.clear();
    } else if (filelist[0]) {
        g_fileDialogResult = filelist[0];
    } else {
        g_fileDialogResult.clear();   // キャンセル
    }
    g_fileDialogReady = true;
}

static JSValue fs_showOpenFileDialog(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (g_fileDialogPending) {
        return JS_ThrowInternalError(ctx, "showOpenFileDialog: dialog already open");
    }

    // filters 引数のパース
    g_fileDialogFilters.clear();
    g_fileDialogFilterStrs.clear();
    if (argc >= 1 && JS_IsArray(argv[0])) {
        JSValue lenv = JS_GetPropertyStr(ctx, argv[0], "length");
        uint32_t len = 0;
        JS_ToUint32(ctx, &len, lenv);
        JS_FreeValue(ctx, lenv);
        // 文字列の再配置で c_str() が無効化しないよう先に確保
        g_fileDialogFilterStrs.reserve((size_t)len * 2);
        for (uint32_t i = 0; i < len; i++) {
            JSValue item = JS_GetPropertyUint32(ctx, argv[0], i);
            JSValue namev = JS_GetPropertyStr(ctx, item, "name");
            JSValue patv = JS_GetPropertyStr(ctx, item, "pattern");
            const char *name = JS_ToCString(ctx, namev);
            const char *pat = JS_ToCString(ctx, patv);
            if (name && pat) {
                g_fileDialogFilterStrs.push_back(name);
                g_fileDialogFilterStrs.push_back(pat);
                SDL_DialogFileFilter f;
                f.name = g_fileDialogFilterStrs[g_fileDialogFilterStrs.size() - 2].c_str();
                f.pattern = g_fileDialogFilterStrs[g_fileDialogFilterStrs.size() - 1].c_str();
                g_fileDialogFilters.push_back(f);
            }
            if (name) JS_FreeCString(ctx, name);
            if (pat) JS_FreeCString(ctx, pat);
            JS_FreeValue(ctx, namev);
            JS_FreeValue(ctx, patv);
            JS_FreeValue(ctx, item);
        }
    }

    JSValue resolving_funcs[2];
    JSValue promise = JS_NewPromiseCapability(ctx, resolving_funcs);
    if (JS_IsException(promise)) return promise;
    g_fileDialogResolve = JS_DupValue(ctx, resolving_funcs[0]);
    JS_FreeValue(ctx, resolving_funcs[0]);
    JS_FreeValue(ctx, resolving_funcs[1]);

    {
        std::lock_guard<std::mutex> lock(g_fileDialogMutex);
        g_fileDialogPending = true;
        g_fileDialogReady = false;
        g_fileDialogResult.clear();
    }

    App *app = App::getInstance();
    SDL_Window *window = app ? app->getWindow() : nullptr;
    SDL_ShowOpenFileDialog(file_dialog_callback, nullptr, window,
                           g_fileDialogFilters.empty() ? nullptr : g_fileDialogFilters.data(),
                           (int)g_fileDialogFilters.size(),
                           nullptr /* default_location */, false /* allow_many */);
    return promise;
}

// メインスレッド (JsEngine::update 冒頭) から毎フレーム呼ぶ
static void file_dialog_drain(JSContext *ctx) {
    std::string result;
    {
        std::lock_guard<std::mutex> lock(g_fileDialogMutex);
        if (!g_fileDialogPending || !g_fileDialogReady) return;
        result = g_fileDialogResult;
        g_fileDialogPending = false;
        g_fileDialogReady = false;
    }
    JSValue arg = result.empty() ? JS_NULL : JS_NewString(ctx, result.c_str());
    JSValue r = JS_Call(ctx, g_fileDialogResolve, JS_UNDEFINED, 1, &arg);
    JS_FreeValue(ctx, r);
    JS_FreeValue(ctx, arg);
    JS_FreeValue(ctx, g_fileDialogResolve);
    g_fileDialogResolve = JS_UNDEFINED;
    g_fileDialogFilters.clear();
    g_fileDialogFilterStrs.clear();
}

static void fs_register(JSContext *ctx) {
    JSValue obj = JS_NewObject(ctx);

    JS_SetPropertyStr(ctx, obj, "getFileHandle", JS_NewCFunction(ctx, fs_getFileHandle, "getFileHandle", 2));
    JS_SetPropertyStr(ctx, obj, "getDirectoryHandle", JS_NewCFunction(ctx, fs_getDirectoryHandle, "getDirectoryHandle", 2));
    JS_SetPropertyStr(ctx, obj, "exists", JS_NewCFunction(ctx, fs_exists, "exists", 1));
    JS_SetPropertyStr(ctx, obj, "stat", JS_NewCFunction(ctx, fs_stat, "stat", 1));
    JS_SetPropertyStr(ctx, obj, "mkdir", JS_NewCFunction(ctx, fs_mkdir, "mkdir", 1));
    JS_SetPropertyStr(ctx, obj, "remove", JS_NewCFunction(ctx, fs_remove, "remove", 1));
    JS_SetPropertyStr(ctx, obj, "rename", JS_NewCFunction(ctx, fs_rename, "rename", 2));
    JS_SetPropertyStr(ctx, obj, "readText", JS_NewCFunction(ctx, fs_readText, "readText", 1));
    JS_SetPropertyStr(ctx, obj, "readBinary", JS_NewCFunction(ctx, fs_readBinary, "readBinary", 1));
    JS_SetPropertyStr(ctx, obj, "writeText", JS_NewCFunction(ctx, fs_writeText, "writeText", 2));
    JS_SetPropertyStr(ctx, obj, "writeBinary", JS_NewCFunction(ctx, fs_writeBinary, "writeBinary", 2));
    JS_SetPropertyStr(ctx, obj, "showOpenFileDialog", JS_NewCFunction(ctx, fs_showOpenFileDialog, "showOpenFileDialog", 1));

    // システム提供のパス群を fs に公開
    //   basePath: データ参照のベース (絶対パス、末尾 / つき)
    //   tempPath: テンポラリ領域 (絶対パス、末尾 / つき。未提供なら空文字)
    //   prefPath: 設定/セーブデータ用 (SDL_GetPrefPath 相当、絶対パス、末尾 / つき)
    JsEngine *engine = JsEngine::getInstance();
    if (engine) {
        JS_SetPropertyStr(ctx, obj, "basePath", JS_NewString(ctx, engine->getBasePath().c_str()));
        JS_SetPropertyStr(ctx, obj, "tempPath", JS_NewString(ctx, engine->getTempPath().c_str()));
        JS_SetPropertyStr(ctx, obj, "prefPath", JS_NewString(ctx, engine->getPrefPath().c_str()));
    }

    JSValue global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "fs", obj);
    JS_FreeValue(ctx, global);
}

// ============================================================
// captureScreen(path) — 現在の framebuffer 内容を PNG に保存
//
// REPL / 外部エージェントから `captureScreen("foo.png")` で呼ぶ用途。
// 引数は basePath からの相対パス (resolve_path で絶対化)。 保存形式は PNG
// (SDL3_image の IMG_SavePNG)。 戻り値は成功時 true、 失敗時 false。
//
// 注: framebuffer 0 (default) のピクセルを読むので、 通常は render() 直後
// (= SDL_GL_SwapWindow で表示される寸前の内容) に呼ぶのが一番直感的。 REPL
// drain がメインループのどこに刺さるかで「いつのフレーム」が捕まるかが
// 変わる点に留意。 jsengine では drain は update の頭で行うので、 前フレームの
// SwapWindow 後 〜 今フレームの clear/render より前のバッファが取れる。
// ============================================================
static JSValue captureScreen_native(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowTypeError(ctx, "captureScreen requires a path");
    const char *p = JS_ToCString(ctx, argv[0]);
    if (!p) return JS_EXCEPTION;
    std::string rpath = resolve_path(p);
    JS_FreeCString(ctx, p);

#ifdef JSENGINE_RENDER_GPU
    // GPU 版: 直近に描き終えた画面用オフスクリーン (左上原点) をそのまま保存する
    if (!gpu2d_capture(rpath)) return JS_ThrowInternalError(ctx, "captureScreen: failed: %s", SDL_GetError());
    return JS_NewBool(ctx, true);
#else
    App *app = App::getInstance();
    if (!app) return JS_ThrowInternalError(ctx, "captureScreen: no App");
    SDL_Window *w = app->getWindow();
    if (!w) return JS_ThrowInternalError(ctx, "captureScreen: no window");

    // 既定のフレームバッファ (ウィンドウが論理サイズと違う間はオフスクリーン) を論理サイズで読む
    int W = screen_logical_width(), H = screen_logical_height();
    if (screen_default_fbo() == 0) {
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(w, &pw, &ph);
        W = SDL_min(W, pw); H = SDL_min(H, ph);
    }
    if (W <= 0 || H <= 0) return JS_ThrowInternalError(ctx, "captureScreen: bad window size");

    std::vector<uint8_t> raw((size_t)W * H * 4);
    GLint prevRead = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevRead);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, screen_default_fbo());
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)prevRead);

    // OpenGL は左下原点。 PNG は左上原点なので Y 反転してコピー。
    std::vector<uint8_t> flip((size_t)W * H * 4);
    for (int y = 0; y < H; y++) {
        memcpy(&flip[(size_t)(H - 1 - y) * W * 4], &raw[(size_t)y * W * 4], (size_t)W * 4);
    }

    SDL_Surface *surf = SDL_CreateSurfaceFrom(W, H, SDL_PIXELFORMAT_RGBA32, flip.data(), W * 4);
    if (!surf) return JS_ThrowInternalError(ctx, "captureScreen: SDL_CreateSurfaceFrom failed: %s", SDL_GetError());
    bool ok = IMG_SavePNG(surf, rpath.c_str());
    SDL_DestroySurface(surf);
    if (!ok) return JS_ThrowInternalError(ctx, "captureScreen: IMG_SavePNG failed: %s", SDL_GetError());
    return JS_NewBool(ctx, true);
#endif
}

static void captureScreen_register(JSContext *ctx) {
    JSValue global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "captureScreen",
        JS_NewCFunction(ctx, captureScreen_native, "captureScreen", 1));
    JS_FreeValue(ctx, global);
}

// ============================================================
// localStorage (Web Storage API)
// データは SDL_GetPrefPath 配下の localStorage.json に保存
// ============================================================

static char* get_storage_path() {
    // JsEngine が prefPath を保持していればそれを使う (NX で save: マウントを
    // 明示的に渡す経路)。未設定なら SDL_GetPrefPath にフォールバック。
    JsEngine *engine = JsEngine::getInstance();
    const std::string &pref = engine ? engine->getPrefPath() : std::string();
    if (!pref.empty()) {
        std::string path = pref + "localStorage.json";
        return SDL_strdup(path.c_str());
    }
    char *p = SDL_GetPrefPath("jsengine", "jsengine");
    if (!p) return nullptr;
    size_t len = strlen(p) + 32;
    char *path = (char*)SDL_malloc(len);
    snprintf(path, len, "%slocalStorage.json", p);
    SDL_free(p);
    return path;
}

// __localStorageData を JSON 文字列にして保存
static void storage_save(JSContext *ctx) {
    char *path = get_storage_path();
    if (!path) return;

    JSValue global = JS_GetGlobalObject(ctx);
    JSValue json = JS_GetPropertyStr(ctx, global, "JSON");
    JSValue stringify = JS_GetPropertyStr(ctx, json, "stringify");
    JSValue data = JS_GetPropertyStr(ctx, global, "__localStorageData");

    JSValue result = JS_Call(ctx, stringify, json, 1, &data);
    if (!JS_IsException(result)) {
        const char *jsonStr = JS_ToCString(ctx, result);
        if (jsonStr) {
            SDL_IOStream *io = SDL_IOFromFile(path, "w");
            if (io) {
                SDL_WriteIO(io, jsonStr, strlen(jsonStr));
                SDL_CloseIO(io);
            }
            JS_FreeCString(ctx, jsonStr);
        }
    }
    JS_FreeValue(ctx, result);
    JS_FreeValue(ctx, data);
    JS_FreeValue(ctx, stringify);
    JS_FreeValue(ctx, json);
    JS_FreeValue(ctx, global);
    SDL_free(path);
}

// JSON ファイルから __localStorageData を復元
static void storage_load(JSContext *ctx) {
    char *path = get_storage_path();
    JSValue global = JS_GetGlobalObject(ctx);

    if (!path) {
        JS_SetPropertyStr(ctx, global, "__localStorageData", JS_NewObject(ctx));
        JS_FreeValue(ctx, global);
        return;
    }

    size_t size = 0;
    void *data = SDL_LoadFile(path, &size);
    SDL_free(path);

    if (data && size > 0) {
        JSValue json = JS_GetPropertyStr(ctx, global, "JSON");
        JSValue parse = JS_GetPropertyStr(ctx, json, "parse");
        JSValue str = JS_NewStringLen(ctx, (const char*)data, size);
        JSValue result = JS_Call(ctx, parse, json, 1, &str);
        JS_FreeValue(ctx, str);
        JS_FreeValue(ctx, parse);
        JS_FreeValue(ctx, json);

        if (!JS_IsException(result) && JS_IsObject(result)) {
            JS_SetPropertyStr(ctx, global, "__localStorageData", result);
        } else {
            JS_FreeValue(ctx, result);
            JS_SetPropertyStr(ctx, global, "__localStorageData", JS_NewObject(ctx));
        }
    } else {
        JS_SetPropertyStr(ctx, global, "__localStorageData", JS_NewObject(ctx));
    }
    if (data) SDL_free(data);
    JS_FreeValue(ctx, global);
}

// localStorage.getItem(key) => string | null
static JSValue native_storage_getItem(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_NULL;
    const char *key = JS_ToCString(ctx, argv[0]);
    if (!key) return JS_EXCEPTION;

    JSValue global = JS_GetGlobalObject(ctx);
    JSValue data = JS_GetPropertyStr(ctx, global, "__localStorageData");
    JSValue val = JS_GetPropertyStr(ctx, data, key);
    JS_FreeValue(ctx, data);
    JS_FreeValue(ctx, global);
    JS_FreeCString(ctx, key);

    if (JS_IsUndefined(val)) {
        JS_FreeValue(ctx, val);
        return JS_NULL;
    }
    return val;
}

// localStorage.setItem(key, value)
static JSValue native_storage_setItem(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_UNDEFINED;
    const char *key = JS_ToCString(ctx, argv[0]);
    if (!key) return JS_EXCEPTION;
    const char *value = JS_ToCString(ctx, argv[1]);
    if (!value) { JS_FreeCString(ctx, key); return JS_EXCEPTION; }

    JSValue global = JS_GetGlobalObject(ctx);
    JSValue data = JS_GetPropertyStr(ctx, global, "__localStorageData");
    JS_SetPropertyStr(ctx, data, key, JS_NewString(ctx, value));
    JS_FreeValue(ctx, data);
    JS_FreeValue(ctx, global);
    JS_FreeCString(ctx, value);
    JS_FreeCString(ctx, key);

    storage_save(ctx);
    return JS_UNDEFINED;
}

// localStorage.removeItem(key)
static JSValue native_storage_removeItem(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_UNDEFINED;
    const char *key = JS_ToCString(ctx, argv[0]);
    if (!key) return JS_EXCEPTION;

    JSValue global = JS_GetGlobalObject(ctx);
    JSValue data = JS_GetPropertyStr(ctx, global, "__localStorageData");
    JSAtom atom = JS_NewAtom(ctx, key);
    JS_DeleteProperty(ctx, data, atom, 0);
    JS_FreeAtom(ctx, atom);
    JS_FreeValue(ctx, data);
    JS_FreeValue(ctx, global);
    JS_FreeCString(ctx, key);

    storage_save(ctx);
    return JS_UNDEFINED;
}

// localStorage.clear()
static JSValue native_storage_clear(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    JSValue global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "__localStorageData", JS_NewObject(ctx));
    JS_FreeValue(ctx, global);
    storage_save(ctx);
    return JS_UNDEFINED;
}

// localStorage.key(index) => string | null
static JSValue native_storage_key(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_NULL;
    uint32_t index = 0;
    JS_ToUint32(ctx, &index, argv[0]);

    JSValue global = JS_GetGlobalObject(ctx);
    JSValue data = JS_GetPropertyStr(ctx, global, "__localStorageData");

    // プロパティを列挙
    JSPropertyEnum *tab = nullptr;
    uint32_t len = 0;
    if (JS_GetOwnPropertyNames(ctx, &tab, &len, data, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) == 0) {
        JSValue result = JS_NULL;
        if (index < len) {
            result = JS_AtomToString(ctx, tab[index].atom);
        }
        for (uint32_t i = 0; i < len; i++) {
            JS_FreeAtom(ctx, tab[i].atom);
        }
        js_free(ctx, tab);
        JS_FreeValue(ctx, data);
        JS_FreeValue(ctx, global);
        return result;
    }

    JS_FreeValue(ctx, data);
    JS_FreeValue(ctx, global);
    return JS_NULL;
}

// localStorage.length (getter)
static JSValue native_storage_length(JSContext *ctx, JSValueConst this_val) {
    (void)this_val;
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue data = JS_GetPropertyStr(ctx, global, "__localStorageData");

    JSPropertyEnum *tab = nullptr;
    uint32_t len = 0;
    uint32_t count = 0;
    if (JS_GetOwnPropertyNames(ctx, &tab, &len, data, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) == 0) {
        count = len;
        for (uint32_t i = 0; i < len; i++) {
            JS_FreeAtom(ctx, tab[i].atom);
        }
        js_free(ctx, tab);
    }

    JS_FreeValue(ctx, data);
    JS_FreeValue(ctx, global);
    return JS_NewUint32(ctx, count);
}

// localStorage.setPath(orgName, appName) — jsengine 拡張
//
// `SDL_GetPrefPath(orgName, appName)` で得たディレクトリ配下の `localStorage.json`
// を以降のセーブ/ロード対象にする。 メモリ上の `__localStorageData` は新パスの
// ファイル内容で置き換える (= 新パスから読み直し)。
//
// アプリケーションごとに保存域を分けたい場合 (例: RPG Maker MV プロジェクトの
// data/System.json の gameTitle で識別子を分ける) は main.js 側で本 API を呼ぶ。
// 起動直後に呼ぶこと: 既に setItem 等で書き込んだ後に呼ぶと、 デフォルトパスに
// 書いたデータは置き去りになる (新パスから読み直すので)。
static JSValue native_storage_setPath(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_UNDEFINED;
    const char *org = JS_ToCString(ctx, argv[0]);
    if (!org) return JS_UNDEFINED;
    const char *app = JS_ToCString(ctx, argv[1]);
    if (!app) { JS_FreeCString(ctx, org); return JS_UNDEFINED; }

    char *p = SDL_GetPrefPath(org, app);
    if (p) {
        JsEngine *engine = JsEngine::getInstance();
        if (engine) engine->setPrefPath(p);
        SDL_Log("localStorage path: %s", p);
        SDL_free(p);
    }

    JS_FreeCString(ctx, org);
    JS_FreeCString(ctx, app);

    // 新パスから localStorage を再ロード (既存メモリ上の data は破棄)
    storage_load(ctx);
    return JS_UNDEFINED;
}

static void storage_register(JSContext *ctx) {
    // ファイルからデータ復元
    storage_load(ctx);

    // localStorage オブジェクト作成
    JSValue ls = JS_NewObject(ctx);

    JS_SetPropertyStr(ctx, ls, "getItem", JS_NewCFunction(ctx, native_storage_getItem, "getItem", 1));
    JS_SetPropertyStr(ctx, ls, "setItem", JS_NewCFunction(ctx, native_storage_setItem, "setItem", 2));
    JS_SetPropertyStr(ctx, ls, "removeItem", JS_NewCFunction(ctx, native_storage_removeItem, "removeItem", 1));
    JS_SetPropertyStr(ctx, ls, "clear", JS_NewCFunction(ctx, native_storage_clear, "clear", 0));
    JS_SetPropertyStr(ctx, ls, "key", JS_NewCFunction(ctx, native_storage_key, "key", 1));
    JS_SetPropertyStr(ctx, ls, "setPath", JS_NewCFunction(ctx, native_storage_setPath, "setPath", 2));

    // length を getter プロパティとして定義
    JSAtom lengthAtom = JS_NewAtom(ctx, "length");
    JSValue getter = JS_NewCFunction2(ctx, (JSCFunction*)native_storage_length, "length", 0, JS_CFUNC_getter, 0);
    JS_DefinePropertyGetSet(ctx, ls, lengthAtom, getter, JS_UNDEFINED, JS_PROP_ENUMERABLE);
    JS_FreeAtom(ctx, lengthAtom);

    JSValue global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "localStorage", ls);
    JS_FreeValue(ctx, global);
}

// ============================================================
// JsEngine クラス実装
// ============================================================

JsEngine* JsEngine::instance_ = nullptr;

JsEngine::JsEngine() : rt_(nullptr), ctx_(nullptr) {
    instance_ = this;

    // prefPath を SDL のデフォルト (環境別の savedata dir) で初期化。
    // NX では SDL3-switch が save: マウントを返す。プラットフォーム側で
    // override したい場合は init 前に setPrefPath() を呼ぶ。
    char *p = SDL_GetPrefPath("jsengine", "jsengine");
    if (p) {
        setPrefPath(p);
        SDL_free(p);
    }
}

JsEngine::~JsEngine() {
    done();
    instance_ = nullptr;
}

static void _setPathField(std::string &dst, const char *path) {
    if (!path) { dst.clear(); return; }
    dst = path;
    if (!dst.empty() && dst.back() != '/' && dst.back() != '\\') {
        dst += '/';
    }
}

void JsEngine::setBasePath(const char *path) { _setPathField(basePath_, path); }
void JsEngine::setTempPath(const char *path) { _setPathField(tempPath_, path); }
void JsEngine::setPrefPath(const char *path) { _setPathField(prefPath_, path); }

std::string JsEngine::resolvePath(const char *path) const {
    if (!path || path[0] == '\0') return basePath_;
    // POSIX / Windows 絶対パス
    if (path[0] == '/' || path[0] == '\\') return path;
    // scheme:/ や scheme:\ も絶対扱い:
    //   Windows ドライブレター (C:\...)
    //   NX マウント (rom:/, host:/, save:/, temp:/ 等)
    for (const char *p = path; *p; ++p) {
        if (*p == '/' || *p == '\\') break;
        if (*p == ':') {
            if (p[1] == '/' || p[1] == '\\') return path;
            break;
        }
    }
    return basePath_ + path;
}

bool JsEngine::init(int argc, char **argv) {
    rt_ = JS_NewRuntime();
    if (!rt_) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to create QuickJS runtime");
        return false;
    }

    // JS スタックサイズ制限
    JS_SetMaxStackSize(rt_, 8 * 1024 * 1024); // 8MB

    // ES Module ローダーを登録
    JS_SetModuleLoaderFunc(rt_, js_module_normalize, js_module_loader, this);

    ctx_ = JS_NewContext(rt_);
    if (!ctx_) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to create QuickJS context");
        JS_FreeRuntime(rt_);
        rt_ = nullptr;
        return false;
    }

    JSValue global = JS_GetGlobalObject(ctx_);

    // コマンドライン引数を JS グローバル __args に設定
    JSValue args = JS_NewArray(ctx_);
    if (argv) {
        for (int i = 0; i < argc; i++) {
            JS_SetPropertyUint32(ctx_, args, (uint32_t)i, JS_NewString(ctx_, argv[i]));
        }
    }
    JS_SetPropertyStr(ctx_, global, "__args", args);

    // console オブジェクト登録
    JSValue console = JS_NewObject(ctx_);
    JS_SetPropertyStr(ctx_, console, "log", JS_NewCFunction(ctx_, native_console_log, "log", 0));
    JS_SetPropertyStr(ctx_, console, "warn", JS_NewCFunction(ctx_, native_console_log, "warn", 0));
    JS_SetPropertyStr(ctx_, console, "info", JS_NewCFunction(ctx_, native_console_log, "info", 0));
    JS_SetPropertyStr(ctx_, console, "debug", JS_NewCFunction(ctx_, native_console_log, "debug", 0));
    JS_SetPropertyStr(ctx_, console, "error", JS_NewCFunction(ctx_, native_console_error, "error", 0));
    JS_SetPropertyStr(ctx_, global, "console", console);

    // loadScript / loadModule / awaitPromise バインディング登録
    JS_SetPropertyStr(ctx_, global, "loadScript", JS_NewCFunction(ctx_, native_load_script, "loadScript", 1));
    JS_SetPropertyStr(ctx_, global, "loadModule", JS_NewCFunction(ctx_, native_loadModule, "loadModule", 1));
    JS_SetPropertyStr(ctx_, global, "awaitPromise", JS_NewCFunction(ctx_, native_awaitPromise, "awaitPromise", 1));

    // createImageBitmap / decodeImageBuffer 登録
    JS_SetPropertyStr(ctx_, global, "createImageBitmap", JS_NewCFunction(ctx_, native_createImageBitmap, "createImageBitmap", 1));
    JS_SetPropertyStr(ctx_, global, "decodeImageBuffer", JS_NewCFunction(ctx_, native_decodeImageBuffer, "decodeImageBuffer", 1));
    JS_SetPropertyStr(ctx_, global, "decodeImageBufferAsync", JS_NewCFunction(ctx_, native_decodeImageBufferAsync, "decodeImageBufferAsync", 1));
    // 画像デコードスレッドプール (ハードウェア並列度の半分、 最低 2 ワーカー)
    jsengine::image_decode_pool_init(0);

    // addEventListener / removeEventListener 登録
    JS_SetPropertyStr(ctx_, global, "addEventListener", JS_NewCFunction(ctx_, native_addEventListener, "addEventListener", 2));
    JS_SetPropertyStr(ctx_, global, "removeEventListener", JS_NewCFunction(ctx_, native_removeEventListener, "removeEventListener", 2));

    // イベントリスナー格納用オブジェクト
    JS_SetPropertyStr(ctx_, global, "__eventListeners", JS_NewObject(ctx_));

    // タイマー格納用
    JS_SetPropertyStr(ctx_, global, "__rafCallbacks", JS_NewArray(ctx_));

    // setTimeout / setInterval
    JS_SetPropertyStr(ctx_, global, "setTimeout", JS_NewCFunction(ctx_, native_setTimeout, "setTimeout", 2));
    JS_SetPropertyStr(ctx_, global, "setInterval", JS_NewCFunction(ctx_, native_setInterval, "setInterval", 2));
    JS_SetPropertyStr(ctx_, global, "clearTimeout", JS_NewCFunction(ctx_, native_clearTimeout, "clearTimeout", 1));
    JS_SetPropertyStr(ctx_, global, "clearInterval", JS_NewCFunction(ctx_, native_clearTimeout, "clearInterval", 1));

    // requestAnimationFrame
    JS_SetPropertyStr(ctx_, global, "requestAnimationFrame", JS_NewCFunction(ctx_, native_requestAnimationFrame, "requestAnimationFrame", 1));
    JS_SetPropertyStr(ctx_, global, "cancelAnimationFrame", JS_NewCFunction(ctx_, native_cancelAnimationFrame, "cancelAnimationFrame", 1));

    // performance.now()
    JSValue perf = JS_NewObject(ctx_);
    JS_SetPropertyStr(ctx_, perf, "now", JS_NewCFunction(ctx_, native_performance_now, "now", 0));
    JS_SetPropertyStr(ctx_, global, "performance", perf);

    // window.resizeTo の native 実装 (sysinit.js が typeof で見つけて wrap する)
    JS_SetPropertyStr(ctx_, global, "__nativeWindowResize",
        JS_NewCFunction(ctx_, native_windowResize, "__nativeWindowResize", 2));

    // ビルド種別フラグ: Debug ビルドでのみ JS 側のデバッグ用検証コードが動く
#ifdef NDEBUG
    JS_SetPropertyStr(ctx_, global, "__DEBUG__", JS_FALSE);
#else
    JS_SetPropertyStr(ctx_, global, "__DEBUG__", JS_TRUE);
#endif
    // 描画の系統: "gles" (WebGL の gl) / "gpu" (SDL_GPU の gpu)
#ifdef JSENGINE_RENDER_GPU
    JS_SetPropertyStr(ctx_, global, "__RENDER__", JS_NewString(ctx_, "gpu"));
#else
    JS_SetPropertyStr(ctx_, global, "__RENDER__", JS_NewString(ctx_, "gles"));
#endif

    JS_FreeValue(ctx_, global);

    // File System Access API 登録
    fs_register(ctx_);
    captureScreen_register(ctx_);

    // localStorage 登録
    storage_register(ctx_);

#ifdef JSENGINE_RENDER_GPU
    // GPU 版: WebGL (gl) の代わりに 2D 描画 API (gpu) を登録
    gpu2d_bind(ctx_);
#else
    // WebGL バインディング登録
    webgl_bind(ctx_);
#endif

    // Web Audio API バインディング登録
    webaudio_bind(ctx_);
    webgamepad_bind(ctx_);

    // Canvas 2D API バインディング登録
    canvas2d_bind(ctx_);

#ifdef JSENGINE_USE_POCKET
    // PocketJS の UI (PocketUI クラス)
    pocketui_bind(ctx_);
#endif

#ifdef JSENGINE_USE_MOVIE_PLAYER
    // WebM 動画再生 (MoviePlayer クラス) バインディング登録
    video_bind(ctx_);
#endif

    SDL_Log("JsEngine initialized (QuickJS)");
    return true;
}

// CMake が src/sysinit.js と src/rpgmv_main.js をバイト配列として埋め込む (cmake/embed_js.cmake 経由)
extern const unsigned char g_sysinit_js[];
extern const unsigned int  g_sysinit_js_len;
extern const unsigned char g_rpgmv_main_js[];
extern const unsigned int  g_rpgmv_main_js_len;

bool JsEngine::loadSysinit(const char *overridePath) {
    if (!ctx_) return false;

    const char *source = nullptr;
    size_t size = 0;
    char *file_source = nullptr;  // 外部ファイル時の free 対象
    std::string label;

    if (overridePath && *overridePath) {
        // 開発用: -sysinit <path> で外部ファイルから読む
        std::string resolved = resolvePath(overridePath);
        file_source = load_file_sdl(resolved.c_str(), &size);
        if (!file_source) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "loadSysinit: failed to read override '%s'", resolved.c_str());
            return false;
        }
        source = file_source;
        label = resolved;
        SDL_Log("sysinit override: %s", resolved.c_str());
    } else {
        source = reinterpret_cast<const char*>(g_sysinit_js);
        size = g_sysinit_js_len;
        label = "<builtin:sysinit.js>";
    }

    JSValue result = JS_Eval(ctx_, source, size, label.c_str(), JS_EVAL_TYPE_GLOBAL);
    if (file_source) SDL_free(file_source);

    if (JS_IsException(result)) {
        log_exception(ctx_, label.c_str());
        return false;
    }
    JS_FreeValue(ctx_, result);
    return true;
}

// 内蔵 rpgmv_main.js (CMake で埋め込まれた RPG MV ブートストラップ) を ES Module として
// 評価する。 main.js (= loadFile) と同等の TLA 待機ロジックを使う。
bool JsEngine::loadRpgmvMain() {
    if (!ctx_) return false;

    const char *source = reinterpret_cast<const char*>(g_rpgmv_main_js);
    size_t size = g_rpgmv_main_js_len;
    const char *label = "<builtin:rpgmv_main.js>";

    JSValue result = JS_Eval(ctx_, source, size, label, JS_EVAL_TYPE_MODULE);
    if (JS_IsException(result)) {
        log_exception(ctx_, label);
        return false;
    }
    if (JS_IsPromise(result)) {
        JSRuntime *rt = JS_GetRuntime(ctx_);
        int max_iter = 10000000;
        while (max_iter-- > 0) {
            JSPromiseStateEnum state = JS_PromiseState(ctx_, result);
            if (state == JS_PROMISE_FULFILLED) break;
            if (state == JS_PROMISE_REJECTED) {
                JSValue reason = JS_PromiseResult(ctx_, result);
                log_exception(ctx_, "rpgmv_main evaluation rejected");
                JS_FreeValue(ctx_, reason);
                JS_FreeValue(ctx_, result);
                return false;
            }
            JSContext *ctx2;
            int ret = JS_ExecutePendingJob(rt, &ctx2);
            if (ret < 0) { log_exception(ctx2 ? ctx2 : ctx_, "Pending job error"); break; }
            if (ret == 0) break;
        }
    }
    JS_FreeValue(ctx_, result);
    SDL_Log("Loaded built-in rpgmv_main.js");
    return true;
}

// ============================================================
// REPL からの単発式評価
// ============================================================
bool JsEngine::evalForRepl(const std::string &source, std::string &result_out) {
    result_out.clear();
    if (!ctx_) { result_out = "no context"; return false; }

    JSValue v = JS_Eval(ctx_, source.c_str(), source.size(), "<repl>", JS_EVAL_TYPE_GLOBAL);

    // 例外: メッセージ + stack をテキストに詰める。
    if (JS_IsException(v)) {
        JSValue ex = JS_GetException(ctx_);
        const char *s = JS_ToCString(ctx_, ex);
        if (s) { result_out = s; JS_FreeCString(ctx_, s); }
        if (JS_IsObject(ex)) {
            JSValue stack = JS_GetPropertyStr(ctx_, ex, "stack");
            if (!JS_IsUndefined(stack) && !JS_IsNull(stack)) {
                const char *st = JS_ToCString(ctx_, stack);
                if (st) { result_out += "\n"; result_out += st; JS_FreeCString(ctx_, st); }
            }
            JS_FreeValue(ctx_, stack);
        }
        JS_FreeValue(ctx_, ex);
        return false;
    }

    // pending job を一度排出 (await 込みの式に部分対応)。
    {
        JSRuntime *rt = JS_GetRuntime(ctx_);
        int max_iter = 1024;
        while (max_iter-- > 0) {
            JSContext *cctx;
            int r = JS_ExecutePendingJob(rt, &cctx);
            if (r <= 0) break;
        }
    }

    // Promise なら pending job を回しつつ解決を待つ。 タイムアウト 1 秒。
    if (JS_IsPromise(v)) {
        JSRuntime *rt = JS_GetRuntime(ctx_);
        for (int i = 0; i < 100; i++) {
            JSPromiseStateEnum st = JS_PromiseState(ctx_, v);
            if (st == JS_PROMISE_FULFILLED) {
                JSValue res = JS_PromiseResult(ctx_, v);
                JS_FreeValue(ctx_, v);
                v = res;
                break;
            }
            if (st == JS_PROMISE_REJECTED) {
                JSValue res = JS_PromiseResult(ctx_, v);
                const char *s = JS_ToCString(ctx_, res);
                if (s) { result_out = std::string("(promise rejected) ") + s; JS_FreeCString(ctx_, s); }
                JS_FreeValue(ctx_, res);
                JS_FreeValue(ctx_, v);
                return false;
            }
            JSContext *cctx;
            int r = JS_ExecutePendingJob(rt, &cctx);
            if (r == 0) {
                // pending job 無しでも未解決ならスリープ相当 (固定なし、 諦める)。
                result_out = "(promise pending)";
                JS_FreeValue(ctx_, v);
                return true;
            }
            if (r < 0) {
                result_out = "(pending job error)";
                JS_FreeValue(ctx_, v);
                return false;
            }
        }
    }

    // 値の文字列化:
    //   undefined / null / string / number / boolean は直接 ToCString
    //   それ以外 (オブジェクト / 配列) は JSON.stringify(indent=2) を試行、 失敗時は toString。
    if (JS_IsUndefined(v) || JS_IsNull(v) || JS_IsString(v) ||
        JS_IsNumber(v) || JS_IsBool(v))
    {
        const char *s = JS_ToCString(ctx_, v);
        if (s) { result_out = s; JS_FreeCString(ctx_, s); }
    } else {
        JSValue indent = JS_NewInt32(ctx_, 2);
        JSValue json = JS_JSONStringify(ctx_, v, JS_UNDEFINED, indent);
        JS_FreeValue(ctx_, indent);
        bool got = false;
        if (!JS_IsException(json) && !JS_IsUndefined(json)) {
            const char *s = JS_ToCString(ctx_, json);
            if (s) { result_out = s; JS_FreeCString(ctx_, s); got = true; }
        } else if (JS_IsException(json)) {
            JSValue ex = JS_GetException(ctx_);
            JS_FreeValue(ctx_, ex);  // 捨てて toString fallback
        }
        JS_FreeValue(ctx_, json);
        if (!got) {
            const char *s = JS_ToCString(ctx_, v);
            if (s) { result_out = s; JS_FreeCString(ctx_, s); }
            else   { result_out = "(unprintable)"; }
        }
    }
    JS_FreeValue(ctx_, v);
    return true;
}

bool JsEngine::loadFile(const char *path) {
    if (!ctx_) return false;

    std::string resolved = resolvePath(path);
    size_t size = 0;
    char *source = load_file_sdl(resolved.c_str(), &size);
    if (!source) return false;

    // main.js をモジュールモードで評価（top-level await が使用可能）
    JSValue result = JS_Eval(ctx_, source, size, resolved.c_str(), JS_EVAL_TYPE_MODULE);
    SDL_free(source);

    if (JS_IsException(result)) {
        log_exception(ctx_, resolved.c_str());
        return false;
    }

    // TLA: モジュール評価が Promise を返す場合、解決まで待つ
    if (JS_IsPromise(result)) {
        JSRuntime *rt = JS_GetRuntime(ctx_);
        int max_iter = 10000000;
        while (max_iter-- > 0) {
            JSPromiseStateEnum state = JS_PromiseState(ctx_, result);
            if (state == JS_PROMISE_FULFILLED) break;
            if (state == JS_PROMISE_REJECTED) {
                JSValue reason = JS_PromiseResult(ctx_, result);
                log_exception(ctx_, "Module evaluation rejected");
                JS_FreeValue(ctx_, reason);
                JS_FreeValue(ctx_, result);
                return false;
            }
            JSContext *ctx2;
            int ret = JS_ExecutePendingJob(rt, &ctx2);
            if (ret < 0) { log_exception(ctx2 ? ctx2 : ctx_, "Pending job error"); break; }
            if (ret == 0) break;
        }
    }

    JS_FreeValue(ctx_, result);
    SDL_Log("Loaded JS: %s", resolved.c_str());
    return true;
}

void JsEngine::processTimers() {
    if (!ctx_) return;
    g_currentTime = (uint32_t)SDL_GetTicks();

    size_t i = 0;
    while (i < g_timers.size()) {
        if (g_timers[i].cancelled) {
            // clearTimeout 側で既に callback は free 済み (JS_UNDEFINED に置換)
            g_timers.erase(g_timers.begin() + (ptrdiff_t)i);
            continue;
        }
        if (g_currentTime >= g_timers[i].fireTime) {
            int id = g_timers[i].id;
            bool isInterval = g_timers[i].interval;
            uint32_t delay = g_timers[i].delay;
            // コールバック中に同じ timer に対して clearTimeout が呼ばれると
            // g_timers[i].callback が即 free されるため、 ローカルで dup して保護する。
            JSValue cb = JS_DupValue(ctx_, g_timers[i].callback);

            JSValue result = JS_Call(ctx_, cb, JS_UNDEFINED, 0, nullptr);
            if (JS_IsException(result)) {
                log_exception(ctx_, "Timer error");
            }
            JS_FreeValue(ctx_, result);
            // ローカル dup を解放
            JS_FreeValue(ctx_, cb);

            // コールバック実行中に g_timers が変化 (新規 setTimeout / 自身の cancel /
            // 他 timer の cancel での順序変動) する可能性があるため、 同じ id を再探索する。
            size_t idx = i;
            bool found = false;
            for (size_t k = 0; k < g_timers.size(); k++) {
                if (g_timers[k].id == id) { idx = k; found = true; break; }
            }
            if (!found) {
                // コールバック内で clearTimeout(id) された (idx は cancelled で erase 済み)
                continue;  // i はそのまま、 次のループへ
            }
            if (g_timers[idx].cancelled) {
                // cancelled mark のみ。 次の頭出しループで erase される。
                i = idx + 1;
                continue;
            }
            if (isInterval) {
                g_timers[idx].fireTime = g_currentTime + delay;
                i = idx + 1;
            } else {
                // oneshot: callback の参照はまだ生きてる (clearTimeout 経由でない場合)。 ここで free。
                JS_FreeValue(ctx_, g_timers[idx].callback);
                g_timers[idx].callback = JS_UNDEFINED;
                g_timers.erase(g_timers.begin() + (ptrdiff_t)idx);
                // i は erase で 1 つズレるので調整 (idx <= i のはず)
                if (idx <= i && i > 0) i = idx;
            }
        } else {
            i++;
        }
    }
}

void JsEngine::processRAF() {
    if (!ctx_) return;

    JSValue global = JS_GetGlobalObject(ctx_);
    JSValue oldArr = JS_GetPropertyStr(ctx_, global, "__rafCallbacks");
    JSValue lenVal = JS_GetPropertyStr(ctx_, oldArr, "length");
    uint32_t len = 0;
    JS_ToUint32(ctx_, &len, lenVal);
    JS_FreeValue(ctx_, lenVal);

    if (len == 0) {
        JS_FreeValue(ctx_, oldArr);
        JS_FreeValue(ctx_, global);
        return;
    }

    // 空の配列に入れ替え
    JS_SetPropertyStr(ctx_, global, "__rafCallbacks", JS_NewArray(ctx_));

    // コールバック実行
    double now = (double)SDL_GetTicks();
    JSValue nowVal = JS_NewFloat64(ctx_, now);
    for (uint32_t i = 0; i < len; i++) {
        JSValue cb = JS_GetPropertyUint32(ctx_, oldArr, i);
        if (JS_IsFunction(ctx_, cb)) {
            JSValue result = JS_Call(ctx_, cb, JS_UNDEFINED, 1, &nowVal);
            if (JS_IsException(result)) {
                log_exception(ctx_, "RAF error");
            }
            JS_FreeValue(ctx_, result);
        }
        JS_FreeValue(ctx_, cb);
    }
    JS_FreeValue(ctx_, nowVal);
    JS_FreeValue(ctx_, oldArr);
    JS_FreeValue(ctx_, global);
}

void JsEngine::update(uint32_t delta) {
    if (!ctx_) return;

    file_dialog_drain(ctx_);   // ファイルダイアログ結果の Promise resolve (メインスレッド)
    processTimers();
    processRAF();

    // ペンディングジョブを全て処理。 microtask 1 件処理するたびに image decode pool の
    // 完了ジョブも drain し、 完了済み image の Promise resolve を即時反映する。
    //
    // 「JS pending 0 だが pool に in-flight 仕事あり」 のとき (= GLTFLoader が 26 image
    // の Promise.all を await している状態) は、 1ms sleep して再度 drain を試みる。
    // これにより per-frame stepping (= worker 完了→ next frame で resolve の連鎖) を回避し、
    // VRM ロードが 1 フレーム内に完了する coroutine 化が成立する。
    //
    // 副作用: VRM ロード中は update() が長くブロックされる (~数 100ms) ので、 ローディング
    // 画面表示中であることを前提とする。
    {
        JSContext *pctx;
        int ret;
        do {
            jsengine::drain_completed(ctx_);
            ret = JS_ExecutePendingJob(JS_GetRuntime(ctx_), &pctx);
            if (ret == 0 && jsengine::has_in_flight()) {
                // workers が走り中 — 1ms 待ってから drain 再試行
                SDL_Delay(1);
                ret = 1;  // ループ続行
            }
        } while (ret > 0);
        if (ret < 0) {
            // pending job でエラーが発生 — スタックトレースを出力
            JSValue exc = JS_GetException(pctx ? pctx : ctx_);
            const char *str = JS_ToCString(ctx_, exc);
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "PendingJob exception: %s", str ? str : "unknown");
            if (str) JS_FreeCString(ctx_, str);
            JSValue stack = JS_GetPropertyStr(ctx_, exc, "stack");
            if (!JS_IsUndefined(stack)) {
                const char *stackStr = JS_ToCString(ctx_, stack);
                if (stackStr) {
                    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "PendingJob stack:\n%s", stackStr);
                    JS_FreeCString(ctx_, stackStr);
                }
            }
            JS_FreeValue(ctx_, stack);
            JS_FreeValue(ctx_, exc);
        }
    }

    // グローバルに update 関数があれば呼び出す
    JSValue global = JS_GetGlobalObject(ctx_);
    JSValue updateFn = JS_GetPropertyStr(ctx_, global, "update");
    if (JS_IsFunction(ctx_, updateFn)) {
        JSValue arg = JS_NewUint32(ctx_, delta);
        JSValue result = JS_Call(ctx_, updateFn, JS_UNDEFINED, 1, &arg);
        if (JS_IsException(result)) {
            log_exception(ctx_, "JS update error");
        }
        JS_FreeValue(ctx_, result);
        JS_FreeValue(ctx_, arg);
    }
    JS_FreeValue(ctx_, updateFn);
    JS_FreeValue(ctx_, global);
}

void JsEngine::render() {
    if (!ctx_) return;

    JSValue global = JS_GetGlobalObject(ctx_);
    JSValue renderFn = JS_GetPropertyStr(ctx_, global, "render");
    if (JS_IsFunction(ctx_, renderFn)) {
        JSValue result = JS_Call(ctx_, renderFn, JS_UNDEFINED, 0, nullptr);
        if (JS_IsException(result)) {
            log_exception(ctx_, "JS render error");
        }
        JS_FreeValue(ctx_, result);
    }
    JS_FreeValue(ctx_, renderFn);
    JS_FreeValue(ctx_, global);
}

// ============================================================
// イベントディスパッチ: __eventListeners[type] の全コールバックを呼ぶ
// ============================================================
void JsEngine::dispatchEvent(const char *type, JSValue event_obj) {
    JSValue global = JS_GetGlobalObject(ctx_);
    JSValue listeners = JS_GetPropertyStr(ctx_, global, "__eventListeners");
    JS_FreeValue(ctx_, global);

    if (JS_IsUndefined(listeners)) {
        JS_FreeValue(ctx_, listeners);
        JS_FreeValue(ctx_, event_obj);
        return;
    }

    JSValue arr = JS_GetPropertyStr(ctx_, listeners, type);
    JS_FreeValue(ctx_, listeners);

    if (JS_IsUndefined(arr)) {
        JS_FreeValue(ctx_, arr);
        JS_FreeValue(ctx_, event_obj);
        return;
    }

    JSValue lenVal = JS_GetPropertyStr(ctx_, arr, "length");
    uint32_t len = 0;
    JS_ToUint32(ctx_, &len, lenVal);
    JS_FreeValue(ctx_, lenVal);

    for (uint32_t i = 0; i < len; i++) {
        JSValue cb = JS_GetPropertyUint32(ctx_, arr, i);
        if (JS_IsFunction(ctx_, cb)) {
            JSValue result = JS_Call(ctx_, cb, JS_UNDEFINED, 1, &event_obj);
            if (JS_IsException(result)) {
                log_exception(ctx_, type);
            }
            JS_FreeValue(ctx_, result);
        }
        JS_FreeValue(ctx_, cb);
    }
    JS_FreeValue(ctx_, arr);
    JS_FreeValue(ctx_, event_obj);
}

// SDL_Keycode → ブラウザ KeyboardEvent.keyCode (Windows VK code) のレガシー変換。
// SDL3 の SDL_Keycode は SDL 独自値 (矢印キー等は 0x40000000 以上) で、 RPG Maker MV
// 等 keyCode に依存する古いコードと整合しない。 これは spec deprecated だが現役で多い。
static uint32_t sdl_key_to_legacy_keycode(SDL_Keycode k) {
    switch (k) {
    case SDLK_BACKSPACE: return 8;
    case SDLK_TAB:       return 9;
    case SDLK_RETURN:    return 13;
    case SDLK_LSHIFT: case SDLK_RSHIFT: return 16;
    case SDLK_LCTRL:  case SDLK_RCTRL:  return 17;
    case SDLK_LALT:   case SDLK_RALT:   return 18;
    case SDLK_PAUSE:    return 19;
    case SDLK_CAPSLOCK: return 20;
    case SDLK_ESCAPE:   return 27;
    case SDLK_SPACE:    return 32;
    case SDLK_PAGEUP:   return 33;
    case SDLK_PAGEDOWN: return 34;
    case SDLK_END:      return 35;
    case SDLK_HOME:     return 36;
    case SDLK_LEFT:     return 37;
    case SDLK_UP:       return 38;
    case SDLK_RIGHT:    return 39;
    case SDLK_DOWN:     return 40;
    case SDLK_INSERT:   return 45;
    case SDLK_DELETE:   return 46;
    case SDLK_F1:  return 112; case SDLK_F2:  return 113;
    case SDLK_F3:  return 114; case SDLK_F4:  return 115;
    case SDLK_F5:  return 116; case SDLK_F6:  return 117;
    case SDLK_F7:  return 118; case SDLK_F8:  return 119;
    case SDLK_F9:  return 120; case SDLK_F10: return 121;
    case SDLK_F11: return 122; case SDLK_F12: return 123;
    case SDLK_NUMLOCKCLEAR: return 144;
    case SDLK_SCROLLLOCK:   return 145;
    case SDLK_SEMICOLON:  return 186;
    case SDLK_EQUALS:     return 187;
    case SDLK_COMMA:      return 188;
    case SDLK_MINUS:      return 189;
    case SDLK_PERIOD:     return 190;
    case SDLK_SLASH:      return 191;
    case SDLK_GRAVE:      return 192;
    case SDLK_LEFTBRACKET:  return 219;
    case SDLK_BACKSLASH:    return 220;
    case SDLK_RIGHTBRACKET: return 221;
    case SDLK_APOSTROPHE:   return 222;
    default:
        // 'a'-'z' → 'A'-'Z' (ブラウザは小文字でも 65-90 を返す)
        if (k >= 'a' && k <= 'z') return (uint32_t)(k - 'a' + 'A');
        // 0-9 (ASCII 48-57) はそのまま
        if (k >= '0' && k <= '9') return (uint32_t)k;
        return (uint32_t)k;
    }
}

// ============================================================
// キーボードイベント構築
// ============================================================
JSValue JsEngine::pushKeyboardEvent(const SDL_Event *event, const char *type) {
    const SDL_KeyboardEvent &key = event->key;
    JSValue obj = JS_NewObject(ctx_);

    JS_SetPropertyStr(ctx_, obj, "type", JS_NewString(ctx_, type));

    // key: ブラウザ互換の文字列
    const char *jsKey = sdl_keycode_to_js_key(key.key);
    if (jsKey) {
        JS_SetPropertyStr(ctx_, obj, "key", JS_NewString(ctx_, jsKey));
    } else {
        const char *name = SDL_GetKeyName(key.key);
        JS_SetPropertyStr(ctx_, obj, "key", JS_NewString(ctx_, name ? name : "Unidentified"));
    }

    // code: 物理キー名
    const char *jsCode = sdl_scancode_to_js_code(key.scancode);
    JS_SetPropertyStr(ctx_, obj, "code", JS_NewString(ctx_, jsCode ? jsCode : ""));

    // keyCode (レガシー互換): SDL_Keycode をブラウザ Windows VK code に変換
    uint32_t legacy = sdl_key_to_legacy_keycode(key.key);
    JS_SetPropertyStr(ctx_, obj, "keyCode", JS_NewUint32(ctx_, legacy));
    JS_SetPropertyStr(ctx_, obj, "which",   JS_NewUint32(ctx_, legacy));

    // 修飾キー
    JS_SetPropertyStr(ctx_, obj, "altKey", JS_NewBool(ctx_, (key.mod & SDL_KMOD_ALT) != 0));
    JS_SetPropertyStr(ctx_, obj, "ctrlKey", JS_NewBool(ctx_, (key.mod & SDL_KMOD_CTRL) != 0));
    JS_SetPropertyStr(ctx_, obj, "shiftKey", JS_NewBool(ctx_, (key.mod & SDL_KMOD_SHIFT) != 0));
    JS_SetPropertyStr(ctx_, obj, "metaKey", JS_NewBool(ctx_, (key.mod & SDL_KMOD_GUI) != 0));

    JS_SetPropertyStr(ctx_, obj, "repeat", JS_NewBool(ctx_, key.repeat));

    return obj;
}

// ============================================================
// マウスイベント構築
// ============================================================
JSValue JsEngine::pushMouseEvent(const SDL_Event *event, const char *type) {
    JSValue obj = JS_NewObject(ctx_);

    JS_SetPropertyStr(ctx_, obj, "type", JS_NewString(ctx_, type));

    double cx = 0.0, cy = 0.0;
    if (event->type == SDL_EVENT_MOUSE_MOTION) {
        const SDL_MouseMotionEvent &m = event->motion;
        cx = m.x; cy = m.y;
        JS_SetPropertyStr(ctx_, obj, "movementX", JS_NewFloat64(ctx_, m.xrel));
        JS_SetPropertyStr(ctx_, obj, "movementY", JS_NewFloat64(ctx_, m.yrel));
        // buttons ビットマスク（ブラウザ互換: 1=左, 2=右, 4=中）
        JS_SetPropertyStr(ctx_, obj, "buttons", JS_NewUint32(ctx_, (uint32_t)m.state));
        JS_SetPropertyStr(ctx_, obj, "button", JS_NewInt32(ctx_, 0));
    } else {
        const SDL_MouseButtonEvent &b = event->button;
        cx = b.x; cy = b.y;
        // SDL button: 1=左,2=中,3=右 → ブラウザ button: 0=左,1=中,2=右
        int jsButton = 0;
        switch (b.button) {
        case SDL_BUTTON_LEFT:   jsButton = 0; break;
        case SDL_BUTTON_MIDDLE: jsButton = 1; break;
        case SDL_BUTTON_RIGHT:  jsButton = 2; break;
        case SDL_BUTTON_X1:     jsButton = 3; break;
        case SDL_BUTTON_X2:     jsButton = 4; break;
        }
        JS_SetPropertyStr(ctx_, obj, "button", JS_NewInt32(ctx_, jsButton));
        JS_SetPropertyStr(ctx_, obj, "movementX", JS_NewFloat64(ctx_, 0));
        JS_SetPropertyStr(ctx_, obj, "movementY", JS_NewFloat64(ctx_, 0));
    }
    // ウィンドウ座標 → 論理座標 (ウィンドウが論理サイズと違う大きさのとき。 screen.h)
    {
        SDL_Window *win = SDL_GetWindowFromID(event->type == SDL_EVENT_MOUSE_MOTION ? event->motion.windowID : event->button.windowID);
        screen_window_to_logical(win, (float)cx, (float)cy, &cx, &cy);
        if (event->type == SDL_EVENT_MOUSE_MOTION) {
            double s = screen_window_scale_to_logical(win);
            JS_SetPropertyStr(ctx_, obj, "movementX", JS_NewFloat64(ctx_, event->motion.xrel * s));
            JS_SetPropertyStr(ctx_, obj, "movementY", JS_NewFloat64(ctx_, event->motion.yrel * s));
        }
    }
    // ブラウザ MouseEvent 互換: clientX/Y, pageX/Y, screenX/Y, offsetX/Y, x/y を全部同値で埋める
    // (jsengine ではスクロール / オフセット親要素は無いので同じ値で OK)
    JS_SetPropertyStr(ctx_, obj, "clientX", JS_NewFloat64(ctx_, cx));
    JS_SetPropertyStr(ctx_, obj, "clientY", JS_NewFloat64(ctx_, cy));
    JS_SetPropertyStr(ctx_, obj, "pageX",   JS_NewFloat64(ctx_, cx));
    JS_SetPropertyStr(ctx_, obj, "pageY",   JS_NewFloat64(ctx_, cy));
    JS_SetPropertyStr(ctx_, obj, "screenX", JS_NewFloat64(ctx_, cx));
    JS_SetPropertyStr(ctx_, obj, "screenY", JS_NewFloat64(ctx_, cy));
    JS_SetPropertyStr(ctx_, obj, "offsetX", JS_NewFloat64(ctx_, cx));
    JS_SetPropertyStr(ctx_, obj, "offsetY", JS_NewFloat64(ctx_, cy));
    JS_SetPropertyStr(ctx_, obj, "x",       JS_NewFloat64(ctx_, cx));
    JS_SetPropertyStr(ctx_, obj, "y",       JS_NewFloat64(ctx_, cy));

    // 修飾キー（現在の状態）
    SDL_Keymod mod = SDL_GetModState();
    JS_SetPropertyStr(ctx_, obj, "altKey", JS_NewBool(ctx_, (mod & SDL_KMOD_ALT) != 0));
    JS_SetPropertyStr(ctx_, obj, "ctrlKey", JS_NewBool(ctx_, (mod & SDL_KMOD_CTRL) != 0));
    JS_SetPropertyStr(ctx_, obj, "shiftKey", JS_NewBool(ctx_, (mod & SDL_KMOD_SHIFT) != 0));
    JS_SetPropertyStr(ctx_, obj, "metaKey", JS_NewBool(ctx_, (mod & SDL_KMOD_GUI) != 0));

    return obj;
}

// ============================================================
// ホイールイベント構築
// ============================================================
JSValue JsEngine::pushWheelEvent(const SDL_Event *event) {
    const SDL_MouseWheelEvent &w = event->wheel;
    JSValue obj = JS_NewObject(ctx_);

    JS_SetPropertyStr(ctx_, obj, "type", JS_NewString(ctx_, "wheel"));

    // ブラウザの deltaX/deltaY はピクセル単位（SDL は行単位なので ×100 で近似）
    float dirMul = (w.direction == SDL_MOUSEWHEEL_FLIPPED) ? -1.0f : 1.0f;
    JS_SetPropertyStr(ctx_, obj, "deltaX", JS_NewFloat64(ctx_, w.x * dirMul * 100.0));
    JS_SetPropertyStr(ctx_, obj, "deltaY", JS_NewFloat64(ctx_, -w.y * dirMul * 100.0)); // ブラウザは下方向が正
    JS_SetPropertyStr(ctx_, obj, "deltaZ", JS_NewFloat64(ctx_, 0));

    double mx = 0, my = 0;
    screen_window_to_logical(SDL_GetWindowFromID(w.windowID), w.mouse_x, w.mouse_y, &mx, &my);
    JS_SetPropertyStr(ctx_, obj, "clientX", JS_NewFloat64(ctx_, mx));
    JS_SetPropertyStr(ctx_, obj, "clientY", JS_NewFloat64(ctx_, my));
    JS_SetPropertyStr(ctx_, obj, "pageX",   JS_NewFloat64(ctx_, mx));
    JS_SetPropertyStr(ctx_, obj, "pageY",   JS_NewFloat64(ctx_, my));

    // deltaMode: 0 = DOM_DELTA_PIXEL
    JS_SetPropertyStr(ctx_, obj, "deltaMode", JS_NewInt32(ctx_, 0));

    SDL_Keymod mod = SDL_GetModState();
    JS_SetPropertyStr(ctx_, obj, "altKey", JS_NewBool(ctx_, (mod & SDL_KMOD_ALT) != 0));
    JS_SetPropertyStr(ctx_, obj, "ctrlKey", JS_NewBool(ctx_, (mod & SDL_KMOD_CTRL) != 0));
    JS_SetPropertyStr(ctx_, obj, "shiftKey", JS_NewBool(ctx_, (mod & SDL_KMOD_SHIFT) != 0));
    JS_SetPropertyStr(ctx_, obj, "metaKey", JS_NewBool(ctx_, (mod & SDL_KMOD_GUI) != 0));

    return obj;
}

// ============================================================
// タッチイベント構築
// ============================================================
JSValue JsEngine::pushTouchEvent(const SDL_Event *event, const char *type) {
    const SDL_TouchFingerEvent &t = event->tfinger;
    JSValue obj = JS_NewObject(ctx_);

    JS_SetPropertyStr(ctx_, obj, "type", JS_NewString(ctx_, type));

    // タッチ座標をウィンドウピクセルに変換（SDL3 は正規化 0..1）
    int winW = 1, winH = 1;
    SDL_Window *window = SDL_GetWindowFromID(t.windowID);
    if (window) {
        SDL_GetWindowSize(window, &winW, &winH);
    }
    // ウィンドウ座標 → 論理座標 (screen.h)
    double px = 0, py = 0;
    screen_window_to_logical(window, t.x * winW, t.y * winH, &px, &py);

    // touches 配列（簡易: 現在のタッチ1つ分）
    JSValue touchArr = JS_NewArray(ctx_);
    JSValue touch = JS_NewObject(ctx_);
    JS_SetPropertyStr(ctx_, touch, "identifier", JS_NewFloat64(ctx_, (double)t.fingerID));
    JS_SetPropertyStr(ctx_, touch, "clientX", JS_NewFloat64(ctx_, px));
    JS_SetPropertyStr(ctx_, touch, "clientY", JS_NewFloat64(ctx_, py));
    JS_SetPropertyStr(ctx_, touch, "pageX", JS_NewFloat64(ctx_, px));
    JS_SetPropertyStr(ctx_, touch, "pageY", JS_NewFloat64(ctx_, py));
    JS_SetPropertyStr(ctx_, touch, "force", JS_NewFloat64(ctx_, t.pressure));
    JS_SetPropertyUint32(ctx_, touchArr, 0, touch);

    // touchend では changedTouches に入れ、touches は空
    if (strcmp(type, "touchend") == 0 || strcmp(type, "touchcancel") == 0) {
        JS_SetPropertyStr(ctx_, obj, "changedTouches", touchArr);
        JS_SetPropertyStr(ctx_, obj, "touches", JS_NewArray(ctx_));
    } else {
        // touchstart / touchmove: touches と changedTouches 両方に同じ配列
        JS_SetPropertyStr(ctx_, obj, "changedTouches", JS_DupValue(ctx_, touchArr));
        JS_SetPropertyStr(ctx_, obj, "touches", touchArr);
    }

    return obj;
}

// ============================================================
// PointerEvent (マウス由来)
// ============================================================
// マウスは pointerId=1 固定、pointerType="mouse"、isPrimary=true。
// pressure は button 押下中 0.5 (W3C 仕様の "active button" 既定値)、それ以外 0。
JSValue JsEngine::pushPointerEventFromMouse(const SDL_Event *event, const char *type) {
    // ベースとなる MouseEvent を構築してから pointer 固有プロパティを追加する
    JSValue obj = pushMouseEvent(event, type);

    bool isDown = (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN);
    uint32_t buttons = 0;
    if (event->type == SDL_EVENT_MOUSE_MOTION) {
        buttons = (uint32_t)event->motion.state;
    } else {
        // SDL_BUTTON(x) は SDL3 で SDL_BUTTON_MASK(x)
        buttons = (uint32_t)SDL_GetMouseState(nullptr, nullptr);
    }
    double pressure = isDown ? 0.5 : ((buttons != 0) ? 0.5 : 0.0);

    JS_SetPropertyStr(ctx_, obj, "pointerId",   JS_NewInt32(ctx_, 1));
    JS_SetPropertyStr(ctx_, obj, "pointerType", JS_NewString(ctx_, "mouse"));
    JS_SetPropertyStr(ctx_, obj, "isPrimary",   JS_NewBool(ctx_, 1));
    JS_SetPropertyStr(ctx_, obj, "pressure",    JS_NewFloat64(ctx_, pressure));
    JS_SetPropertyStr(ctx_, obj, "tangentialPressure", JS_NewFloat64(ctx_, 0.0));
    JS_SetPropertyStr(ctx_, obj, "width",       JS_NewFloat64(ctx_, 1.0));
    JS_SetPropertyStr(ctx_, obj, "height",      JS_NewFloat64(ctx_, 1.0));
    JS_SetPropertyStr(ctx_, obj, "tiltX",       JS_NewInt32(ctx_, 0));
    JS_SetPropertyStr(ctx_, obj, "tiltY",       JS_NewInt32(ctx_, 0));
    JS_SetPropertyStr(ctx_, obj, "twist",       JS_NewInt32(ctx_, 0));

    // type を pointer* に上書き
    JS_SetPropertyStr(ctx_, obj, "type", JS_NewString(ctx_, type));
    return obj;
}

// ============================================================
// PointerEvent (タッチ由来)
// ============================================================
// 各指の SDL_FingerEvent を pointerId=fingerID として個別に発火。
// pointerType="touch"、pressure は finger.pressure をそのまま採用。
JSValue JsEngine::pushPointerEventFromTouch(const SDL_Event *event, const char *type) {
    const SDL_TouchFingerEvent &t = event->tfinger;
    JSValue obj = JS_NewObject(ctx_);

    int winW = 1, winH = 1;
    SDL_Window *window = SDL_GetWindowFromID(t.windowID);
    if (window) SDL_GetWindowSize(window, &winW, &winH);
    double px = 0, py = 0;
    screen_window_to_logical(window, t.x * winW, t.y * winH, &px, &py);
    double ts = screen_window_scale_to_logical(window);

    JS_SetPropertyStr(ctx_, obj, "type",        JS_NewString(ctx_, type));
    JS_SetPropertyStr(ctx_, obj, "clientX",     JS_NewFloat64(ctx_, px));
    JS_SetPropertyStr(ctx_, obj, "clientY",     JS_NewFloat64(ctx_, py));
    JS_SetPropertyStr(ctx_, obj, "screenX",     JS_NewFloat64(ctx_, px));
    JS_SetPropertyStr(ctx_, obj, "screenY",     JS_NewFloat64(ctx_, py));
    JS_SetPropertyStr(ctx_, obj, "pageX",       JS_NewFloat64(ctx_, px));
    JS_SetPropertyStr(ctx_, obj, "pageY",       JS_NewFloat64(ctx_, py));
    JS_SetPropertyStr(ctx_, obj, "movementX",   JS_NewFloat64(ctx_, t.dx * winW * ts));
    JS_SetPropertyStr(ctx_, obj, "movementY",   JS_NewFloat64(ctx_, t.dy * winH * ts));
    JS_SetPropertyStr(ctx_, obj, "button",      JS_NewInt32(ctx_, 0));
    bool isUp = (event->type == SDL_EVENT_FINGER_UP || event->type == SDL_EVENT_FINGER_CANCELED);
    JS_SetPropertyStr(ctx_, obj, "buttons",     JS_NewUint32(ctx_, isUp ? 0u : 1u));

    // タッチ固有: identifier (1 から始まる正の整数 / fingerID をオフセットして pointerId と一致させる)
    int64_t pid = (int64_t)t.fingerID + 2; // mouse=1 と衝突しないように +2
    JS_SetPropertyStr(ctx_, obj, "pointerId",   JS_NewInt64(ctx_, pid));
    JS_SetPropertyStr(ctx_, obj, "pointerType", JS_NewString(ctx_, "touch"));
    JS_SetPropertyStr(ctx_, obj, "isPrimary",   JS_NewBool(ctx_, 1));
    JS_SetPropertyStr(ctx_, obj, "pressure",    JS_NewFloat64(ctx_, t.pressure));
    JS_SetPropertyStr(ctx_, obj, "tangentialPressure", JS_NewFloat64(ctx_, 0.0));
    JS_SetPropertyStr(ctx_, obj, "width",       JS_NewFloat64(ctx_, 1.0));
    JS_SetPropertyStr(ctx_, obj, "height",      JS_NewFloat64(ctx_, 1.0));
    JS_SetPropertyStr(ctx_, obj, "tiltX",       JS_NewInt32(ctx_, 0));
    JS_SetPropertyStr(ctx_, obj, "tiltY",       JS_NewInt32(ctx_, 0));
    JS_SetPropertyStr(ctx_, obj, "twist",       JS_NewInt32(ctx_, 0));

    SDL_Keymod mod = SDL_GetModState();
    JS_SetPropertyStr(ctx_, obj, "altKey",   JS_NewBool(ctx_, (mod & SDL_KMOD_ALT) != 0));
    JS_SetPropertyStr(ctx_, obj, "ctrlKey",  JS_NewBool(ctx_, (mod & SDL_KMOD_CTRL) != 0));
    JS_SetPropertyStr(ctx_, obj, "shiftKey", JS_NewBool(ctx_, (mod & SDL_KMOD_SHIFT) != 0));
    JS_SetPropertyStr(ctx_, obj, "metaKey",  JS_NewBool(ctx_, (mod & SDL_KMOD_GUI) != 0));

    return obj;
}

// ============================================================
// SDL イベント → JS イベントディスパッチ
// ============================================================
// マウス/タッチ系は従来の mouse*/touch* に加えて pointer* も発火する。
// (browser_shim.js での pointer→mouse マッピングを廃止し、ネイティブで両方発火させる)
void JsEngine::handleEvent(const SDL_Event *event) {
    if (!ctx_) return;

    switch (event->type) {
    case SDL_EVENT_KEY_DOWN:
        dispatchEvent("keydown", pushKeyboardEvent(event, "keydown"));
        break;
    case SDL_EVENT_KEY_UP:
        dispatchEvent("keyup", pushKeyboardEvent(event, "keyup"));
        break;
    case SDL_EVENT_MOUSE_MOTION:
        dispatchEvent("mousemove",   pushMouseEvent(event, "mousemove"));
        dispatchEvent("pointermove", pushPointerEventFromMouse(event, "pointermove"));
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        dispatchEvent("mousedown",   pushMouseEvent(event, "mousedown"));
        dispatchEvent("pointerdown", pushPointerEventFromMouse(event, "pointerdown"));
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        dispatchEvent("mouseup",   pushMouseEvent(event, "mouseup"));
        dispatchEvent("pointerup", pushPointerEventFromMouse(event, "pointerup"));
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        dispatchEvent("wheel", pushWheelEvent(event));
        break;
    case SDL_EVENT_FINGER_DOWN:
        dispatchEvent("touchstart", pushTouchEvent(event, "touchstart"));
        dispatchEvent("pointerdown", pushPointerEventFromTouch(event, "pointerdown"));
        break;
    case SDL_EVENT_FINGER_MOTION:
        dispatchEvent("touchmove", pushTouchEvent(event, "touchmove"));
        dispatchEvent("pointermove", pushPointerEventFromTouch(event, "pointermove"));
        break;
    case SDL_EVENT_FINGER_UP:
        dispatchEvent("touchend", pushTouchEvent(event, "touchend"));
        dispatchEvent("pointerup", pushPointerEventFromTouch(event, "pointerup"));
        break;
    case SDL_EVENT_FINGER_CANCELED:
        dispatchEvent("touchcancel", pushTouchEvent(event, "touchcancel"));
        dispatchEvent("pointercancel", pushPointerEventFromTouch(event, "pointercancel"));
        break;
    case SDL_EVENT_GAMEPAD_ADDED:
    case SDL_EVENT_GAMEPAD_REMOVED:
        webgamepad_handleEvent(event);
        break;
    default:
        break;
    }
}

void JsEngine::done() {
    if (!ctx_) return;

    // グローバルに done 関数があれば呼び出す
    JSValue global = JS_GetGlobalObject(ctx_);
    JSValue doneFn = JS_GetPropertyStr(ctx_, global, "done");
    if (JS_IsFunction(ctx_, doneFn)) {
        JSValue result = JS_Call(ctx_, doneFn, JS_UNDEFINED, 0, nullptr);
        if (JS_IsException(result)) {
            log_exception(ctx_, "JS done error");
        }
        JS_FreeValue(ctx_, result);
    }
    JS_FreeValue(ctx_, doneFn);
    JS_FreeValue(ctx_, global);

    // 残っているタイマーのコールバックを解放
    for (auto &t : g_timers) {
        if (!t.cancelled) {
            JS_FreeValue(ctx_, t.callback);
        }
    }
    g_timers.clear();
    g_timerNextId = 1;

    // 内部で自分自身を保持している (selfHold) WebAudio オブジェクトを放出。
    // 通常の JS_FreeContext 経由では自己ループ参照のため refcount が 0 にならず、
    // JS_FreeRuntime で「未解放 object あり」assert を発火する。
    webaudio_release_self_holds(ctx_);

    // 循環参照 (JS 側で A.x = A のような自己/相互参照) は refcount だけでは 0 にならない。
    // JS_RunGC で mark-and-sweep を走らせて gc_obj_list を回収する。
    // 多段の循環チェーン (A→B→C→A 等) は 1 回の GC で全部回収できないことがあるので複数回回す。
    for (int i = 0; i < 5; i++) JS_RunGC(rt_);
    JS_FreeContext(ctx_);
    ctx_ = nullptr;
    for (int i = 0; i < 5; i++) JS_RunGC(rt_);
#ifndef NDEBUG
    // Debug ビルド (ENABLE_DUMPS 有効) ではリークが残ると abort 前に
    // どの object/string が残っているかを stderr に dump する。
    JS_SetDumpFlags(rt_, JS_DUMP_LEAKS);
#endif
    JS_FreeRuntime(rt_);
    rt_ = nullptr;
    SDL_Log("JsEngine destroyed");
}
