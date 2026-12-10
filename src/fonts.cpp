// jsengine のフォント登録と、 ThorVG gw ローダーへの橋渡し (fonts.h 参照)
#include "fonts.h"
#include "jsengine.hpp"

#include <glyphware/Blob.h>
#include <glyphware/Face.h>
#include <glyphware/Registry.h>
#include <glyphware/Shaper.h>
#include <thorvg_gw_bridge.h>

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>

namespace fonts {
namespace {

// ------------------------------------------------------------
// 登録
// ------------------------------------------------------------

// キー = 解決済みのファイルパス。 読み込んだバイト列は保持して使い回す
class FileLoader : public glyphware::FontLoader {
public:
    std::shared_ptr<glyphware::FontBlob> load(std::string_view key) override {
        std::lock_guard<std::mutex> lock(mutex_);
        std::string k(key);
        auto it = blobs_.find(k);
        if (it != blobs_.end()) return it->second;
        size_t size = 0;
        void *data = SDL_LoadFile(k.c_str(), &size);
        if (!data) return nullptr;
        auto blob = std::make_shared<glyphware::OwnedFontBlob>(data, size);
        SDL_free(data);
        blobs_[k] = blob;
        return blob;
    }
private:
    std::mutex mutex_;
    std::map<std::string, std::shared_ptr<glyphware::FontBlob>> blobs_;
};

struct Store {
    std::shared_ptr<FileLoader> loader = std::make_shared<FileLoader>();
    glyphware::Registry registry{ loader };
    std::vector<std::string> names;      // 番号 → 引く名前
    std::mutex mutex;
};

Store &store() {
    static Store *s = new Store();   // 終了時の静的破棄の順に左右されないよう、 わざと解放しない
    return *s;
}

std::string stem_of(const std::string &path) {
    size_t slash = path.find_last_of("/\\");
    std::string base = (slash == std::string::npos) ? path : path.substr(slash + 1);
    size_t dot = base.find_last_of('.');
    return (dot == std::string::npos || dot == 0) ? base : base.substr(0, dot);
}

std::string resolve(const std::string &path) {
    JsEngine *eng = JsEngine::getInstance();
    return eng ? eng->resolvePath(path.c_str()) : path;
}

int find_by_key(Store &s, const std::string &key) {
    for (size_t i = 0; i < s.registry.size(); i++)
        if (s.registry.entry((int)i).key == key) return (int)i;
    return -1;
}

int find_by_name(Store &s, const std::string &name) {
    // 引く名前の完全一致を先に (findByName は部分一致も返すので)
    for (size_t i = 0; i < s.names.size(); i++)
        if (s.names[i] == name) return (int)i;
    auto ids = s.registry.findByName(name);
    return ids.empty() ? -1 : ids.front();
}

int load_locked(Store &s, const std::string &resolved, const std::string &alias, std::string *outName) {
    std::string name = alias.empty() ? stem_of(resolved) : alias;
    int id = find_by_key(s, resolved);
    if (id < 0) {
        glyphware::FontEntry e;
        e.key = resolved;
        e.aliases.push_back(name);
        id = s.registry.add(std::move(e), true);
        if (!s.registry.face(id)) {
            // 開けない (フォントでない / 読めない)。 Registry から消す口は無いので、 名前を空にして引けないようにする
            s.names.resize(s.registry.size());
            s.names[id].clear();
            return -1;
        }
        s.names.resize(s.registry.size());
        s.names[id] = name;
    } else if (!alias.empty() && s.names[id] != alias) {
        // 同じファイルに別名を足す。 Registry の aliases は登録後に足せないので、 別のエントリとして足す
        glyphware::FontEntry e;
        e.key = resolved;
        e.aliases.push_back(alias);
        id = s.registry.add(std::move(e), true);
        s.names.resize(s.registry.size());
        s.names[id] = alias;
    }
    if (outName) *outName = s.names[id];
    return id;
}

} // namespace

int load(const std::string &path, const std::string &alias, std::string *outName) {
    Store &s = store();
    std::lock_guard<std::mutex> lock(s.mutex);
    int id = load_locked(s, resolve(path), alias, outName);
    if (id >= 0) {
        const auto &d = s.registry.entry(id).descriptor;
        SDL_Log("Font loaded: %s as '%s' (%s %s)", path.c_str(), s.names[id].c_str(),
            d.family.c_str(), d.subfamily.c_str());
    }
    return id;
}

int find(const std::string &token) {
    if (token.empty()) return -1;
    Store &s = store();
    std::lock_guard<std::mutex> lock(s.mutex);
    int id = find_by_name(s, token);
    if (id >= 0 && !s.names[id].empty()) return id;
    // パスとして試す
    std::string resolved = resolve(token);
    id = find_by_key(s, resolved);
    if (id >= 0) return id;
    SDL_PathInfo pi;
    if (!SDL_GetPathInfo(resolved.c_str(), &pi) || pi.type != SDL_PATHTYPE_FILE) return -1;
    return load_locked(s, resolved, "", nullptr);
}

std::vector<int> all() {
    Store &s = store();
    std::lock_guard<std::mutex> lock(s.mutex);
    std::vector<int> ids;
    std::vector<std::string> seen;
    for (size_t i = 0; i < s.names.size(); i++) {
        if (s.names[i].empty()) continue;
        const std::string &key = s.registry.entry((int)i).key;
        if (std::find(seen.begin(), seen.end(), key) != seen.end()) continue;   // 別名の重複は除く
        seen.push_back(key);
        ids.push_back((int)i);
    }
    return ids;
}

std::shared_ptr<glyphware::Face> openFace(int id) {
    Store &s = store();
    std::string key;
    int index = 0;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        if (id < 0 || (size_t)id >= s.registry.size()) return nullptr;
        key = s.registry.entry(id).key;
        index = s.registry.entry(id).faceIndex;
    }
    auto blob = s.loader->load(key);
    if (!blob) return nullptr;
    return glyphware::Face::open(blob, key, index);
}

bool info(int id, Info &out) {
    Store &s = store();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (id < 0 || (size_t)id >= s.names.size() || s.names[id].empty()) return false;
    const auto &d = s.registry.entry(id).descriptor;
    out.name = s.names[id];
    out.family = !d.typographicFamily.empty() ? d.typographicFamily : d.family;
    out.style = d.subfamily;
    return true;
}

// ------------------------------------------------------------
// ThorVG gw ローダーへの橋渡し (吉里吉里Z の GlyphwareTvgBridge と同じ作り)
// 値はフォントユニット (pixel size = unitsPerEm に固定) で返す
// ------------------------------------------------------------
namespace {

struct BridgeFace {
    std::shared_ptr<glyphware::Face> face;
    std::string family, style;
    uint16_t upem = 1000;
    int16_t ascender = 0, descender = 0, height = 0;
    std::vector<glyphware::ShapedGlyph> shapeBuf;
};

BridgeFace *as_face(void *h) { return static_cast<BridgeFace *>(h); }

// 呼び出し側が closeFace までバイトを持つ (copy=0) ときの借り物
class BorrowedBlob : public glyphware::FontBlob {
public:
    BorrowedBlob(const uint8_t *d, size_t n) : d_(d), n_(n) {}
    const uint8_t *data() const noexcept override { return d_; }
    size_t size() const noexcept override { return n_; }
private:
    const uint8_t *d_;
    size_t n_;
};

void *wrap_face(std::shared_ptr<glyphware::Face> face) {
    if (!face) return nullptr;
    auto *f = new BridgeFace();
    f->face = std::move(face);
    glyphware::LineMetrics lm0 = f->face->lineMetrics();
    f->upem = (uint16_t)lm0.unitsPerEm;
    if (f->upem == 0) f->upem = 1000;
    f->face->setPixelSize(f->upem);
    glyphware::LineMetrics lm = f->face->lineMetrics();
    f->ascender = (int16_t)std::lround(lm.ascent);
    f->descender = (int16_t)-std::lround(lm.descent);
    f->height = (int16_t)std::lround(lm.ascent + lm.descent + lm.lineGap);
    const glyphware::FontDescriptor &d = f->face->descriptor();
    f->family = !d.typographicFamily.empty() ? d.typographicFamily : d.family;
    f->style = d.subfamily;
    return f;
}

void *gw_open_face(void *, const char *data, uint32_t size, int copy) {
    if (!data || size == 0) return nullptr;
    std::shared_ptr<glyphware::FontBlob> blob;
    if (copy) blob = std::make_shared<glyphware::OwnedFontBlob>(data, size);
    else blob = std::make_shared<BorrowedBlob>((const uint8_t *)data, size);
    return wrap_face(glyphware::Face::open(blob, "@tvg", 0));
}

void *gw_open_face_by_key(void *, const char *key) {
    if (!key || !*key) return nullptr;
    return wrap_face(openFace(find(key)));
}

void gw_close_face(void *, void *face) { delete as_face(face); }
const char *gw_family(void *, void *face) { auto *f = as_face(face); return f->family.empty() ? nullptr : f->family.c_str(); }
const char *gw_style(void *, void *face) { auto *f = as_face(face); return f->style.empty() ? nullptr : f->style.c_str(); }
uint32_t gw_glyph_index(void *, void *face, uint32_t cp) { return as_face(face)->face->glyphIndex((char32_t)cp); }
uint16_t gw_upem(void *, void *face) { return as_face(face)->upem; }
int16_t gw_ascender(void *, void *face) { return as_face(face)->ascender; }
int16_t gw_descender(void *, void *face) { return as_face(face)->descender; }
int16_t gw_height(void *, void *face) { return as_face(face)->height; }

int32_t gw_glyph_advance(void *, void *face, uint32_t gid) {
    auto *f = as_face(face);
    glyphware::GlyphMetrics m;
    if (!f->face->glyphMetrics(gid, m)) return 0;
    return (int32_t)std::lround(m.advanceX);
}

// glyphware のアウトライン (フォントユニット、 y 上向き) → ThorVG (y 下向き、 3 次のみ)
class OutlineAdapter : public glyphware::OutlineSink {
public:
    OutlineAdapter(const TvgGwPathSink *sink, float scale) : sink_(sink), scale_(scale) {}
    void moveTo(float x, float y) override { cx_ = x * scale_; cy_ = -y * scale_; sink_->moveTo(sink_->ctx, cx_, cy_); }
    void lineTo(float x, float y) override { cx_ = x * scale_; cy_ = -y * scale_; sink_->lineTo(sink_->ctx, cx_, cy_); }
    void quadTo(float qx0, float qy0, float x, float y) override {
        float qx = qx0 * scale_, qy = -qy0 * scale_, ex = x * scale_, ey = -y * scale_;
        sink_->cubicTo(sink_->ctx, cx_ + (qx - cx_) * (2.f / 3.f), cy_ + (qy - cy_) * (2.f / 3.f),
            ex + (qx - ex) * (2.f / 3.f), ey + (qy - ey) * (2.f / 3.f), ex, ey);
        cx_ = ex; cy_ = ey;
    }
    void cubicTo(float c1x, float c1y, float c2x, float c2y, float x, float y) override {
        sink_->cubicTo(sink_->ctx, c1x * scale_, -c1y * scale_, c2x * scale_, -c2y * scale_, x * scale_, -y * scale_);
        cx_ = x * scale_; cy_ = -y * scale_;
    }
    void close() override { sink_->close(sink_->ctx); }
private:
    const TvgGwPathSink *sink_;
    float scale_;
    float cx_ = 0, cy_ = 0;
};

int gw_glyph_outline(void *, void *face, uint32_t gid, float scale, const TvgGwPathSink *sink) {
    if (!sink) return 0;
    OutlineAdapter a(sink, scale);
    return as_face(face)->face->glyphOutline(gid, a) ? 1 : 0;
}

uint32_t gw_shape_run(void *, void *face, const char *utf8, uint32_t len, const char *locale,
                      void (*emit)(void *, const TvgGwShapedGlyph *), void *emitCtx) {
    auto *f = as_face(face);
    if (!utf8 || len == 0 || !emit) return 0;
    glyphware::ShapeOptions opts;
    if (locale && *locale) opts.language = locale;
    opts.guessSegmentProperties = true;
    f->shapeBuf.clear();
    glyphware::shapeRun(*f->face, std::string_view(utf8, len), opts, f->shapeBuf);
    for (const auto &g : f->shapeBuf) {
        TvgGwShapedGlyph o;
        o.gid = g.gid;
        o.xAdvance = g.xAdvance;
        o.xOffset = g.xOffset;
        o.yOffset = -g.yOffset;
        o.cluster = g.cluster;
        emit(emitCtx, &o);
    }
    return (uint32_t)f->shapeBuf.size();
}

int gw_is_variable(void *, void *face) {
    auto *f = as_face(face);
    return (f->face && !f->face->descriptor().axes.empty()) ? 1 : 0;
}

} // namespace

void installTvgBridge() {
    TvgGwBridge b = {};
    b.openFace = gw_open_face;
    b.openFaceByKey = gw_open_face_by_key;
    b.closeFace = gw_close_face;
    b.faceFamily = gw_family;
    b.faceStyle = gw_style;
    b.glyphIndex = gw_glyph_index;
    b.unitsPerEm = gw_upem;
    b.glyphAdvance = gw_glyph_advance;
    b.ascender = gw_ascender;
    b.descender = gw_descender;
    b.height = gw_height;
    b.glyphOutline = gw_glyph_outline;
    b.shapeRun = gw_shape_run;
    b.isVariable = gw_is_variable;
    tvgGwSetBridge(&b);
}

} // namespace fonts
