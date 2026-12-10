#include "app.hpp"
#include "jsengine.hpp"
#include "webaudio.h"
#include "webgamepad.h"
#include "canvas2d.h"
#include "screen.h"
#include <string>
#if defined(JSENGINE_USE_POCKET) && !defined(JSENGINE_RENDER_GPU)
#include "gles_mesh2d.h"
#endif
#ifdef JSENGINE_RENDER_GPU
#include "gpu2d.h"
#include "GpuHost.h"
#else
#include "glad/gles2.h"
#endif
#ifdef JSENGINE_USE_REPL
#include "repl.h"
#endif
#ifdef JSENGINE_USE_MOVIE_PLAYER
#include "video.h"
#endif
#include "image_decode_pool.h"

// 静的メンバ初期化
App* App::instance_ = nullptr;

App::App() : window_(nullptr), context_(nullptr), result_(SDL_APP_CONTINUE)
{
    instance_ = this;
}

bool App::init(int argc, char *argv[]) 
{
#ifdef JSENGINE_RENDER_GPU
    int flags = 0;
#else
    int flags = SDL_WINDOW_OPENGL;
#endif
#if __IPHONEOS__ || __ANDROID__ || __WINRT__
    flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
#else
    flags |= SDL_WINDOW_RESIZABLE;
#endif

#ifndef JSENGINE_RENDER_GPU
    // これを指定すると egl ベースでの dll 読み込み処理になる（Angleなどが使える）
    // 指定が無い場合は wgl ベースでの GLES のロードを試みて駄目な場合はDLLを読む
    //SDL_SetHint(SDL_HINT_OPENGL_ES_DRIVER, "1");
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif

#if !defined(JSENGINE_RENDER_GPU) && defined(JSENGINE_ANGLE_GLES_LIB) && defined(JSENGINE_ANGLE_EGL_LIB)
    // macOS: OpenGL ES は実行ファイルの隣に置いた ANGLE (Metal) で出す。 SDL は既定でライブラリ名だけで
    // dlopen するので、 絶対パスをヒントで渡す (ウィンドウ / コンテキストを作る前に要る)
    if (const char *base = SDL_GetBasePath()) {
        std::string gles = std::string(base) + JSENGINE_ANGLE_GLES_LIB;
        std::string egl = std::string(base) + JSENGINE_ANGLE_EGL_LIB;
        if (SDL_GetPathInfo(gles.c_str(), nullptr) && SDL_GetPathInfo(egl.c_str(), nullptr)) {
            SDL_SetHint(SDL_HINT_OPENGL_LIBRARY, gles.c_str());
            SDL_SetHint(SDL_HINT_EGL_LIBRARY, egl.c_str());
            SDL_Log("ANGLE: %s", gles.c_str());
        } else {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "ANGLE libraries not found in %s", base);
        }
    }
#endif

    // ウィンドウ生成
    window_ = SDL_CreateWindow("JsEngine", 1280, 720, flags);
    if (!window_) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to create window: %s", SDL_GetError());
        return false;
    }

#ifdef JSENGINE_RENDER_GPU
    // GPU 版: SDL_GPU のデバイス (kzgpu) と、 それを使う SDL_Renderer を作る。
    // -gpudriver <name> で SDL_GPU のドライバを選べる (vulkan / direct3d12 / metal ...)
    {
        TVPGpu::DeviceCreateParams dp;
        for (int i = 1; i < argc; i++) {
            if (SDL_strcmp(argv[i], "-gpudriver") == 0 && i + 1 < argc) dp.driver = argv[i + 1];
        }
        TVPGpu::SetDeviceCreateParams(dp);
    }
    if (!gpu2d_init(window_)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Unable to initialize SDL_GPU");
        return false;
    }
#else
   if ((context_ = SDL_GL_CreateContext(window_)) == NULL) {
      SDL_Log("Unable to create GL context: %s", SDL_GetError());
      return false;
    }
    SDL_GL_MakeCurrent(window_, context_);

    // load gles2
    int gles_version = gladLoadGLES2((GLADloadfunc)SDL_GL_GetProcAddress);
    if (!gles_version) {
        SDL_Log("Unable to load GLES.\n");
        return false;
    }
    SDL_Log("Loaded GLES %d.%d.\n",
           GLAD_VERSION_MAJOR(gles_version), GLAD_VERSION_MINOR(gles_version));

#ifdef JSENGINE_USE_THORVG_GL_INITPROC
    // thorvg を TVG_GL_INITPROC=ON でビルドしている環境 (NX 等) では、
    // GL 関数取得を SDL の GetProcAddress に委ねる必要がある。
    // 内部 API なので forward 宣言して直接呼ぶ (静的リンク前提)。
    extern void glInitProc(void* (*getProcAddress)(const char*));
    glInitProc(reinterpret_cast<void* (*)(const char*)>(SDL_GL_GetProcAddress));
#endif

#ifndef NDEBUG
    // KHR_debug が使える場合は GL エラーの詳細メッセージを取得（Debug ビルドのみ）
    if (GLAD_GL_KHR_debug && glad_glDebugMessageCallbackKHR) {
        glEnable(GL_DEBUG_OUTPUT_KHR);
        glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS_KHR);
        glad_glDebugMessageCallbackKHR(
            [](GLenum source, GLenum type, GLuint id, GLenum severity,
               GLsizei length, const GLchar *message, const void *userParam) {
                // NOTIFICATION（severity=0x826B）は無視
                if (severity == 0x826B) return;
                SDL_Log("GL_DEBUG: src=0x%X type=0x%X id=%u sev=0x%X: %s",
                        source, type, id, severity, message);
            },
            nullptr);
        SDL_Log("GL KHR_debug callback enabled");
    }
#endif

    SDL_GL_SetSwapInterval(1); // 1: VSYNC
#endif // JSENGINE_RENDER_GPU

    // データパス決定（デフォルト: data、-data オプションで変更可）
    const char *dataPath = "data";
    const char *sysinitOverride = nullptr;  // -sysinit <path> で内蔵 sysinit.js を差し替え
    const char *rpgmvProject = nullptr;     // -rpgmv <project-path> で RPG MV ブート起動
    for (int i = 1; i < argc; i++) {
        if (SDL_strcmp(argv[i], "-data") == 0 && i + 1 < argc) {
            dataPath = argv[i + 1];
        } else if (SDL_strcmp(argv[i], "-sysinit") == 0 && i + 1 < argc) {
            sysinitOverride = argv[i + 1];
        } else if (SDL_strcmp(argv[i], "-rpgmv") == 0 && i + 1 < argc) {
            // -rpgmv <project> 指定時は dataPath を上書きして、 内蔵 rpgmv_main.js を main.js
            // の代わりに評価する。 これで RPG Maker MV プロジェクトを直接起動できる。
            rpgmvProject = argv[i + 1];
            dataPath = rpgmvProject;
        }
    }

    // Canvas2D (ThorVG) 初期化
    canvas2d_init();

    // オーディオシステム初期化
    webaudio_init();

    // ゲームパッドサブシステム初期化
    webgamepad_init();

    // JsEngine 初期化
    jsEngine_ = std::make_unique<JsEngine>();
    jsEngine_->setBasePath(dataPath);
    SDL_Log("Data path: %s", jsEngine_->getBasePath().c_str());
    if (!jsEngine_->init(argc, argv)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to initialize JsEngine");
        return false;
    }

    // 内蔵 sysinit.js (ブラウザシム) を main.js より先に実行
    if (!jsEngine_->loadSysinit(sysinitOverride)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to load sysinit");
        return false;
    }

    // ブート方式の選択:
    //   -rpgmv <project> 指定時は内蔵 rpgmv_main.js を ES Module で評価。
    //   それ以外は dataPath 配下の main.js を評価 (= 従来通り)。
    if (rpgmvProject) {
        if (!jsEngine_->loadRpgmvMain()) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to load built-in rpgmv_main.js");
            return false;
        }
    } else {
        if (!jsEngine_->loadFile("main.js")) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to load main.js");
            return false;
        }
    }

#ifdef JSENGINE_USE_REPL
    // REPL を起動。 main.js / rpgmv_main.js のロード後に立てるのは、 ワーカーから
    // 投げられる JS が main.js で定義した globalThis.* を参照できるようにするため。
    JsRepl::parseArgs(argc, argv);
    JsRepl::create(jsEngine_.get());
#endif

    return true;
}

App::~App()
{
#ifdef JSENGINE_USE_REPL
    // REPL ワーカーを止めてから JS エンジンを落とす (worker が JS 評価待ちなら起こす)。
    JsRepl::destroy();
#endif

#ifdef JSENGINE_USE_MOVIE_PLAYER
    // 全 MoviePlayer に Stop() を投げる (decoder thread を停止して、 audio sink を
    // 通じた SDL_AudioStream への書込が止まるようにする)。 JS の finalizer は
    // jsEngine_.reset() の中で走るので、 ここでは delete はしない。
    video_uninit();
#endif

    // 画像デコードプールを止める (ワーカースレッド join)。 完了済みで未 drain の
    // 結果は捨てられる (jsEngine 解放と一緒に JS 側の参照も GC される)。
    jsengine::image_decode_pool_shutdown();

    // ★ オーディオシステムを先に止める。
    // JsEngine 解放途中で abort/assert に遭遇した場合でも、 ma_engine が止まっていれば
    // 音が鳴り続ける事態を防げる。 JsAudioGain/Source の finalizer は webaudio_uninit 後
    // でも安全に動作するよう設計されている (StopAll 後の stream を delete or pending 移動するだけ)。
    webaudio_uninit();

    // JsEngine 終了
    if (jsEngine_) {
        jsEngine_.reset();
    }

    // ゲームパッドサブシステム終了
    webgamepad_uninit();

    // Canvas2D (ThorVG) 終了
    canvas2d_uninit();

#ifdef JSENGINE_RENDER_GPU
    gpu2d_uninit();
#elif defined(JSENGINE_USE_POCKET)
    // PocketUI の GLES 描画部の資源 (GL コンテキストを壊す前)
    gles_mesh2d_uninit();
#endif
    if (context_) {
        SDL_GL_DestroyContext(context_);
        context_ = nullptr;
    }
    if (window_) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }    
    instance_ = nullptr;
    SDL_Log("App cleaned up");
}


SDL_AppResult App::update(uint32_t delta)
{
#ifdef JSENGINE_USE_REPL
    // ワーカーから提出された REPL リクエストを 1 件処理。
    // update の頭で drain することで、 「直近の SwapWindow 後 〜 今フレームの
    // render より前」 のタイミングで JS 評価が走る。 captureScreen はここの
    // タイミングで前フレームの framebuffer を読む。
    JsRepl::drain();
#endif
    // 画像デコードプールの完了ジョブを取り出して Promise を resolve する。
    // GLTFLoader 等が Promise.all で並列待ちしている画像が、 ここで順次解決される。
    if (jsEngine_) {
        jsengine::drain_completed(jsEngine_->getContext());
    }
    if (jsEngine_) {
        jsEngine_->update(delta);
    }
    webaudio_update(delta);
    return result_;
}

void App::render()
{
#ifdef JSENGINE_RENDER_GPU
    if (!window_) return;
    gpu2d_begin_frame();
    if (jsEngine_) {
        jsEngine_->render();
    }
    gpu2d_end_frame();
#else
    if (!window_ || !context_) return;

    // ウィンドウが論理サイズと違う間は論理サイズのオフスクリーンへ描き、 拡大縮小して出す (screen.h)
    screen_gles_begin_frame(window_);

    // JS の render() 関数を呼び出す
    if (jsEngine_) {
        jsEngine_->render();
    }

    screen_gles_end_frame(window_);
    SDL_GL_SwapWindow(window_);
#endif
}

void App::handleEvent(const SDL_Event *event)
{
    if (jsEngine_) {
        jsEngine_->handleEvent(event);
    }
}
