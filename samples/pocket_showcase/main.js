// ============================================================
// PocketJS ショーケース (PocketUI)
// ============================================================
//
// ui/main.tsx で書いた凝った UI (タブ・ステータスゲージ・設定のスライダーとスイッチ・図鑑・
// ダイアログ・トースト) を画面いっぱいに描く。 GLES 版・GPU 版とも同じコードで動く。
//
//   L / R (Q・E、 PageUp・PageDown、 パッドの LB・RB): タブ切り替え (タブの見出しはクリックでも)
//   矢印 / 十字: フォーカス移動、 Enter / Space: 決定、 Esc / Backspace: 戻る、 マウス: クリック
//   設定タブのスライダーと 3 択は、 その行にフォーカスを置いて ← →
//
// 起動 (リポジトリルートから):
//   build/x64-windows/Release/jsengine.exe -data samples/pocket_showcase
// UI を書き換えたら作り直す:
//   tools/build_pocket_ui.ps1 -PocketJs <pocketjs の checkout> -Ui samples/pocket_showcase/ui -Out data/pocket/showcase.pkb
// .pkb・フォント・効果音・入力の部品 (utils/pocket_app.js) は data/ のものを借りる
// (data/main.js のデモ一覧の「PocketJS」と同じ .pkb)。

const DATA = "../../data/";
loadScript(DATA + "utils/pocket_app.js");

const audioCtx = new AudioContext();
function beep() {
    const b = audioCtx.createBufferSource(DATA + "beep.wav");
    b.volume = 0.4;
    b.start();
}

let app = null;
let message = "";
const log = [];   // UI から届いたもの (REPL での確認用)

if (!PocketApp.available) {
    message = "このビルドには PocketUI がありません (JSENGINE_USE_POCKET=ON でビルド)";
    console.log(message);
} else {
    Canvas2D.loadFont(DATA + "fonts/NotoSansJP-Regular.otf");
    Canvas2D.loadFont(DATA + "fonts/NotoEmoji-Regular.ttf");
    app = new PocketApp(DATA + "pocket/showcase.pkb", {
        fonts: ["Noto Sans JP", "NotoEmoji-Regular"],
        onMessage(msg) {
            log.push(msg);
            if (log.length > 50) log.shift();
            switch (msg.type) {
                case "se": beep(); break;
                case "volume": audioCtx.masterVolume = msg.value; break;
                case "setting": console.log("setting " + msg.key + " = " + msg.value); break;
                case "action": console.log("action " + msg.id); break;
            }
        },
    });
    // UI のヘッダーに出す動作環境
    app.send({ host: "jsengine", backend: __RENDER__ === "gpu" ? "SDL_GPU" : "OpenGL ES 3.0" });
}

globalThis.__showcase = { get app() { return app; }, log };   // REPL での確認用

globalThis.update = function (dt) {
    if (app) app.update();
};

globalThis.render = function () {
    // 縦横比を保って中央に描くので、 余白を塗っておく
    if (__RENDER__ === "gpu") gpu.clear(0.02, 0.03, 0.06, 1);
    else { gl.clearColor(0.02, 0.03, 0.06, 1); gl.clear(gl.COLOR_BUFFER_BIT); }
    if (app) app.draw();
    else if (message) console.log(message), (message = "");
};
