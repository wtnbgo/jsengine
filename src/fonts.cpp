// jsengine のフォント登録と、 ThorVG gw ローダーへの橋渡し (fonts.h 参照)
#include "fonts.h"
#include "jsengine.hpp"

#include <glyphware/Blob.h>
#include <glyphware/Face.h>
#include <glyphware/Registry.h>
#include <glyphware/TvgGwBridge.h>

#include <SDL3/SDL.h>
#include <algorithm>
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
// ThorVG gw ローダーへの橋渡し (glyphware/TvgGwBridge.h。 吉里吉里Z などと共通)
// ThorVG の「パス」(ホストキー) は登録の名前として引き、 そのつど別の Face を開いて渡す
// ------------------------------------------------------------
namespace {

std::shared_ptr<glyphware::Face> resolve_key(void *, const char *key) {
    return openFace(find(key));
}

const glyphware::TvgBridgeHost g_bridgeHost{ &resolve_key, nullptr };

} // namespace

void installTvgBridge() {
    glyphware::installTvgBridge(&g_bridgeHost);
}

} // namespace fonts
