// OpenGL ES 3.0 で描く kzgpu の関数表 (gles_mesh2d.h 参照)
#include "gles_mesh2d.h"

#include "glad/gles2.h"
#include <kzgpu_host_api.h>
#include <kzgpu_mesh2d.h>

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace {

struct Tex {
    GLuint id = 0;
    uint32_t w = 0, h = 0;
};

struct State {
    bool ready = false, failed = false;
    GLuint program = 0, vao = 0, vboPos = 0, vboUv = 0, vboColor = 0, ibo = 0, white = 0;
    GLint uSize = -1, uMatrix = -1, uOpacity = -1, uColorScale = -1, uTex = -1;
    bool warnedUnsupported = false;
    std::vector<uint32_t> indexBuf;
};
State g;

// mesh2d.vert / mesh2d.frag (kzgpu) の GLES 3.0 版。 色フィルタ・後処理は持たない
const char *kVert = R"(#version 300 es
in vec2 a_pos;
in vec2 a_texCoord;
in vec4 a_color;
uniform vec2 u_size;
uniform mat3 u_matrix;
out vec2 v_texCoord;
out vec4 v_color;
void main() {
    vec2 p = (u_matrix * vec3(a_pos, 1.0)).xy;
    gl_Position = vec4(p.x * 2.0 / u_size.x - 1.0, 1.0 - p.y * 2.0 / u_size.y, 0.0, 1.0);
    v_texCoord = a_texCoord;
    v_color = a_color;
}
)";

const char *kFrag = R"(#version 300 es
precision mediump float;
in vec2 v_texCoord;
in vec4 v_color;
uniform sampler2D u_tex;
uniform float u_opacity;
uniform float u_colorScale;
out vec4 fragColor;
void main() {
    vec4 c = texture(u_tex, v_texCoord) * v_color;
    c.rgb *= u_colorScale;
    c.a *= u_opacity;
    fragColor = c;
}
)";

void log_msg(int level, const char *message) {
    if (level >= KZGPU_LOG_ERROR) SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "%s", message);
    else if (level >= 2) SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "%s", message);
    else SDL_Log("%s", message);
}

GLuint compile(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[1024];
        glGetShaderInfoLog(s, sizeof(buf), nullptr, buf);
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "gles_mesh2d: shader: %s", buf);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

// 保存して戻す GL の状態
struct SavedGL {
    GLint program, vao, arrayBuffer, activeTexture, texture0, unpackBuffer;
    GLint blendSrcRGB, blendDstRGB, blendSrcA, blendDstA, blendEqRGB, blendEqA;
    GLboolean blend, scissor, depth, cull, stencil;
    GLint scissorBox[4];
    GLboolean colorMask[4];
};

void save_gl(SavedGL &s) {
    glGetIntegerv(GL_CURRENT_PROGRAM, &s.program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &s.vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &s.arrayBuffer);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &s.activeTexture);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &s.texture0);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &s.unpackBuffer);
    glGetIntegerv(GL_BLEND_SRC_RGB, &s.blendSrcRGB);
    glGetIntegerv(GL_BLEND_DST_RGB, &s.blendDstRGB);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &s.blendSrcA);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &s.blendDstA);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &s.blendEqRGB);
    glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &s.blendEqA);
    s.blend = glIsEnabled(GL_BLEND);
    s.scissor = glIsEnabled(GL_SCISSOR_TEST);
    s.depth = glIsEnabled(GL_DEPTH_TEST);
    s.cull = glIsEnabled(GL_CULL_FACE);
    s.stencil = glIsEnabled(GL_STENCIL_TEST);
    glGetIntegerv(GL_SCISSOR_BOX, s.scissorBox);
    glGetBooleanv(GL_COLOR_WRITEMASK, s.colorMask);
}

void set_enabled(GLenum cap, GLboolean on) { if (on) glEnable(cap); else glDisable(cap); }

void restore_gl(const SavedGL &s) {
    glUseProgram(s.program);
    glBindVertexArray(s.vao);
    glBindBuffer(GL_ARRAY_BUFFER, s.arrayBuffer);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, s.texture0);
    glActiveTexture(s.activeTexture);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, s.unpackBuffer);
    glBlendFuncSeparate(s.blendSrcRGB, s.blendDstRGB, s.blendSrcA, s.blendDstA);
    glBlendEquationSeparate(s.blendEqRGB, s.blendEqA);
    set_enabled(GL_BLEND, s.blend);
    set_enabled(GL_SCISSOR_TEST, s.scissor);
    set_enabled(GL_DEPTH_TEST, s.depth);
    set_enabled(GL_CULL_FACE, s.cull);
    set_enabled(GL_STENCIL_TEST, s.stencil);
    glScissor(s.scissorBox[0], s.scissorBox[1], s.scissorBox[2], s.scissorBox[3]);
    glColorMask(s.colorMask[0], s.colorMask[1], s.colorMask[2], s.colorMask[3]);
}

// テクスチャの書き換え用に、 アンパックの設定を既定にして戻す
struct UnpackScope {
    GLint align, rowLength, skipRows, skipPixels, buffer;
    UnpackScope() {
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &align);
        glGetIntegerv(GL_UNPACK_ROW_LENGTH, &rowLength);
        glGetIntegerv(GL_UNPACK_SKIP_ROWS, &skipRows);
        glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &skipPixels);
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &buffer);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    }
    ~UnpackScope() {
        glPixelStorei(GL_UNPACK_ALIGNMENT, align);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, rowLength);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, skipRows);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, skipPixels);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer);
    }
};

// テクスチャの bind を戻す
struct TextureScope {
    GLint active, bound;
    TextureScope() {
        glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    }
    ~TextureScope() {
        glBindTexture(GL_TEXTURE_2D, bound);
        glActiveTexture(active);
    }
};

bool ensure_ready() {
    if (g.ready) return true;
    if (g.failed) return false;
    GLuint vs = compile(GL_VERTEX_SHADER, kVert), fs = compile(GL_FRAGMENT_SHADER, kFrag);
    if (!vs || !fs) { g.failed = true; return false; }
    g.program = glCreateProgram();
    glAttachShader(g.program, vs);
    glAttachShader(g.program, fs);
    glBindAttribLocation(g.program, 0, "a_pos");
    glBindAttribLocation(g.program, 1, "a_texCoord");
    glBindAttribLocation(g.program, 2, "a_color");
    glLinkProgram(g.program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(g.program, GL_LINK_STATUS, &ok);
    if (!ok) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "gles_mesh2d: link failed");
        g.failed = true;
        return false;
    }
    g.uSize = glGetUniformLocation(g.program, "u_size");
    g.uMatrix = glGetUniformLocation(g.program, "u_matrix");
    g.uOpacity = glGetUniformLocation(g.program, "u_opacity");
    g.uColorScale = glGetUniformLocation(g.program, "u_colorScale");
    g.uTex = glGetUniformLocation(g.program, "u_tex");

    GLint prevVao = 0, prevBuf = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prevBuf);
    glGenVertexArrays(1, &g.vao);
    glGenBuffers(1, &g.vboPos);
    glGenBuffers(1, &g.vboUv);
    glGenBuffers(1, &g.vboColor);
    glGenBuffers(1, &g.ibo);
    glBindVertexArray(g.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g.vboPos);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, g.vboUv);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, g.vboColor);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, nullptr);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ibo);
    glBindVertexArray(prevVao);
    glBindBuffer(GL_ARRAY_BUFFER, prevBuf);

    // テクスチャ無し (NULL) 用の白
    {
        TextureScope ts;
        UnpackScope us;
        const uint8_t white[4] = { 255, 255, 255, 255 };
        glGenTextures(1, &g.white);
        glBindTexture(GL_TEXTURE_2D, g.white);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    g.ready = true;
    return true;
}

// ------------------------------------------------------------
// 関数表の中身
// ------------------------------------------------------------
void *get_device() { return nullptr; }
uint32_t get_shader_formats() { return 0; }
int get_current_target(kzgpu_texture_info *) { return 0; }
void *begin_external() { return nullptr; }
void end_external() {}

void *create_texture(uint32_t w, uint32_t h, uint32_t) {
    if (w == 0 || h == 0) return nullptr;
    TextureScope ts;
    UnpackScope us;
    auto *t = new Tex();
    t->w = w; t->h = h;
    glGenTextures(1, &t->id);
    glBindTexture(GL_TEXTURE_2D, t->id);
    std::vector<uint8_t> zero((size_t)w * h * 4, 0);   // 中身は透明
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)w, (GLsizei)h, 0, GL_RGBA, GL_UNSIGNED_BYTE, zero.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

int update_texture(void *texture, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                   const void *pixels, int32_t pitch, uint32_t pixelFormat) {
    auto *t = static_cast<Tex *>(texture);
    if (!t || !pixels || w == 0 || h == 0 || x + w > t->w || y + h > t->h) return 0;
    // GLES 3.0 には BGRA の形式が無いので R,G,B,A に並べ替え、 行も詰める
    std::vector<uint8_t> packed((size_t)w * h * 4);
    const uint8_t *src = static_cast<const uint8_t *>(pixels);
    for (uint32_t row = 0; row < h; row++) {
        const uint8_t *s = src + (ptrdiff_t)row * pitch;
        uint8_t *d = &packed[(size_t)row * w * 4];
        if (pixelFormat == KZGPU_MESH2D_PIXEL_BGRA) {
            for (uint32_t i = 0; i < w; i++) {
                d[i * 4 + 0] = s[i * 4 + 2];
                d[i * 4 + 1] = s[i * 4 + 1];
                d[i * 4 + 2] = s[i * 4 + 0];
                d[i * 4 + 3] = s[i * 4 + 3];
            }
        } else {
            memcpy(d, s, (size_t)w * 4);
        }
    }
    TextureScope ts;
    UnpackScope us;
    glBindTexture(GL_TEXTURE_2D, t->id);
    glTexSubImage2D(GL_TEXTURE_2D, 0, (GLint)x, (GLint)y, (GLsizei)w, (GLsizei)h, GL_RGBA, GL_UNSIGNED_BYTE, packed.data());
    return 1;
}

void release_texture(void *texture) {
    auto *t = static_cast<Tex *>(texture);
    if (!t) return;
    if (t->id) glDeleteTextures(1, &t->id);
    delete t;
}

void apply_blend(uint32_t mode) {
    switch (mode) {
    case KZGPU_MESH2D_BLEND_OPAQUE:
        glDisable(GL_BLEND);
        return;
    case KZGPU_MESH2D_BLEND_PREMULTIPLIED:
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        return;
    case KZGPU_MESH2D_BLEND_ADD_ALPHA:
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_SRC_ALPHA, GL_ONE);
        return;
    case KZGPU_MESH2D_BLEND_ADD:
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ONE);
        return;
    case KZGPU_MESH2D_BLEND_ALPHA:
    default:
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        return;
    }
}

int draw_mesh(const kzgpu_mesh2d_batch *b) {
    if (!b || b->size < sizeof(kzgpu_mesh2d_batch) || b->itemSize < sizeof(kzgpu_mesh2d_item)) return 0;
    if (!b->positions || !b->indices || b->vertexCount == 0 || b->itemCount == 0) return 1;
    if (!ensure_ready()) return 0;

    GLint vp[4];
    glGetIntegerv(GL_VIEWPORT, vp);
    if (vp[2] <= 0 || vp[3] <= 0) return 0;

    SavedGL saved;
    save_gl(saved);

    glUseProgram(g.program);
    glBindVertexArray(g.vao);
    const size_t vc = b->vertexCount;
    glBindBuffer(GL_ARRAY_BUFFER, g.vboPos);
    glBufferData(GL_ARRAY_BUFFER, vc * 2 * sizeof(float), b->positions, GL_STREAM_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, g.vboUv);
    if (b->texCoords) {
        glBufferData(GL_ARRAY_BUFFER, vc * 2 * sizeof(float), b->texCoords, GL_STREAM_DRAW);
    } else {
        std::vector<float> zero(vc * 2, 0.f);
        glBufferData(GL_ARRAY_BUFFER, zero.size() * sizeof(float), zero.data(), GL_STREAM_DRAW);
    }
    glBindBuffer(GL_ARRAY_BUFFER, g.vboColor);
    if (b->colors) {
        glBufferData(GL_ARRAY_BUFFER, vc * 4, b->colors, GL_STREAM_DRAW);
    } else {
        std::vector<uint32_t> white(vc, 0xffffffffu);
        glBufferData(GL_ARRAY_BUFFER, vc * 4, white.data(), GL_STREAM_DRAW);
    }
    // baseVertex は GLES 3.0 に無いので、 インデックスに足してから送る
    const uint8_t *itemBytes = reinterpret_cast<const uint8_t *>(b->items);
    g.indexBuf.clear();
    std::vector<uint32_t> offsets(b->itemCount);
    for (uint32_t i = 0; i < b->itemCount; i++) {
        const auto *it = reinterpret_cast<const kzgpu_mesh2d_item *>(itemBytes + (size_t)i * b->itemSize);
        offsets[i] = (uint32_t)g.indexBuf.size();
        if (it->type != KZGPU_MESH2D_ITEM_DRAW || it->firstIndex + it->indexCount > b->indexCount) continue;
        for (uint32_t k = 0; k < it->indexCount; k++)
            g.indexBuf.push_back(b->indices[it->firstIndex + k] + (uint32_t)it->baseVertex);
    }
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, g.indexBuf.size() * sizeof(uint32_t), g.indexBuf.data(), GL_STREAM_DRAW);

    const float *m = b->matrix;
    const float mat3[9] = { m[0], m[1], 0.f, m[2], m[3], 0.f, m[4], m[5], 1.f };
    glUniform2f(g.uSize, (float)vp[2], (float)vp[3]);
    glUniformMatrix3fv(g.uMatrix, 1, GL_FALSE, mat3);
    glUniform1f(g.uOpacity, b->opacity);
    glUniform1i(g.uTex, 0);
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    for (uint32_t i = 0; i < b->itemCount; i++) {
        const auto *it = reinterpret_cast<const kzgpu_mesh2d_item *>(itemBytes + (size_t)i * b->itemSize);
        if (it->type != KZGPU_MESH2D_ITEM_DRAW || it->indexCount == 0) continue;
        if (it->stencil != KZGPU_MESH2D_STENCIL_NONE) continue;   // マスクは扱わない
        if ((it->filter != KZGPU_MESH2D_FILTER_NONE || it->post != KZGPU_MESH2D_POST_NONE) && !g.warnedUnsupported) {
            g.warnedUnsupported = true;
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "gles_mesh2d: color filter / post effects are ignored");
        }
        auto *t = static_cast<Tex *>(it->texture);
        glBindTexture(GL_TEXTURE_2D, t ? t->id : g.white);
        apply_blend(it->blend);
        glUniform1f(g.uColorScale, it->colorScale > 0.f ? it->colorScale : 1.f);
        if (it->flags & KZGPU_MESH2D_FLAG_CLIP) {
            // クリップ矩形はメッシュの座標。 行列を掛けた外接矩形をビューポート内の画素にする
            float xs[4], ys[4];
            const float cx[4] = { it->clip[0], it->clip[2], it->clip[0], it->clip[2] };
            const float cy[4] = { it->clip[1], it->clip[1], it->clip[3], it->clip[3] };
            for (int k = 0; k < 4; k++) {
                xs[k] = m[0] * cx[k] + m[2] * cy[k] + m[4];
                ys[k] = m[1] * cx[k] + m[3] * cy[k] + m[5];
            }
            float l = std::max(0.f, *std::min_element(xs, xs + 4));
            float t2 = std::max(0.f, *std::min_element(ys, ys + 4));
            float r = std::min((float)vp[2], *std::max_element(xs, xs + 4));
            float bt = std::min((float)vp[3], *std::max_element(ys, ys + 4));
            if (r <= l || bt <= t2) continue;
            int il = (int)std::floor(l), it2 = (int)std::floor(t2), ir = (int)std::ceil(r), ib = (int)std::ceil(bt);
            glEnable(GL_SCISSOR_TEST);
            glScissor(vp[0] + il, vp[1] + (vp[3] - ib), ir - il, ib - it2);
        } else {
            glDisable(GL_SCISSOR_TEST);
        }
        GLenum mode = (it->flags & KZGPU_MESH2D_FLAG_TRIANGLE_STRIP) ? GL_TRIANGLE_STRIP : GL_TRIANGLES;
        glDrawElements(mode, (GLsizei)it->indexCount, GL_UNSIGNED_INT,
            reinterpret_cast<const void *>((uintptr_t)offsets[i] * sizeof(uint32_t)));
    }

    restore_gl(saved);
    return 1;
}

kzgpu_host_api g_api = {};

} // namespace

const kzgpu_host_api *gles_mesh2d_host_api() {
    if (g_api.size == 0) {
        g_api.size = sizeof(kzgpu_host_api);
        g_api.version = KZGPU_HOST_API_VERSION;
        g_api.getDevice = get_device;
        g_api.getShaderFormats = get_shader_formats;
        g_api.getCurrentTarget = get_current_target;
        g_api.beginExternal = begin_external;
        g_api.endExternal = end_external;
        g_api.createMesh2DTexture = create_texture;
        g_api.updateMesh2DTexture = update_texture;
        g_api.releaseMesh2DTexture = release_texture;
        g_api.drawMesh2D = draw_mesh;
        g_api.log = log_msg;
    }
    return &g_api;
}

void gles_mesh2d_uninit() {
    if (!g.ready) return;
    glDeleteProgram(g.program);
    glDeleteVertexArrays(1, &g.vao);
    GLuint bufs[4] = { g.vboPos, g.vboUv, g.vboColor, g.ibo };
    glDeleteBuffers(4, bufs);
    glDeleteTextures(1, &g.white);
    g = State();
}
