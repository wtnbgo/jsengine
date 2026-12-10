// ============================================================
// PocketJS の UI を jsengine で動かすサンプル (PocketUI)
// ============================================================
//
// ui/main.tsx (TSX/Solid) で書いた 640x360 の UI を、 2 倍の 1280x720 で画面に描く。
//   - 矢印キー / 十字: フォーカス移動、 Enter / Space: 決定、 Esc / Backspace: 取消
//   - マウス: クリックで押す
//   - UI からの通知 (ボタンを押した) を受け取って、 UI へタイトル文字列を送り返す
//
// 起動 (リポジトリルートから、 JSENGINE_RENDER=GPU + JSENGINE_USE_POCKET=ON のビルドで):
//   build/x64-windows-gpu/Release/jsengine.exe -data samples/pocket_hello
// UI を書き換えたら tools/build_pocket_ui.ps1 で hello.pkb を作り直す。
// フォントは data/ のものを借りる。

const DATA = "../../data/";
const SCALE = 2;

let ui = null;
let message = "";
if (typeof PocketUI === "undefined") {
    message = "このビルドには PocketUI がありません (JSENGINE_RENDER=GPU + JSENGINE_USE_POCKET=ON でビルド)";
    console.log(message);
} else {
    // フォントは jsengine 共通の登録に入れる (Canvas2D の文字と同じものを使う)。
    // fonts を省くと登録済みの全フォントを登録順 (= フォールバックの順) に使う
    Canvas2D.loadFont(DATA + "fonts/NotoSansJP-Regular.otf");
    Canvas2D.loadFont(DATA + "fonts/NotoEmoji-Regular.ttf");
    ui = new PocketUI("hello.pkb", { fonts: ["Noto Sans JP", "NotoEmoji-Regular"] });
    console.log("PocketUI " + ui.width + "x" + ui.height);
    sendState({ title: "main.js からこんにちは" });
}

// UI へ状態を送る (UI 側の connectOverlay が受ける形: {"type":"state","value":...})
function sendState(value) {
    ui.post(JSON.stringify({ type: "state", value }));
}

// キー → PocketJS のボタン
const KEYMAP = {
    ArrowUp: "BUTTON_UP", ArrowDown: "BUTTON_DOWN", ArrowLeft: "BUTTON_LEFT", ArrowRight: "BUTTON_RIGHT",
    Enter: "BUTTON_CIRCLE", Space: "BUTTON_CIRCLE", Escape: "BUTTON_CROSS", Backspace: "BUTTON_CROSS",
};
const held = new Set();
addEventListener("keydown", (e) => { if (KEYMAP[e.code]) held.add(KEYMAP[e.code]); });
addEventListener("keyup", (e) => { if (KEYMAP[e.code]) held.delete(KEYMAP[e.code]); });

let mouseX = 0, mouseY = 0, mouseDown = false;
addEventListener("mousemove", (e) => { mouseX = e.clientX; mouseY = e.clientY; });
addEventListener("mousedown", (e) => { mouseX = e.clientX; mouseY = e.clientY; if (e.button === 0) mouseDown = true; });
addEventListener("mouseup", (e) => { if (e.button === 0) mouseDown = false; });

const received = [];
globalThis.__pocket = { get ui() { return ui; }, received, held };   // REPL での確認用

globalThis.update = function (dt) {
    if (!ui) return;
    let mask = 0;
    for (const name of held) mask |= PocketUI[name];
    ui.buttons = mask;
    ui.setPointer(mouseX / SCALE, mouseY / SCALE, mouseDown);
    ui.tick();
    let line;
    while ((line = ui.receive()) !== null) {
        received.push(line);
        console.log("from UI: " + line);
        try {
            const cmd = JSON.parse(line);
            if (cmd.type === "press") sendState({ title: cmd.id + " を押しました (" + cmd.count + " 回目)" });
        } catch (e) { /* 壊れた行は無視 */ }
    }
};

globalThis.render = function () {
    if (!ui) return;
    gpu.clear(0.05, 0.05, 0.08, 1);
    ui.draw(0, 0, SCALE);
};
