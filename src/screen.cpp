// 画面の論理サイズとウィンドウへの出し方 (説明は screen.h)
#include "screen.h"

#ifndef JSENGINE_RENDER_GPU
#include "glad/gles2.h"
#endif

namespace {
int g_logicalW = 1280;
int g_logicalH = 720;

// ウィンドウの実ピクセル / 点 の比
float pixel_density(SDL_Window *window) {
    int w = 0, h = 0, pw = 0, ph = 0;
    SDL_GetWindowSize(window, &w, &h);
    SDL_GetWindowSizeInPixels(window, &pw, &ph);
    return (w > 0 && pw > 0) ? (float)pw / (float)w : 1.0f;
}
}  // namespace

void screen_set_logical_size(int w, int h) {
    if (w > 0 && h > 0) { g_logicalW = w; g_logicalH = h; }
}
int screen_logical_width() { return g_logicalW; }
int screen_logical_height() { return g_logicalH; }

SDL_FRect screen_fit_rect(SDL_Window *window) {
    int pw = 0, ph = 0;
    if (window) SDL_GetWindowSizeInPixels(window, &pw, &ph);
    if (pw <= 0 || ph <= 0) return SDL_FRect{ 0, 0, (float)g_logicalW, (float)g_logicalH };
    float s = SDL_min((float)pw / g_logicalW, (float)ph / g_logicalH);
    float w = g_logicalW * s, h = g_logicalH * s;
    // 拡大縮小しないとき (同じ大きさ) にちょうど整数の位置へ来るよう丸める
    float x = SDL_floorf((pw - w) * 0.5f), y = SDL_floorf((ph - h) * 0.5f);
    return SDL_FRect{ x, y, w, h };
}

void screen_window_to_logical(SDL_Window *window, float wx, float wy, double *lx, double *ly) {
    if (!window) { *lx = wx; *ly = wy; return; }
    SDL_FRect r = screen_fit_rect(window);
    float d = pixel_density(window);
    *lx = (wx * d - r.x) * (double)g_logicalW / r.w;
    *ly = (wy * d - r.y) * (double)g_logicalH / r.h;
}

double screen_window_scale_to_logical(SDL_Window *window) {
    if (!window) return 1.0;
    SDL_FRect r = screen_fit_rect(window);
    return pixel_density(window) * (double)g_logicalW / r.w;
}

#ifndef JSENGINE_RENDER_GPU
namespace {
GLuint g_fbo = 0, g_color = 0, g_depth = 0;
int g_fboW = 0, g_fboH = 0;
bool g_offscreen = false;

void destroy_fbo() {
    if (g_fbo) glDeleteFramebuffers(1, &g_fbo);
    if (g_color) glDeleteRenderbuffers(1, &g_color);
    if (g_depth) glDeleteRenderbuffers(1, &g_depth);
    g_fbo = g_color = g_depth = 0;
    g_fboW = g_fboH = 0;
}

bool ensure_fbo(int w, int h) {
    if (g_fbo && g_fboW == w && g_fboH == h) return true;
    GLint prevRb = 0;
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &prevRb);
    destroy_fbo();
    glGenRenderbuffers(1, &g_color);
    glBindRenderbuffer(GL_RENDERBUFFER, g_color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    // 既定のフレームバッファと同じく深度 24 + ステンシル 8 (app.cpp の SDL_GL_SetAttribute)
    glGenRenderbuffers(1, &g_depth);
    glBindRenderbuffer(GL_RENDERBUFFER, g_depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)prevRb);

    GLint prevFb = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFb);
    glGenFramebuffers(1, &g_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, g_color);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, g_depth);
    GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prevFb);
    if (st != GL_FRAMEBUFFER_COMPLETE) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "screen: offscreen framebuffer incomplete (0x%X)", st);
        destroy_fbo();
        return false;
    }
    g_fboW = w; g_fboH = h;
    return true;
}
}  // namespace

unsigned int screen_default_fbo() { return g_offscreen ? g_fbo : 0; }

void screen_gles_begin_frame(SDL_Window *window) {
    int pw = 0, ph = 0;
    SDL_GetWindowSizeInPixels(window, &pw, &ph);
    if (pw <= 0 || ph <= 0) return;  // 最小化中など
    bool want = (pw != g_logicalW || ph != g_logicalH);
    GLuint oldDefault = screen_default_fbo();
    if (want && !ensure_fbo(g_logicalW, g_logicalH)) want = false;
    if (!want && g_offscreen) {
        g_offscreen = false;
    } else if (want) {
        g_offscreen = true;
    }
    GLuint newDefault = screen_default_fbo();
    if (newDefault != oldDefault) {
        // JS が「既定のフレームバッファ」を bind したままなら、 新しい既定に付け替える
        GLint cur = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &cur);
        if ((GLuint)cur == oldDefault) glBindFramebuffer(GL_FRAMEBUFFER, newDefault);
        // 画面に直接描くときのビューポートは JS が論理サイズで指定している前提のまま
        if (newDefault == 0) destroy_fbo();
    }
}

void screen_gles_end_frame(SDL_Window *window) {
    if (!g_offscreen || !g_fbo) return;
    int pw = 0, ph = 0;
    SDL_GetWindowSizeInPixels(window, &pw, &ph);
    if (pw <= 0 || ph <= 0) return;
    SDL_FRect r = screen_fit_rect(window);

    // 触る状態を保存 (WebGL / pixi の状態キャッシュを壊さない)
    GLint prevRead = 0, prevDraw = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevRead);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevDraw);
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLboolean mask[4];
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    GLfloat clear[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);

    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, g_fbo);
    // GL は左下原点。 fit 矩形 (左上原点) を下からの位置に直す
    GLint x0 = (GLint)r.x, x1 = (GLint)(r.x + r.w);
    GLint y0 = (GLint)(ph - (r.y + r.h)), y1 = (GLint)(ph - r.y);
    glBlitFramebuffer(0, 0, g_fboW, g_fboH, x0, y0, x1, y1, GL_COLOR_BUFFER_BIT, GL_LINEAR);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)prevRead);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)prevDraw);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    glColorMask(mask[0], mask[1], mask[2], mask[3]);
    glClearColor(clear[0], clear[1], clear[2], clear[3]);
}
#endif
