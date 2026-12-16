// PocketJS の UI (kzpocket) を jsengine で動かす JS クラス PocketUI (GPU 版・GLES 版とも)
//
//   const ui = new PocketUI("hello.pkb", { fonts: ["Noto Sans JP", "fonts/NotoEmoji-Regular.ttf"] });
//   (fonts はフォントの名前かパス。 省くと Canvas2D.loadFont などで登録済みの全フォントを登録順に使う)
//   update(): ui.setPointer(x, y, down); ui.buttons = PocketUI.BUTTON_DOWN | ...; ui.tick();
//             let line; while ((line = ui.receive()) !== null) { ... }   // UI から届いた JSON 1 行
//   render(): ui.draw(x, y, scale);   // 今の描画先へ scale 倍で
//   ui.post(JSON.stringify(state));  // UI へ 1 行
//
// 表示の出し方は 2 つ (オプション draw / texture、 両方でもよい):
//   draw (既定): kzpocket の GPU 版の描画部を、 kzgpu の関数表で動かす。 GPU 版は gpu2d_host_api()
//     (今の gpu の描画先へ、 行列・切り抜き込み)、 GLES 版は gles_mesh2d_host_api() (今の GL の
//     フレームバッファ・ビューポートへ。 GL の状態は戻す)。 拡大しても文字はにじまない
//   texture: kzpocket の CPU のラスタで論理サイズの RGBA 画像を作る。 ui.data (ArrayBuffer) で読め、
//     GLES 版は ui.texture (WebGL のテクスチャ { _id }) としても使える (pixi.js などへ貼り込む用)
// 文字は glyphware (吉里吉里Z と同じフォントエンジン。計測・折り返しの規則も kzpocket で共通)。
// フォントは jsengine のフォント登録 (fonts.cpp) から引き、 Canvas2D とバイト列を共有する
#include "pocketui.h"
#ifdef JSENGINE_RENDER_GPU
#include "gpu2d.h"
#else
#include "gles_mesh2d.h"
#include "glad/gles2.h"
#endif
#include "jsengine.hpp"
#include "fonts.h"

#include <kzpocket/PocketView.h>
#include <kzpocket/PocketGpu.h>
#include <kzpocket/GlyphwareTextSource.h>

// ホスト契約 (pocketui_profile_*.cpp)。 .pkb はどれか 1 つに合わせて作られるので、 順に試して合うものを使う
kzpocket::Profile pocketui_profile_sd();   // pocket/host     640x360
kzpocket::Profile pocketui_profile_hd();   // pocket/host_hd  1280x720

#include <SDL3/SDL.h>
#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

JSClassID g_pocket_class_id = 0;

struct PocketUIObj {
    std::unique_ptr<kzpocket::GlyphwareTextSource> text;
    std::unique_ptr<kzpocket::PocketView> view;
    bool draw = true;
    // CPU のラスタ (texture オプション)
    bool cpu = false;
    const uint8_t *pixels = nullptr;     // PocketView の画面 (RGBA、 stride = width * 4)
    int dirtyX0 = 0, dirtyY0 = 0, dirtyX1 = 0, dirtyY1 = 0;   // まだテクスチャへ送っていない範囲
#ifndef JSENGINE_RENDER_GPU
    GLuint glTexture = 0;
#endif
    ~PocketUIObj() {
        view.reset();
        text.reset();
#ifndef JSENGINE_RENDER_GPU
        if (glTexture) glDeleteTextures(1, &glTexture);
#endif
    }
    void addDirty(int x, int y, int w, int h) {
        if (dirtyX1 <= dirtyX0 || dirtyY1 <= dirtyY0) { dirtyX0 = x; dirtyY0 = y; dirtyX1 = x + w; dirtyY1 = y + h; return; }
        dirtyX0 = std::min(dirtyX0, x); dirtyY0 = std::min(dirtyY0, y);
        dirtyX1 = std::max(dirtyX1, x + w); dirtyY1 = std::max(dirtyY1, y + h);
    }
};

void pocket_finalizer(JSRuntime *, JSValue val) {
    delete (PocketUIObj *)JS_GetOpaque(val, g_pocket_class_id);
}

const kzgpu_host_api *host_api() {
#ifdef JSENGINE_RENDER_GPU
    return gpu2d_host_api();
#else
    return gles_mesh2d_host_api();
#endif
}

JSClassDef g_pocket_class = { "PocketUI", pocket_finalizer };

PocketUIObj *get_obj(JSContext *ctx, JSValueConst this_val) {
    PocketUIObj *o = (PocketUIObj *)JS_GetOpaque2(ctx, this_val, g_pocket_class_id);
    if (o && !o->view) { JS_ThrowInternalError(ctx, "PocketUI: closed"); return nullptr; }
    return o;
}

void pocket_log(int level, const char *message) {
    if (level <= 1) SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "%s", message);
    else SDL_Log("%s", message);
}

bool load_file(const std::string &path, std::vector<uint8_t> &out) {
    JsEngine *eng = JsEngine::getInstance();
    std::string resolved = eng ? eng->resolvePath(path.c_str()) : path;
    size_t size = 0;
    void *data = SDL_LoadFile(resolved.c_str(), &size);
    if (!data) return false;
    out.assign((const uint8_t *)data, (const uint8_t *)data + size);
    SDL_free(data);
    return true;
}

bool get_bool_opt(JSContext *ctx, JSValueConst opts, const char *name, bool def) {
    if (!JS_IsObject(opts)) return def;
    JSValue v = JS_GetPropertyStr(ctx, opts, name);
    bool r = JS_IsUndefined(v) ? def : JS_ToBool(ctx, v) != 0;
    JS_FreeValue(ctx, v);
    return r;
}

// new PocketUI(pkbPath, { fonts: [name or path, ...], draw: true, texture: false, transparent: false })
JSValue js_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    if (argc < 1) return JS_ThrowTypeError(ctx, "PocketUI: pkb path required");
    JSValueConst opts = argc >= 2 ? argv[1] : JS_UNDEFINED;
    const bool wantDraw = get_bool_opt(ctx, opts, "draw", true);
    const bool wantTexture = get_bool_opt(ctx, opts, "texture", false);
    const bool wantTransparent = get_bool_opt(ctx, opts, "transparent", false);
    if (!wantDraw && !wantTexture) return JS_ThrowTypeError(ctx, "PocketUI: draw and texture are both false");
    const kzgpu_host_api *api = wantDraw ? host_api() : nullptr;
    if (wantDraw && !kzpocket::PocketView::GpuUsable(api)) return JS_ThrowInternalError(ctx, "PocketUI: renderer not available");

    const char *pkb = JS_ToCString(ctx, argv[0]);
    if (!pkb) return JS_EXCEPTION;
    std::string pkbPath = pkb;
    JS_FreeCString(ctx, pkb);
    std::vector<uint8_t> package;
    if (!load_file(pkbPath, package)) return JS_ThrowInternalError(ctx, "PocketUI: cannot open %s", pkbPath.c_str());

    // フォント (フォールバックの順)。 名前かパスで、 フォント登録から引く (パスは読み込んで登録する)
    std::vector<int> ids;
    bool given = false;
    if (argc >= 2 && JS_IsObject(argv[1])) {
        JSValue fonts = JS_GetPropertyStr(ctx, argv[1], "fonts");
        if (JS_IsArray(fonts)) {
            given = true;
            int64_t n = 0;
            JS_GetLength(ctx, fonts, &n);
            for (int64_t i = 0; i < n; i++) {
                JSValue v = JS_GetPropertyInt64(ctx, fonts, i);
                const char *p = JS_ToCString(ctx, v);
                JS_FreeValue(ctx, v);
                if (!p) { JS_FreeValue(ctx, fonts); return JS_EXCEPTION; }
                int id = fonts::find(p);
                if (id >= 0) ids.push_back(id);
                else SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "PocketUI: font not found: %s", p);
                JS_FreeCString(ctx, p);
            }
        }
        JS_FreeValue(ctx, fonts);
    }
    if (!given) ids = fonts::all();
    std::vector<std::shared_ptr<glyphware::Face>> faces;
    for (int id : ids)
        if (auto face = fonts::openFace(id)) faces.push_back(face);
    if (faces.empty()) return JS_ThrowInternalError(ctx, "PocketUI: no usable font (load fonts with Canvas2D.loadFont or pass { fonts: [...] })");

    kzpocket::SetLogFunc(&pocket_log);
    auto obj = std::make_unique<PocketUIObj>();
    obj->text = std::make_unique<kzpocket::GlyphwareTextSource>(std::move(faces));
    obj->draw = wantDraw;
    obj->cpu = wantTexture;
    kzpocket::PocketView::FlushFunc flush;
    if (wantTexture) {
        PocketUIObj *raw = obj.get();
        flush = [raw](int x, int y, int w, int h, const uint8_t *pixels, size_t) {
            raw->pixels = pixels;
            raw->addDirty(x, y, w, h);
        };
    }
    // UI の大きさはホスト契約で決まる。 .pkb が作られた契約 (pocket.host.config.ts の host) を順に試す
    std::string err;
    for (kzpocket::Profile (*profile)() : { pocketui_profile_sd, pocketui_profile_hd }) {
        try {
            obj->view = std::make_unique<kzpocket::PocketView>(profile(), obj->text.get(), package, flush, api);
            break;
        } catch (const std::exception &e) {
            if (!err.empty()) err += " / ";
            err += e.what();
        }
    }
    if (!obj->view) return JS_ThrowInternalError(ctx, "PocketUI: %s", err.c_str());

    if (wantTransparent && obj->view->Gpu()) obj->view->Gpu()->SetTransparent(true);

    JSValue proto = JS_GetPropertyStr(ctx, new_target, "prototype");
    if (JS_IsException(proto)) return proto;
    JSValue jsobj = JS_NewObjectProtoClass(ctx, proto, g_pocket_class_id);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(jsobj)) return jsobj;
    JS_SetOpaque(jsobj, obj.release());
    return jsobj;
}

JSValue js_setPointer(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    PocketUIObj *o = get_obj(ctx, this_val);
    if (!o) return JS_EXCEPTION;
    double x = 0, y = 0;
    if (argc >= 1) JS_ToFloat64(ctx, &x, argv[0]);
    if (argc >= 2) JS_ToFloat64(ctx, &y, argv[1]);
    bool down = argc >= 3 && JS_ToBool(ctx, argv[2]);
    o->view->SetPointer((float)x, (float)y, down);
    return JS_UNDEFINED;
}

// ui.scroll(dx, dy): ホイールのスクロール量 (論理 px、 y が正で内容の終わり側へ = WheelEvent.deltaY と同じ向き)。
// 次の tick までの分を足し込む。 ポインタ (setPointer) の無いフレームでは捨てられる
JSValue js_scroll(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    PocketUIObj *o = get_obj(ctx, this_val);
    if (!o) return JS_EXCEPTION;
    double dx = 0, dy = 0;
    if (argc >= 1) JS_ToFloat64(ctx, &dx, argv[0]);
    if (argc >= 2) JS_ToFloat64(ctx, &dy, argv[1]);
    o->view->AddScroll((float)dx, (float)dy);
    return JS_UNDEFINED;
}

JSValue js_get_buttons(JSContext *ctx, JSValueConst this_val, int, JSValueConst *) {
    PocketUIObj *o = get_obj(ctx, this_val);
    if (!o) return JS_EXCEPTION;
    return JS_NewUint32(ctx, o->view->Buttons());
}

JSValue js_set_buttons(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    PocketUIObj *o = get_obj(ctx, this_val);
    if (!o) return JS_EXCEPTION;
    uint32_t mask = 0;
    if (argc >= 1) JS_ToUint32(ctx, &mask, argv[0]);
    o->view->SetButtons(mask);
    return JS_UNDEFINED;
}

JSValue js_post(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    PocketUIObj *o = get_obj(ctx, this_val);
    if (!o) return JS_EXCEPTION;
    if (argc < 1) return JS_UNDEFINED;
    size_t len = 0;
    const char *s = JS_ToCStringLen(ctx, &len, argv[0]);
    if (!s) return JS_EXCEPTION;
    o->view->Post(std::string(s, len));
    JS_FreeCString(ctx, s);
    return JS_UNDEFINED;
}

JSValue js_receive(JSContext *ctx, JSValueConst this_val, int, JSValueConst *) {
    PocketUIObj *o = get_obj(ctx, this_val);
    if (!o) return JS_EXCEPTION;
    std::string line;
    if (!o->view->Receive(line)) return JS_NULL;
    return JS_NewStringLen(ctx, line.data(), line.size());
}

JSValue js_tick(JSContext *ctx, JSValueConst this_val, int, JSValueConst *) {
    PocketUIObj *o = get_obj(ctx, this_val);
    if (!o) return JS_EXCEPTION;
    return JS_NewBool(ctx, o->view->Tick());
}

// draw(x, y, scale): render() の中で呼ぶ
JSValue js_draw(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    PocketUIObj *o = get_obj(ctx, this_val);
    if (!o) return JS_EXCEPTION;
    double x = 0, y = 0, scale = 1;
    if (argc >= 1) JS_ToFloat64(ctx, &x, argv[0]);
    if (argc >= 2) JS_ToFloat64(ctx, &y, argv[1]);
    if (argc >= 3) JS_ToFloat64(ctx, &scale, argv[2]);
    if (!o->draw) return JS_FALSE;
    return JS_NewBool(ctx, o->view->DrawGpu((float)x, (float)y, (float)scale));
}

JSValue js_close(JSContext *ctx, JSValueConst this_val, int, JSValueConst *) {
    PocketUIObj *o = (PocketUIObj *)JS_GetOpaque2(ctx, this_val, g_pocket_class_id);
    if (!o) return JS_EXCEPTION;
    o->view.reset();
    o->text.reset();
    o->pixels = nullptr;   // 画面は PocketView が持っていた
#ifndef JSENGINE_RENDER_GPU
    if (o->glTexture) { glDeleteTextures(1, &o->glTexture); o->glTexture = 0; }
#endif
    return JS_UNDEFINED;
}

JSValue js_get_width(JSContext *ctx, JSValueConst this_val, int, JSValueConst *) {
    PocketUIObj *o = get_obj(ctx, this_val);
    if (!o) return JS_EXCEPTION;
    return JS_NewUint32(ctx, o->view->Width());
}

JSValue js_get_height(JSContext *ctx, JSValueConst this_val, int, JSValueConst *) {
    PocketUIObj *o = get_obj(ctx, this_val);
    if (!o) return JS_EXCEPTION;
    return JS_NewUint32(ctx, o->view->Height());
}

// 直近の draw の統計 { items, vertices, skipped }
JSValue js_get_stats(JSContext *ctx, JSValueConst this_val, int, JSValueConst *) {
    PocketUIObj *o = get_obj(ctx, this_val);
    if (!o) return JS_EXCEPTION;
    kzpocket::PocketGpu *g = o->view->Gpu();
    JSValue r = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, r, "items", JS_NewUint32(ctx, g ? g->lastItems : 0));
    JS_SetPropertyStr(ctx, r, "vertices", JS_NewUint32(ctx, g ? g->lastVertices : 0));
    JS_SetPropertyStr(ctx, r, "skipped", JS_NewUint32(ctx, g ? g->lastSkipped : 0));
    return r;
}

// ui.transparent: ui.draw で背景の不透明な黒を描かず、 描画先へそのまま重ねる (直接描画のときだけ効く)
JSValue js_get_transparent(JSContext *ctx, JSValueConst this_val, int, JSValueConst *) {
    PocketUIObj *o = get_obj(ctx, this_val);
    if (!o) return JS_EXCEPTION;
    kzpocket::PocketGpu *g = o->view->Gpu();
    return JS_NewBool(ctx, g && g->Transparent());
}

JSValue js_set_transparent(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    PocketUIObj *o = get_obj(ctx, this_val);
    if (!o) return JS_EXCEPTION;
    if (kzpocket::PocketGpu *g = o->view->Gpu()) g->SetTransparent(argc > 0 && JS_ToBool(ctx, argv[0]));
    return JS_UNDEFINED;
}

// ui.data: CPU のラスタの画面 (RGBA、 論理サイズ、 1 行目が上) の写し。 texture オプションが無ければ null
JSValue js_get_data(JSContext *ctx, JSValueConst this_val, int, JSValueConst *) {
    PocketUIObj *o = get_obj(ctx, this_val);
    if (!o) return JS_EXCEPTION;
    if (!o->cpu || !o->pixels) return JS_NULL;
    size_t n = (size_t)o->view->Width() * o->view->Height() * 4;
    return JS_NewArrayBufferCopy(ctx, o->pixels, n);
}

// ui.texture (GLES 版): CPU のラスタの画面を入れた WebGL のテクスチャ { _id }。 読むたびに変わった範囲を送る。
// texture オプションが無いとき・GPU 版は null
JSValue js_get_texture(JSContext *ctx, JSValueConst this_val, int, JSValueConst *) {
    PocketUIObj *o = get_obj(ctx, this_val);
    if (!o) return JS_EXCEPTION;
#ifdef JSENGINE_RENDER_GPU
    return JS_NULL;
#else
    if (!o->cpu) return JS_NULL;
    const int w = (int)o->view->Width(), h = (int)o->view->Height();
    GLint active = 0, bound = 0, align = 0, rowLength = 0, skipRows = 0, skipPixels = 0, unpackBuf = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    if (!o->glTexture) {
        glGenTextures(1, &o->glTexture);
        glBindTexture(GL_TEXTURE_2D, o->glTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (o->pixels) o->addDirty(0, 0, w, h);
    }
    if (o->pixels && o->dirtyX1 > o->dirtyX0 && o->dirtyY1 > o->dirtyY0) {
        int x0 = std::max(0, o->dirtyX0), y0 = std::max(0, o->dirtyY0);
        int x1 = std::min(w, o->dirtyX1), y1 = std::min(h, o->dirtyY1);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &align);
        glGetIntegerv(GL_UNPACK_ROW_LENGTH, &rowLength);
        glGetIntegerv(GL_UNPACK_SKIP_ROWS, &skipRows);
        glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &skipPixels);
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuf);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, w);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
        glBindTexture(GL_TEXTURE_2D, o->glTexture);
        if (x1 > x0 && y1 > y0)
            glTexSubImage2D(GL_TEXTURE_2D, 0, x0, y0, x1 - x0, y1 - y0, GL_RGBA, GL_UNSIGNED_BYTE,
                o->pixels + ((size_t)y0 * w + x0) * 4);
        glPixelStorei(GL_UNPACK_ALIGNMENT, align);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, rowLength);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, skipRows);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, skipPixels);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuf);
        o->dirtyX0 = o->dirtyY0 = o->dirtyX1 = o->dirtyY1 = 0;
    }
    glBindTexture(GL_TEXTURE_2D, bound);
    glActiveTexture(active);
    JSValue obj = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, obj, "_id", JS_NewUint32(ctx, o->glTexture));
    return obj;
#endif
}

void def_accessor(JSContext *ctx, JSValue obj, const char *name, JSCFunction *get, JSCFunction *set) {
    JSAtom atom = JS_NewAtom(ctx, name);
    JS_DefinePropertyGetSet(ctx, obj, atom, JS_NewCFunction(ctx, get, name, 0),
        set ? JS_NewCFunction(ctx, set, name, 1) : JS_UNDEFINED, JS_PROP_CONFIGURABLE);
    JS_FreeAtom(ctx, atom);
}

} // namespace

void pocketui_bind(JSContext *ctx) {
    JSRuntime *rt = JS_GetRuntime(ctx);
    JS_NewClassID(rt, &g_pocket_class_id);
    JS_NewClass(rt, g_pocket_class_id, &g_pocket_class);

    JSValue proto = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, proto, "setPointer", JS_NewCFunction(ctx, js_setPointer, "setPointer", 3));
    JS_SetPropertyStr(ctx, proto, "scroll", JS_NewCFunction(ctx, js_scroll, "scroll", 2));
    JS_SetPropertyStr(ctx, proto, "post", JS_NewCFunction(ctx, js_post, "post", 1));
    JS_SetPropertyStr(ctx, proto, "receive", JS_NewCFunction(ctx, js_receive, "receive", 0));
    JS_SetPropertyStr(ctx, proto, "tick", JS_NewCFunction(ctx, js_tick, "tick", 0));
    JS_SetPropertyStr(ctx, proto, "draw", JS_NewCFunction(ctx, js_draw, "draw", 3));
    JS_SetPropertyStr(ctx, proto, "close", JS_NewCFunction(ctx, js_close, "close", 0));
    def_accessor(ctx, proto, "buttons", js_get_buttons, js_set_buttons);
    def_accessor(ctx, proto, "width", js_get_width, nullptr);
    def_accessor(ctx, proto, "height", js_get_height, nullptr);
    def_accessor(ctx, proto, "stats", js_get_stats, nullptr);
    def_accessor(ctx, proto, "data", js_get_data, nullptr);
    def_accessor(ctx, proto, "transparent", js_get_transparent, js_set_transparent);
    def_accessor(ctx, proto, "texture", js_get_texture, nullptr);
    JS_SetClassProto(ctx, g_pocket_class_id, JS_DupValue(ctx, proto));

    JSValue ctor = JS_NewCFunction2(ctx, js_ctor, "PocketUI", 2, JS_CFUNC_constructor, 0);
    JS_SetConstructor(ctx, ctor, proto);
    JS_FreeValue(ctx, proto);
    static const struct { const char *name; uint32_t value; } buttons[] = {
        { "BUTTON_SELECT", POCKET_BUTTON_SELECT }, { "BUTTON_START", POCKET_BUTTON_START },
        { "BUTTON_UP", POCKET_BUTTON_UP }, { "BUTTON_RIGHT", POCKET_BUTTON_RIGHT },
        { "BUTTON_DOWN", POCKET_BUTTON_DOWN }, { "BUTTON_LEFT", POCKET_BUTTON_LEFT },
        { "BUTTON_CIRCLE", POCKET_BUTTON_CIRCLE }, { "BUTTON_CROSS", POCKET_BUTTON_CROSS },
        { "BUTTON_TRIANGLE", POCKET_BUTTON_TRIANGLE }, { "BUTTON_SQUARE", POCKET_BUTTON_SQUARE },
        { "BUTTON_L", POCKET_BUTTON_LTRIGGER }, { "BUTTON_R", POCKET_BUTTON_RTRIGGER },
    };
    for (const auto &b : buttons) JS_SetPropertyStr(ctx, ctor, b.name, JS_NewUint32(ctx, b.value));
    JSValue global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "PocketUI", ctor);
    JS_FreeValue(ctx, global);
}
