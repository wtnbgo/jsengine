// PocketJS の UI (kzpocket) を jsengine の GPU 版で動かす JS クラス PocketUI
//
//   const ui = new PocketUI("hello.pkb", { fonts: ["Noto Sans JP", "fonts/NotoEmoji-Regular.ttf"] });
//   (fonts はフォントの名前かパス。 省くと Canvas2D.loadFont などで登録済みの全フォントを登録順に使う)
//   update(): ui.setPointer(x, y, down); ui.buttons = PocketUI.BUTTON_DOWN | ...; ui.tick();
//             let line; while ((line = ui.receive()) !== null) { ... }   // UI から届いた JSON 1 行
//   render(): ui.draw(x, y, scale);   // 今の gpu の描画先 (行列・切り抜き込み) へ scale 倍で
//   ui.post(JSON.stringify(state));  // UI へ 1 行
//
// 表示は kzpocket の GPU 版 (kzgpu の関数表 gpu2d_host_api() の drawMesh2D) で描く。CPU のラスタは動かさない。
// 文字は glyphware (吉里吉里Z と同じフォントエンジン。計測・折り返しの規則も kzpocket で共通)。
// フォントは jsengine のフォント登録 (fonts.cpp) から引き、 Canvas2D とバイト列を共有する
#include "pocketui.h"
#include "gpu2d.h"
#include "jsengine.hpp"
#include "fonts.h"

#include <kzpocket/PocketView.h>
#include <kzpocket/PocketGpu.h>
#include <kzpocket/GlyphwareTextSource.h>
#include "pocket_profile.h"

#include <SDL3/SDL.h>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

JSClassID g_pocket_class_id = 0;

struct PocketUIObj {
    std::unique_ptr<kzpocket::GlyphwareTextSource> text;
    std::unique_ptr<kzpocket::PocketView> view;
};

void pocket_finalizer(JSRuntime *, JSValue val) {
    delete (PocketUIObj *)JS_GetOpaque(val, g_pocket_class_id);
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

// new PocketUI(pkbPath, { fonts: [path, ...] })
JSValue js_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    if (argc < 1) return JS_ThrowTypeError(ctx, "PocketUI: pkb path required");
    const kzgpu_host_api *api = gpu2d_host_api();
    if (!kzpocket::PocketView::GpuUsable(api)) return JS_ThrowInternalError(ctx, "PocketUI: GPU not available");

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
    try {
        obj->view = std::make_unique<kzpocket::PocketView>(KZPOCKET_PROFILE(pocket_profile), obj->text.get(),
            std::move(package), kzpocket::PocketView::FlushFunc(), api);
    } catch (const std::exception &e) {
        return JS_ThrowInternalError(ctx, "%s", e.what());
    }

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
    return JS_NewBool(ctx, o->view->DrawGpu((float)x, (float)y, (float)scale));
}

JSValue js_close(JSContext *ctx, JSValueConst this_val, int, JSValueConst *) {
    PocketUIObj *o = (PocketUIObj *)JS_GetOpaque2(ctx, this_val, g_pocket_class_id);
    if (!o) return JS_EXCEPTION;
    o->view.reset();
    o->text.reset();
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
    JS_SetPropertyStr(ctx, proto, "post", JS_NewCFunction(ctx, js_post, "post", 1));
    JS_SetPropertyStr(ctx, proto, "receive", JS_NewCFunction(ctx, js_receive, "receive", 0));
    JS_SetPropertyStr(ctx, proto, "tick", JS_NewCFunction(ctx, js_tick, "tick", 0));
    JS_SetPropertyStr(ctx, proto, "draw", JS_NewCFunction(ctx, js_draw, "draw", 3));
    JS_SetPropertyStr(ctx, proto, "close", JS_NewCFunction(ctx, js_close, "close", 0));
    def_accessor(ctx, proto, "buttons", js_get_buttons, js_set_buttons);
    def_accessor(ctx, proto, "width", js_get_width, nullptr);
    def_accessor(ctx, proto, "height", js_get_height, nullptr);
    def_accessor(ctx, proto, "stats", js_get_stats, nullptr);
    JS_SetClassProto(ctx, g_pocket_class_id, JS_DupValue(ctx, proto));

    JSValue ctor = JS_NewCFunction2(ctx, js_ctor, "PocketUI", 2, JS_CFUNC_constructor, 0);
    JS_SetConstructor(ctx, ctor, proto);
    JS_FreeValue(ctx, proto);
    static const struct { const char *name; uint32_t value; } buttons[] = {
        { "BUTTON_SELECT", POCKET_BUTTON_SELECT }, { "BUTTON_START", POCKET_BUTTON_START },
        { "BUTTON_UP", POCKET_BUTTON_UP }, { "BUTTON_RIGHT", POCKET_BUTTON_RIGHT },
        { "BUTTON_DOWN", POCKET_BUTTON_DOWN }, { "BUTTON_LEFT", POCKET_BUTTON_LEFT },
        { "BUTTON_CIRCLE", POCKET_BUTTON_CIRCLE }, { "BUTTON_CROSS", POCKET_BUTTON_CROSS },
    };
    for (const auto &b : buttons) JS_SetPropertyStr(ctx, ctor, b.name, JS_NewUint32(ctx, b.value));
    JSValue global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "PocketUI", ctor);
    JS_FreeValue(ctx, global);
}
