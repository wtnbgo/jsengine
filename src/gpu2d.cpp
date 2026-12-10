// ============================================================
// GPU 版の描画 (JSENGINE_RENDER=GPU)。 説明は gpu2d.h
//
// JS API (global `gpu`):
//   gpu.width / gpu.height                  画面 (描画先) の大きさ (ピクセル)
//   gpu.clear(r, g, b, a)                   画面を塗りつぶす (0〜1、 既定は黒)
//   gpu.fillRect(x, y, w, h, color)         色は [r,g,b,a] (0〜1) か 0xRRGGBB / 0xAARRGGBB の数値
//   gpu.drawTexture(src, dx, dy [, dw, dh] [, opts])
//       src = Canvas2D / GpuTexture / {width,height,data} (Image・ImageBitmap)
//       opts = { sx, sy, sw, sh, opacity, blend: "alpha"|"add"|"multiply"|"screen"|"opaque" }
//   gpu.setMatrix(a, b, c, d, e, f) / gpu.resetMatrix()   以降の描画に掛ける 2D アフィン
//   gpu.setClipRect(x, y, w, h) / gpu.clearClipRect()     画面座標の矩形で切る
//   gpu.createTexture(w, h) / gpu.createTexture(imageLike) / gpu.loadTexture(path) -> GpuTexture
//   GpuTexture: width / height / update(data [, x, y, w, h]) / release()
//       data は R,G,B,A (α は掛けていない) の ArrayBuffer / TypedArray。 内部では α を掛けて持つ
//   gpu.backend                             SDL_GPU のドライバ名 ("vulkan" / "direct3d12" / ...)
//   gpu.drawMesh({ positions, uvs, colors, indices, texture, blend, opacity, strip })
//       任意の 2D メッシュ。 positions / uvs は x,y の組 (Float32Array か Array)、 colors は頂点色
//       (Uint32Array、 メモリ上 R,G,B,A で α 掛け済み)、 indices は三角形の列 (省略時 0,1,2,...)。
//       外部描画部へ渡す関数表 (kzgpu_host_api::drawMesh2D) と同じ経路で描く
//   gpu.stats                               直前のフレームの { drawCalls, quads }
//
// 描画はまとめて送る: 続けて同じテクスチャ・合成で描く四角形は 1 回の描画になる。
// テクスチャの更新・切り抜きの変更・フレームの終わりで積んだ分を送る。
//
// テクスチャは全部 α を掛け済み (premultiplied) で持ち、 PREMULTIPLIED で合成する。
// Canvas2D (ThorVG の ARGB8888) も premultiplied なので、 そのまま同じ扱いになる。
// ============================================================
#ifdef JSENGINE_RENDER_GPU

#include "gpu2d.h"
#include "canvas2d.h"
#include "screen.h"
#include "jsengine.hpp"
#include "GpuDevice.h"
#include "GpuDeviceSDL.h"
#include "GpuHost.h"
#include "GpuMesh2D.h"
#include "GpuHostApi.h"
#include <SDL3_image/SDL_image.h>
#include <memory>
#include <vector>
#include <cstring>
#include <cmath>
#include <type_traits>

using namespace TVPGpu;

namespace {

struct Gpu2DState {
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    Device *dev = nullptr;
    std::unique_ptr<Mesh2DRenderer> mesh;
    std::unique_ptr<Texture> screen;        // 画面用オフスクリーン (RGBA8)
    std::unique_ptr<Texture> screenDS;      // ステンシル (D32F_S8)
    SDL_Texture *screenWrap = nullptr;      // screen を SDL_Renderer のテクスチャとして包んだもの
    uint32_t sw = 0, sh = 0;
    bool inFrame = false;
    float matrix[6] = { 1, 0, 0, 1, 0, 0 };
    bool clip = false;
    Rect clipRect = { 0, 0, 0, 0 };

    // まとめ描画: 続けて同じテクスチャ・合成で描く四角形は 1 項目にまとめ、
    // テクスチャの更新・切り抜きの変更・フレームの終わりで一度に送る
    std::vector<float> pos, uv;
    std::vector<uint32_t> col, idx;
    std::vector<kzgpu_mesh2d_item> items;
    std::vector<void*> temps;        // 描いたら捨てるテクスチャ (Image などをその場で作ったもの)
    uint32_t drawCalls = 0, quads = 0;           // 今のフレーム
    uint32_t lastDrawCalls = 0, lastQuads = 0;   // 直前のフレーム
};
Gpu2DState *g = nullptr;

JSClassID g_tex_class_id;

struct GpuTex {
    void *tex = nullptr;
    uint32_t w = 0, h = 0;
};

void flush_batch();
void tex_release(GpuTex *t) {
    if (t && t->tex) {
        flush_batch();
        if (g && g->mesh) g->mesh->ReleaseTexture(t->tex);
        t->tex = nullptr;
    }
}

void js_tex_finalizer(JSRuntime *, JSValue val) {
    auto *t = static_cast<GpuTex*>(JS_GetOpaque(val, g_tex_class_id));
    tex_release(t);
    delete t;
}
JSClassDef g_tex_class = { "GpuTexture", js_tex_finalizer };

// ------------------------------------------------------------
// 画面用オフスクリーン
// ------------------------------------------------------------
void destroy_screen() {
    if (!g) return;
    if (g->screenWrap) SDL_DestroyTexture(g->screenWrap);
    g->screenWrap = nullptr;
    g->screen.reset();
    g->screenDS.reset();
    g->sw = g->sh = 0;
}

bool ensure_screen() {
    // 画面用オフスクリーンは論理サイズで作る (ウィンドウの実サイズとは別。 出すときに拡大縮小する。 screen.h)
    int w = screen_logical_width(), h = screen_logical_height();
    if (w <= 0 || h <= 0) return false;
    if (g->screen && g->sw == (uint32_t)w && g->sh == (uint32_t)h) return true;
    destroy_screen();
    TextureDesc d;
    d.width = w; d.height = h; d.format = TextureFormat::RGBA8; d.renderTarget = true;
    g->screen = g->dev->CreateTexture(d);
    TextureDesc sd;
    sd.width = w; sd.height = h; sd.format = TextureFormat::D32F_S8; sd.renderTarget = true;
    g->screenDS = g->dev->CreateTexture(sd);
    if (!g->screen) return false;
    g->sw = w; g->sh = h;

    SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, GetSDLPixelFormat(g->screen.get()));
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STATIC);
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, w);
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, h);
    SDL_SetPointerProperty(p, SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, g->screen->NativeHandle());
    g->screenWrap = SDL_CreateTextureWithProperties(g->renderer, p);
    SDL_DestroyProperties(p);
    if (!g->screenWrap) {
        SDL_LogError(SDL_LOG_CATEGORY_RENDER, "gpu2d: cannot wrap the screen texture: %s", SDL_GetError());
        return false;
    }
    SDL_SetTextureBlendMode(g->screenWrap, SDL_BLENDMODE_NONE);
    SDL_SetTextureScaleMode(g->screenWrap, SDL_SCALEMODE_LINEAR);
    return true;
}

// ------------------------------------------------------------
// まとめ描画
// ------------------------------------------------------------
const uint32_t kMaxBatchQuads = 16384;

void flush_batch() {
    if (!g) return;
    if (!g->items.empty() && g->inFrame && g->mesh) {
        kzgpu_mesh2d_batch b = {};
        b.size = sizeof(b); b.itemSize = sizeof(kzgpu_mesh2d_item);
        b.matrix[0] = 1; b.matrix[3] = 1;    // 行列は頂点に掛け済み
        b.opacity = 1.0f;                    // 不透明度は頂点色に入れ済み
        b.positions = g->pos.data(); b.texCoords = g->uv.data(); b.colors = g->col.data();
        b.vertexCount = (uint32_t)(g->pos.size() / 2);
        b.indices = g->idx.data(); b.indexCount = (uint32_t)g->idx.size();
        b.items = g->items.data(); b.itemCount = (uint32_t)g->items.size();

        DrawTarget tg;
        tg.target = g->screen.get();
        tg.width = g->sw; tg.height = g->sh;
        tg.depthStencil = g->screenDS.get();
        tg.clip = g->clip;
        tg.clipRect = g->clipRect;
        g->mesh->Draw(tg, b);
        g->drawCalls += g->mesh->LastDrawn();
    }
    g->pos.clear(); g->uv.clear(); g->col.clear(); g->idx.clear(); g->items.clear();
    if (g->mesh) for (void *t : g->temps) g->mesh->ReleaseTexture(t);
    g->temps.clear();
}

// 外部描画部 (関数表 kzgpu_host_api / gpu.drawMesh) に見せる描画先を今の状態に合わせる。
// 描画部が描く前・テクスチャを書き換える前には、 積んである描画を先に送る
void sync_host_target() {
    if (!g || !g->inFrame) return;
    DrawTarget tg;
    tg.target = g->screen.get();
    tg.width = g->sw; tg.height = g->sh;
    tg.depthStencil = g->screenDS.get();
    tg.clip = g->clip;
    tg.clipRect = g->clipRect;
    tg.SetAffine(g->matrix);
    SetCurrentTarget(tg, [] { flush_batch(); });
}

// 四角形を積む。 color はメモリ上 R,G,B,A で、 α を掛け済み (PREMULTIPLIED で合成する)
void draw_quad(void *tex, float dx, float dy, float dw, float dh,
               float u0, float v0, float u1, float v1,
               uint32_t color, uint32_t blend) {
    if (!g || !g->inFrame || !g->mesh) return;
    if (g->quads && (g->pos.size() / 8) >= kMaxBatchQuads) flush_batch();
    const float *m = g->matrix;
    const float xs[4] = { dx, dx + dw, dx, dx + dw }, ys[4] = { dy, dy, dy + dh, dy + dh };
    const float us[4] = { u0, u1, u0, u1 }, vs[4] = { v0, v0, v1, v1 };
    const uint32_t base = (uint32_t)(g->pos.size() / 2);
    for (int k = 0; k < 4; k++) {
        g->pos.push_back(m[0] * xs[k] + m[2] * ys[k] + m[4]);
        g->pos.push_back(m[1] * xs[k] + m[3] * ys[k] + m[5]);
        g->uv.push_back(us[k]); g->uv.push_back(vs[k]);
        g->col.push_back(color);
    }
    const uint32_t q[6] = { base, base + 1, base + 2, base + 2, base + 1, base + 3 };
    const uint32_t first = (uint32_t)g->idx.size();
    g->idx.insert(g->idx.end(), q, q + 6);
    if (!g->items.empty() && g->items.back().texture == tex && g->items.back().blend == blend) {
        g->items.back().indexCount += 6;
    } else {
        kzgpu_mesh2d_item it = {};
        it.type = KZGPU_MESH2D_ITEM_DRAW;
        it.texture = tex;
        it.blend = blend;
        it.colorScale = 1.0f;
        it.firstIndex = first;
        it.indexCount = 6;
        g->items.push_back(it);
    }
    g->quads++;
}

// 不透明度 o の白 (α 掛け済み)
uint32_t opacity_color(double o) {
    o = o < 0 ? 0 : o > 1 ? 1 : o;
    uint32_t v = (uint32_t)std::lround(o * 255.0);
    return v | (v << 8) | (v << 16) | (v << 24);
}

uint32_t parse_blend(JSContext *ctx, JSValueConst opts, uint32_t def) {
    JSValue v = JS_GetPropertyStr(ctx, opts, "blend");
    uint32_t r = def;
    if (JS_IsString(v)) {
        const char *s = JS_ToCString(ctx, v);
        if (s) {
            if      (!strcmp(s, "add"))      r = KZGPU_MESH2D_BLEND_ADD;
            else if (!strcmp(s, "multiply")) r = KZGPU_MESH2D_BLEND_MULTIPLY;
            else if (!strcmp(s, "screen"))   r = KZGPU_MESH2D_BLEND_SCREEN;
            else if (!strcmp(s, "opaque"))   r = KZGPU_MESH2D_BLEND_OPAQUE;
            JS_FreeCString(ctx, s);
        }
    }
    JS_FreeValue(ctx, v);
    return r;
}

double get_num(JSContext *ctx, JSValueConst obj, const char *name, double def) {
    JSValue v = JS_GetPropertyStr(ctx, obj, name);
    double r = def;
    if (JS_IsNumber(v)) JS_ToFloat64(ctx, &r, v);
    JS_FreeValue(ctx, v);
    return r;
}

// 色: [r,g,b,a] (0〜1) か数値 (0xRRGGBB / 0xAARRGGBB)。 返すのはメモリ上 R,G,B,A の uint32
uint32_t parse_color(JSContext *ctx, JSValueConst v) {
    auto to8 = [](double x) { x = x < 0 ? 0 : x > 1 ? 1 : x; return (uint32_t)std::lround(x * 255.0); };
    if (JS_IsArray(v)) {
        double c[4] = { 0, 0, 0, 1 };
        for (uint32_t i = 0; i < 4; i++) {
            JSValue e = JS_GetPropertyUint32(ctx, v, i);
            if (JS_IsNumber(e)) JS_ToFloat64(ctx, &c[i], e);
            JS_FreeValue(ctx, e);
        }
        return to8(c[0]) | (to8(c[1]) << 8) | (to8(c[2]) << 16) | (to8(c[3]) << 24);
    }
    if (JS_IsNumber(v)) {
        double d = 0; JS_ToFloat64(ctx, &d, v);
        uint32_t n = (uint32_t)(int64_t)d;
        uint32_t a = n > 0xFFFFFFu ? (n >> 24) & 0xFF : 0xFF;
        return ((n >> 16) & 0xFF) | (((n >> 8) & 0xFF) << 8) | ((n & 0xFF) << 16) | (a << 24);
    }
    return 0xFFFFFFFFu;
}

// RGBA (straight) を premultiplied にして送る
bool upload_straight_rgba(void *tex, uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t *src, size_t len) {
    if (!g || !g->mesh || !tex || len < (size_t)w * h * 4) return false;
    flush_batch();   // 積んである描画が書き換え前の中身で描かれるように
    std::vector<uint8_t> buf((size_t)w * h * 4);
    for (size_t i = 0, n = (size_t)w * h; i < n; i++) {
        const uint8_t *s = src + i * 4;
        uint8_t *d = buf.data() + i * 4;
        uint32_t a = s[3];
        d[0] = (uint8_t)((s[0] * a + 127) / 255);
        d[1] = (uint8_t)((s[1] * a + 127) / 255);
        d[2] = (uint8_t)((s[2] * a + 127) / 255);
        d[3] = (uint8_t)a;
    }
    return g->mesh->UpdateTexture(tex, x, y, w, h, buf.data(), (int32_t)(w * 4), KZGPU_MESH2D_PIXEL_RGBA);
}

// ArrayBuffer / TypedArray の中身
const uint8_t *get_bytes(JSContext *ctx, JSValueConst v, size_t *len) {
    size_t off = 0, blen = 0, bpe = 0;
    JSValue ab = JS_GetTypedArrayBuffer(ctx, v, &off, &blen, &bpe);
    if (!JS_IsException(ab)) {
        size_t total = 0;
        uint8_t *p = JS_GetArrayBuffer(ctx, &total, ab);
        JS_FreeValue(ctx, ab);
        if (!p) return nullptr;
        *len = blen;
        return p + off;
    }
    JS_FreeValue(ctx, JS_GetException(ctx));
    uint8_t *p = JS_GetArrayBuffer(ctx, len, v);
    if (!p) JS_FreeValue(ctx, JS_GetException(ctx));
    return p;
}

JSValue new_tex_object(JSContext *ctx, void *tex, uint32_t w, uint32_t h) {
    JSValue obj = JS_NewObjectClass(ctx, g_tex_class_id);
    auto *t = new GpuTex();
    t->tex = tex; t->w = w; t->h = h;
    JS_SetOpaque(obj, t);
    return obj;
}

// {width, height, data} (Image / ImageBitmap) からテクスチャを作る
void *create_from_image_like(JSContext *ctx, JSValueConst v, uint32_t *w, uint32_t *h) {
    if (!g || !g->mesh || !JS_IsObject(v)) return nullptr;
    uint32_t iw = (uint32_t)get_num(ctx, v, "width", 0), ih = (uint32_t)get_num(ctx, v, "height", 0);
    if (!iw || !ih) return nullptr;
    JSValue data = JS_GetPropertyStr(ctx, v, "data");
    size_t len = 0;
    const uint8_t *p = get_bytes(ctx, data, &len);
    void *tex = nullptr;
    if (p && len >= (size_t)iw * ih * 4) {
        tex = g->mesh->CreateTexture(iw, ih, KZGPU_MESH2D_TEXTURE_RGBA);
        if (tex && !upload_straight_rgba(tex, 0, 0, iw, ih, p, len)) {
            g->mesh->ReleaseTexture(tex); tex = nullptr;
        }
    }
    JS_FreeValue(ctx, data);
    *w = iw; *h = ih;
    return tex;
}

// ------------------------------------------------------------
// JS: gpu.*
// ------------------------------------------------------------
JSValue js_clear(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
    if (!g || !g->inFrame) return JS_UNDEFINED;
    double c[4] = { 0, 0, 0, 1 };
    for (int i = 0; i < 4 && i < argc; i++) JS_ToFloat64(ctx, &c[i], argv[i]);
    const float f[4] = { (float)c[0], (float)c[1], (float)c[2], (float)c[3] };
    // 積んである描画は塗りつぶしで消えるので捨てる
    g->pos.clear(); g->uv.clear(); g->col.clear(); g->idx.clear(); g->items.clear();
    flush_batch();
    g->dev->ClearColor(f);
    return JS_UNDEFINED;
}

JSValue js_fillRect(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
    if (argc < 4) return JS_UNDEFINED;
    double r[4];
    for (int i = 0; i < 4; i++) JS_ToFloat64(ctx, &r[i], argv[i]);
    uint32_t col = argc > 4 ? parse_color(ctx, argv[4]) : 0xFFFFFFFFu;
    // 白テクスチャ × 頂点色。 α を掛けてテクスチャと同じ PREMULTIPLIED で合成する
    uint32_t a = col >> 24;
    auto mul = [a](uint32_t c) { return (c * a + 127) / 255; };
    col = mul(col & 0xFF) | (mul((col >> 8) & 0xFF) << 8) | (mul((col >> 16) & 0xFF) << 16) | (a << 24);
    draw_quad(nullptr, (float)r[0], (float)r[1], (float)r[2], (float)r[3], 0, 0, 1, 1,
              col, KZGPU_MESH2D_BLEND_PREMULTIPLIED);
    return JS_UNDEFINED;
}

JSValue js_drawTexture(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
    if (argc < 3 || !g || !g->inFrame) return JS_UNDEFINED;
    void *tex = nullptr;
    uint32_t tw = 0, th = 0;
    void *temp = nullptr;   // Image などをその場でテクスチャにしたもの (描いたら捨てる)
    if (auto *t = static_cast<GpuTex*>(JS_GetOpaque(argv[0], g_tex_class_id))) {
        tex = t->tex; tw = t->w; th = t->h;
    } else if ((tex = canvas2d_gpu_texture(ctx, argv[0], &tw, &th)) != nullptr) {
    } else {
        temp = tex = create_from_image_like(ctx, argv[0], &tw, &th);
    }
    if (!tex || !tw || !th) return JS_UNDEFINED;

    double dx = 0, dy = 0;
    JS_ToFloat64(ctx, &dx, argv[1]);
    JS_ToFloat64(ctx, &dy, argv[2]);
    double dw = tw, dh = th;
    int optIdx = 3;
    if (argc >= 5 && JS_IsNumber(argv[3]) && JS_IsNumber(argv[4])) {
        JS_ToFloat64(ctx, &dw, argv[3]);
        JS_ToFloat64(ctx, &dh, argv[4]);
        optIdx = 5;
    }
    double sx = 0, sy = 0, sw = tw, sh = th, opacity = 1;
    uint32_t blend = KZGPU_MESH2D_BLEND_PREMULTIPLIED;
    if (argc > optIdx && JS_IsObject(argv[optIdx])) {
        JSValueConst o = argv[optIdx];
        sx = get_num(ctx, o, "sx", 0); sy = get_num(ctx, o, "sy", 0);
        sw = get_num(ctx, o, "sw", tw); sh = get_num(ctx, o, "sh", th);
        opacity = get_num(ctx, o, "opacity", 1);
        blend = parse_blend(ctx, o, blend);
    }
    // 乗算・スクリーンは α を掛けた色を前提にしているので、 掛け済みテクスチャならそのまま使える。
    // 不透明度は頂点色 (o,o,o,o) で掛ける (掛け済みの色は rgb ごと縮める)
    draw_quad(tex, (float)dx, (float)dy, (float)dw, (float)dh,
              (float)(sx / tw), (float)(sy / th), (float)((sx + sw) / tw), (float)((sy + sh) / th),
              opacity_color(opacity), blend);
    if (temp) g->temps.push_back(temp);
    return JS_UNDEFINED;
}

JSValue js_setMatrix(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
    if (!g) return JS_UNDEFINED;
    double m[6] = { 1, 0, 0, 1, 0, 0 };
    for (int i = 0; i < 6 && i < argc; i++) JS_ToFloat64(ctx, &m[i], argv[i]);
    for (int i = 0; i < 6; i++) g->matrix[i] = (float)m[i];
    sync_host_target();
    return JS_UNDEFINED;
}
JSValue js_resetMatrix(JSContext *, JSValueConst, int, JSValueConst *) {
    if (g) { const float id[6] = { 1, 0, 0, 1, 0, 0 }; memcpy(g->matrix, id, sizeof(id)); sync_host_target(); }
    return JS_UNDEFINED;
}
JSValue js_setClipRect(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
    if (!g || argc < 4) return JS_UNDEFINED;
    int32_t r[4];
    for (int i = 0; i < 4; i++) JS_ToInt32(ctx, &r[i], argv[i]);
    Rect nr = { r[0], r[1], r[2] < 0 ? 0 : r[2], r[3] < 0 ? 0 : r[3] };
    if (g->clip && nr.x == g->clipRect.x && nr.y == g->clipRect.y && nr.w == g->clipRect.w && nr.h == g->clipRect.h)
        return JS_UNDEFINED;
    flush_batch();
    g->clip = true;
    g->clipRect = nr;
    sync_host_target();
    return JS_UNDEFINED;
}
JSValue js_clearClipRect(JSContext *, JSValueConst, int, JSValueConst *) {
    if (g && g->clip) { flush_batch(); g->clip = false; sync_host_target(); }
    return JS_UNDEFINED;
}

JSValue js_createTexture(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
    if (!g || !g->mesh || argc < 1) return JS_NULL;
    void *tex = nullptr;
    uint32_t w = 0, h = 0;
    if (JS_IsObject(argv[0])) {
        tex = create_from_image_like(ctx, argv[0], &w, &h);
    } else if (argc >= 2) {
        JS_ToUint32(ctx, &w, argv[0]);
        JS_ToUint32(ctx, &h, argv[1]);
        tex = g->mesh->CreateTexture(w, h, KZGPU_MESH2D_TEXTURE_RGBA);
    }
    if (!tex) return JS_NULL;
    return new_tex_object(ctx, tex, w, h);
}

JSValue js_loadTexture(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
    if (!g || !g->mesh || argc < 1) return JS_NULL;
    const char *p = JS_ToCString(ctx, argv[0]);
    if (!p) return JS_EXCEPTION;
    JsEngine *eng = JsEngine::getInstance();
    std::string path = eng ? eng->resolvePath(p) : std::string(p);
    JS_FreeCString(ctx, p);
    SDL_Surface *s = IMG_Load(path.c_str());
    if (!s) return JS_ThrowInternalError(ctx, "gpu.loadTexture: %s: %s", path.c_str(), SDL_GetError());
    SDL_Surface *c = SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(s);
    if (!c) return JS_ThrowInternalError(ctx, "gpu.loadTexture: convert failed: %s", SDL_GetError());
    void *tex = g->mesh->CreateTexture(c->w, c->h, KZGPU_MESH2D_TEXTURE_RGBA);
    bool ok = false;
    if (tex) {
        std::vector<uint8_t> packed((size_t)c->w * c->h * 4);
        for (int y = 0; y < c->h; y++)
            memcpy(&packed[(size_t)y * c->w * 4], (const uint8_t*)c->pixels + (size_t)y * c->pitch, (size_t)c->w * 4);
        ok = upload_straight_rgba(tex, 0, 0, c->w, c->h, packed.data(), packed.size());
    }
    uint32_t w = c->w, h = c->h;
    SDL_DestroySurface(c);
    if (!ok) { if (tex) g->mesh->ReleaseTexture(tex); return JS_NULL; }
    return new_tex_object(ctx, tex, w, h);
}

JSValue js_get_width(JSContext *ctx, JSValueConst, int, JSValueConst *) {
    return JS_NewInt32(ctx, screen_logical_width());
}
JSValue js_get_height(JSContext *ctx, JSValueConst, int, JSValueConst *) {
    return JS_NewInt32(ctx, screen_logical_height());
}

// 数の並び (TypedArray / ArrayBuffer / Array) を読む
template <class T>
bool read_numbers(JSContext *ctx, JSValueConst v, std::vector<T> &out) {
    out.clear();
    if (JS_IsUndefined(v) || JS_IsNull(v)) return false;
    if (JS_IsArray(v)) {
        int64_t n = 0;
        JSValue len = JS_GetPropertyStr(ctx, v, "length");
        JS_ToInt64(ctx, &n, len);
        JS_FreeValue(ctx, len);
        out.resize((size_t)n);
        for (int64_t i = 0; i < n; i++) {
            JSValue e = JS_GetPropertyUint32(ctx, v, (uint32_t)i);
            double d = 0; JS_ToFloat64(ctx, &d, e);
            JS_FreeValue(ctx, e);
            out[(size_t)i] = (T)(std::is_floating_point<T>::value ? d : (double)(int64_t)d);
        }
        return true;
    }
    size_t len = 0;
    const uint8_t *p = get_bytes(ctx, v, &len);
    if (!p) return false;
    out.resize(len / sizeof(T));
    memcpy(out.data(), p, out.size() * sizeof(T));
    return true;
}

// gpu.drawMesh({ positions, uvs, colors, indices, texture, blend, opacity, strip })
//   関数表 (kzgpu_host_api::drawMesh2D) の上に載せている (外部描画部と同じ経路)
JSValue js_drawMesh(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
    if (!g || !g->inFrame || argc < 1 || !JS_IsObject(argv[0])) return JS_FALSE;
    JSValueConst o = argv[0];
    std::vector<float> pos, uv;
    std::vector<uint32_t> col, idx;
    JSValue v = JS_GetPropertyStr(ctx, o, "positions"); read_numbers(ctx, v, pos); JS_FreeValue(ctx, v);
    v = JS_GetPropertyStr(ctx, o, "uvs");       read_numbers(ctx, v, uv);  JS_FreeValue(ctx, v);
    v = JS_GetPropertyStr(ctx, o, "colors");    bool hasCol = read_numbers(ctx, v, col); JS_FreeValue(ctx, v);
    v = JS_GetPropertyStr(ctx, o, "indices");   bool hasIdx = read_numbers(ctx, v, idx); JS_FreeValue(ctx, v);
    const uint32_t vc = (uint32_t)(pos.size() / 2);
    if (!vc) return JS_FALSE;
    uv.resize((size_t)vc * 2, 0.0f);
    if (hasCol && col.size() < vc) col.resize(vc, 0xFFFFFFFFu);
    if (!hasIdx) { idx.resize(vc); for (uint32_t i = 0; i < vc; i++) idx[i] = i; }

    void *tex = nullptr;
    uint32_t tw = 0, th = 0;
    void *temp = nullptr;
    v = JS_GetPropertyStr(ctx, o, "texture");
    if (auto *t = static_cast<GpuTex*>(JS_GetOpaque(v, g_tex_class_id))) tex = t->tex;
    else if (JS_IsObject(v) && !(tex = canvas2d_gpu_texture(ctx, v, &tw, &th)))
        temp = tex = create_from_image_like(ctx, v, &tw, &th);
    JS_FreeValue(ctx, v);

    kzgpu_mesh2d_item it = {};
    it.type = KZGPU_MESH2D_ITEM_DRAW;
    it.texture = tex;
    it.blend = parse_blend(ctx, o, KZGPU_MESH2D_BLEND_PREMULTIPLIED);
    it.colorScale = 1.0f;
    it.indexCount = (uint32_t)idx.size();
    v = JS_GetPropertyStr(ctx, o, "strip");
    if (JS_ToBool(ctx, v) > 0) it.flags |= KZGPU_MESH2D_FLAG_TRIANGLE_STRIP;
    JS_FreeValue(ctx, v);

    kzgpu_mesh2d_batch b = {};
    b.size = sizeof(b); b.itemSize = sizeof(it);
    b.matrix[0] = 1; b.matrix[3] = 1;   // gpu.setMatrix は描画先の行列として効く
    b.opacity = 1.0f;
    b.positions = pos.data(); b.texCoords = uv.data();
    b.colors = hasCol ? col.data() : nullptr;
    b.vertexCount = vc;
    b.indices = idx.data(); b.indexCount = (uint32_t)idx.size();
    b.items = &it; b.itemCount = 1;
    // 不透明度は頂点色で掛ける (α 掛け済みの色を rgb ごと縮める)
    double op = get_num(ctx, o, "opacity", 1);
    if (op < 1) {
        if (!hasCol) { col.assign(vc, 0xFFFFFFFFu); b.colors = col.data(); }
        for (auto &c : col) {
            auto sc = [op](uint32_t x) { return (uint32_t)std::lround(x * (op < 0 ? 0 : op)); };
            c = sc(c & 0xFF) | (sc((c >> 8) & 0xFF) << 8) | (sc((c >> 16) & 0xFF) << 16) | (sc(c >> 24) << 24);
        }
    }
    const kzgpu_host_api *api = GetHostApi();
    int ok = api->drawMesh2D(&b);
    if (ok) g->drawCalls++;
    if (temp) g->mesh->ReleaseTexture(temp);
    return JS_NewBool(ctx, ok != 0);
}

// 直前のフレームの描画数 (まとめ描画の効き具合を見る)
JSValue js_get_stats(JSContext *ctx, JSValueConst, int, JSValueConst *) {
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "drawCalls", JS_NewUint32(ctx, g ? g->lastDrawCalls : 0));
    JS_SetPropertyStr(ctx, o, "quads", JS_NewUint32(ctx, g ? g->lastQuads : 0));
    return o;
}

// GpuTexture
GpuTex *this_tex(JSContext *, JSValueConst v) { return static_cast<GpuTex*>(JS_GetOpaque(v, g_tex_class_id)); }
JSValue js_tex_width(JSContext *ctx, JSValueConst t, int, JSValueConst *) { auto *p = this_tex(ctx, t); return JS_NewUint32(ctx, p ? p->w : 0); }
JSValue js_tex_height(JSContext *ctx, JSValueConst t, int, JSValueConst *) { auto *p = this_tex(ctx, t); return JS_NewUint32(ctx, p ? p->h : 0); }
JSValue js_tex_release(JSContext *ctx, JSValueConst t, int, JSValueConst *) { tex_release(this_tex(ctx, t)); return JS_UNDEFINED; }
JSValue js_tex_update(JSContext *ctx, JSValueConst t, int argc, JSValueConst *argv) {
    auto *p = this_tex(ctx, t);
    if (!p || !p->tex || argc < 1) return JS_FALSE;
    uint32_t x = 0, y = 0, w = p->w, h = p->h;
    if (argc >= 5) {
        JS_ToUint32(ctx, &x, argv[1]); JS_ToUint32(ctx, &y, argv[2]);
        JS_ToUint32(ctx, &w, argv[3]); JS_ToUint32(ctx, &h, argv[4]);
    }
    size_t len = 0;
    const uint8_t *bytes = get_bytes(ctx, argv[0], &len);
    if (!bytes) return JS_ThrowTypeError(ctx, "GpuTexture.update: data must be an ArrayBuffer or TypedArray");
    return JS_NewBool(ctx, upload_straight_rgba(p->tex, x, y, w, h, bytes, len));
}

void def_getter(JSContext *ctx, JSValue obj, const char *name, JSCFunction *fn) {
    JSAtom atom = JS_NewAtom(ctx, name);
    JS_DefinePropertyGetSet(ctx, obj, atom, JS_NewCFunction(ctx, fn, name, 0), JS_UNDEFINED, JS_PROP_CONFIGURABLE);
    JS_FreeAtom(ctx, atom);
}

} // namespace

// ------------------------------------------------------------
// 公開関数
// ------------------------------------------------------------
bool gpu2d_init(SDL_Window *window) {
    if (g) return true;
    g = new Gpu2DState();
    g->window = window;
    try {
        g->dev = Device::Get();
    } catch (const std::exception &e) {
        SDL_LogError(SDL_LOG_CATEGORY_RENDER, "gpu2d: %s", e.what());
        g->dev = nullptr;
    }
    if (!g->dev) {
        SDL_LogError(SDL_LOG_CATEGORY_RENDER, "gpu2d: SDL_GPU device is not available");
        delete g; g = nullptr;
        return false;
    }
    g->renderer = SDL_CreateGPURenderer((SDL_GPUDevice*)g->dev->NativeHandle(), window);
    if (!g->renderer) {
        SDL_LogError(SDL_LOG_CATEGORY_RENDER, "gpu2d: SDL_CreateGPURenderer failed: %s", SDL_GetError());
        delete g; g = nullptr;
        return false;
    }
    SDL_SetRenderVSync(g->renderer, 1);
    g->mesh = std::make_unique<Mesh2DRenderer>(g->dev);
    SetHostMesh2D(g->mesh.get());   // 関数表 (外部描画部) も同じ Mesh2DRenderer を使う
    SDL_Log("gpu2d: SDL_GPU driver = %s", SDL_GetGPUDeviceDriver((SDL_GPUDevice*)g->dev->NativeHandle()));
    return true;
}

void gpu2d_uninit() {
    if (!g) return;
    if (g->mesh) for (void *t : g->temps) g->mesh->ReleaseTexture(t);
    g->temps.clear();
    ResetHostApi();
    g->mesh.reset();
    destroy_screen();
    if (g->dev) g->dev->Submit();
    // renderer はウィンドウの破棄で SDL が一緒に破棄する。 デバイスはその後で落とす
    if (g->renderer) SDL_DestroyRenderer(g->renderer);
    g->renderer = nullptr;
    delete g; g = nullptr;
    Device::Shutdown();
}

void gpu2d_bind(JSContext *ctx) {
    JSRuntime *rt = JS_GetRuntime(ctx);
    JS_NewClassID(rt, &g_tex_class_id);
    JS_NewClass(rt, g_tex_class_id, &g_tex_class);
    JSValue proto = JS_NewObject(ctx);
    def_getter(ctx, proto, "width", js_tex_width);
    def_getter(ctx, proto, "height", js_tex_height);
    JS_SetPropertyStr(ctx, proto, "update", JS_NewCFunction(ctx, js_tex_update, "update", 5));
    JS_SetPropertyStr(ctx, proto, "release", JS_NewCFunction(ctx, js_tex_release, "release", 0));
    JS_SetClassProto(ctx, g_tex_class_id, proto);

    JSValue gpu = JS_NewObject(ctx);
    def_getter(ctx, gpu, "width", js_get_width);
    def_getter(ctx, gpu, "height", js_get_height);
    def_getter(ctx, gpu, "stats", js_get_stats);
    const char *drv = (g && g->dev) ? SDL_GetGPUDeviceDriver((SDL_GPUDevice*)g->dev->NativeHandle()) : nullptr;
    JS_SetPropertyStr(ctx, gpu, "backend", JS_NewString(ctx, drv ? drv : ""));
    JS_SetPropertyStr(ctx, gpu, "clear", JS_NewCFunction(ctx, js_clear, "clear", 4));
    JS_SetPropertyStr(ctx, gpu, "fillRect", JS_NewCFunction(ctx, js_fillRect, "fillRect", 5));
    JS_SetPropertyStr(ctx, gpu, "drawTexture", JS_NewCFunction(ctx, js_drawTexture, "drawTexture", 6));
    JS_SetPropertyStr(ctx, gpu, "drawMesh", JS_NewCFunction(ctx, js_drawMesh, "drawMesh", 1));
    JS_SetPropertyStr(ctx, gpu, "setMatrix", JS_NewCFunction(ctx, js_setMatrix, "setMatrix", 6));
    JS_SetPropertyStr(ctx, gpu, "resetMatrix", JS_NewCFunction(ctx, js_resetMatrix, "resetMatrix", 0));
    JS_SetPropertyStr(ctx, gpu, "setClipRect", JS_NewCFunction(ctx, js_setClipRect, "setClipRect", 4));
    JS_SetPropertyStr(ctx, gpu, "clearClipRect", JS_NewCFunction(ctx, js_clearClipRect, "clearClipRect", 0));
    JS_SetPropertyStr(ctx, gpu, "createTexture", JS_NewCFunction(ctx, js_createTexture, "createTexture", 2));
    JS_SetPropertyStr(ctx, gpu, "loadTexture", JS_NewCFunction(ctx, js_loadTexture, "loadTexture", 1));
    JSValue global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "gpu", gpu);
    JS_FreeValue(ctx, global);
}

void gpu2d_begin_frame() {
    if (!g || g->inFrame) return;
    if (!ensure_screen()) return;
    g->dev->BeginPass(g->screen.get(), nullptr);
    const float black[4] = { 0, 0, 0, 1 };
    g->dev->ClearColor(black);
    g->dev->SetViewport({ 0, 0, (int32_t)g->sw, (int32_t)g->sh });
    js_resetMatrix(nullptr, JS_UNDEFINED, 0, nullptr);
    g->clip = false;
    g->drawCalls = g->quads = 0;
    g->inFrame = true;
    sync_host_target();
}

void gpu2d_end_frame() {
    if (!g) return;
    if (g->inFrame) {
        flush_batch();
        ClearCurrentTarget();
        g->dev->EndPass();
        g->inFrame = false;
        g->lastDrawCalls = g->drawCalls;
        g->lastQuads = g->quads;
    }
    // kzgpu の描画を先に送ってから SDL_Renderer で画面へ出す (同じデバイス・同じキュー)
    g->dev->Submit();
    SDL_SetRenderDrawColor(g->renderer, 0, 0, 0, 255);
    SDL_RenderClear(g->renderer);
    if (g->screenWrap) {
        // 縦横比を保ってウィンドウに収める (論理サイズと同じなら等倍)
        SDL_FRect dst = screen_fit_rect(g->window);
        bool same = (dst.w == (float)g->sw && dst.h == (float)g->sh);
        SDL_SetTextureScaleMode(g->screenWrap, same ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
        SDL_RenderTexture(g->renderer, g->screenWrap, nullptr, &dst);
    }
    SDL_RenderPresent(g->renderer);
}

bool gpu2d_capture(const std::string &path) {
    if (!g || !g->screen || g->inFrame) return false;
    std::vector<uint8_t> px((size_t)g->sw * g->sh * 4);
    bool ok = g->dev->ReadPixels(g->screen.get(), 0, 0, g->sw, g->sh, px.data(), g->sw * 4);
    g->dev->Submit();
    if (!ok) return false;
    SDL_Surface *s = SDL_CreateSurfaceFrom(g->sw, g->sh, SDL_PIXELFORMAT_RGBA32, px.data(), g->sw * 4);
    if (!s) return false;
    ok = IMG_SavePNG(s, path.c_str());
    SDL_DestroySurface(s);
    return ok;
}

Device *gpu2d_device() { return g ? g->dev : nullptr; }
Mesh2DRenderer *gpu2d_mesh() { return g ? g->mesh.get() : nullptr; }


// Canvas2D がテクスチャを書き換える・手放す前に呼ぶ (積んである描画を先に送る)
void gpu2d_flush() { flush_batch(); }

const kzgpu_host_api *gpu2d_host_api() { return g ? GetHostApi() : nullptr; }

#endif // JSENGINE_RENDER_GPU
