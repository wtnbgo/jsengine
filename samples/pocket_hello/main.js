// ============================================================
// PocketJS の UI を jsengine で動かすサンプル (PocketUI)
// ============================================================
//
// ui/main.tsx (TSX/Solid) で書いた 640x360 の UI を、 2 倍の 1280x720 で画面に描く。
//   - 矢印キー / 十字: フォーカス移動、 Enter / Space: 決定、 Esc / Backspace: 取消
//   - マウス: クリックで押す
//   - UI からの通知 (ボタンを押した) を受け取って、 UI へタイトル文字列を送り返す
//   - T: 表示の出し方を切り替える (GLES 版のみ)
//       draw    = ui.draw() で直接描く (既定。 拡大しても文字がにじまない)
//       texture = CPU のラスタ (640x360) を ui.texture (WebGL のテクスチャ) として 2 倍に貼る
//
// 起動 (リポジトリルートから、 JSENGINE_USE_POCKET=ON のビルドで。 GPU 版・GLES 版とも):
//   build/x64-windows/Release/jsengine.exe -data samples/pocket_hello
// UI を書き換えたら tools/build_pocket_ui.ps1 で hello.pkb を作り直す。
// フォントは data/ のものを借りる。

const DATA = "../../data/";
const SCALE = 2;

let ui = null;
let message = "";
if (typeof PocketUI === "undefined") {
    message = "このビルドには PocketUI がありません (JSENGINE_USE_POCKET=ON でビルド)";
    console.log(message);
} else {
    // フォントは jsengine 共通の登録に入れる (Canvas2D の文字と同じものを使う)。
    // fonts を省くと登録済みの全フォントを登録順 (= フォールバックの順) に使う
    Canvas2D.loadFont(DATA + "fonts/NotoSansJP-Regular.otf");
    Canvas2D.loadFont(DATA + "fonts/NotoEmoji-Regular.ttf");
    // GLES 版は texture: true で CPU のラスタも動かし、 T キーで見比べられるようにする
    const gles = __RENDER__ === "gles";
    ui = new PocketUI("hello.pkb", { fonts: ["Noto Sans JP", "NotoEmoji-Regular"], texture: gles });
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
let mode = "draw";
addEventListener("keydown", (e) => {
    if (KEYMAP[e.code]) held.add(KEYMAP[e.code]);
    if (e.code === "KeyT" && ui && __RENDER__ === "gles") {
        mode = mode === "draw" ? "texture" : "draw";
        console.log("mode: " + mode);
    }
});
addEventListener("keyup", (e) => { if (KEYMAP[e.code]) held.delete(KEYMAP[e.code]); });

let mouseX = 0, mouseY = 0, mouseDown = false;
addEventListener("mousemove", (e) => { mouseX = e.clientX; mouseY = e.clientY; });
addEventListener("mousedown", (e) => { mouseX = e.clientX; mouseY = e.clientY; if (e.button === 0) mouseDown = true; });
addEventListener("mouseup", (e) => { if (e.button === 0) mouseDown = false; });

const received = [];
globalThis.__pocket = {
    get ui() { return ui; }, received, held,
    get mode() { return mode; }, set mode(v) { mode = v; },
};   // REPL での確認用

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

// GLES 版: ui.texture を画面いっぱいに貼る最小の WebGL
let quad = null;
function drawTextureQuad(tex) {
    if (!quad) {
        const vs = gl.createShader(gl.VERTEX_SHADER);
        gl.shaderSource(vs, `#version 300 es
in vec2 p; out vec2 uv;
void main() { uv = vec2(p.x, 1.0 - p.y); gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }`);
        gl.compileShader(vs);
        const fs = gl.createShader(gl.FRAGMENT_SHADER);
        gl.shaderSource(fs, `#version 300 es
precision mediump float; in vec2 uv; uniform sampler2D t; out vec4 c;
void main() { c = texture(t, uv); }`);
        gl.compileShader(fs);
        const prog = gl.createProgram();
        gl.attachShader(prog, vs); gl.attachShader(prog, fs);
        gl.bindAttribLocation(prog, 0, "p");
        gl.linkProgram(prog);
        const vao = gl.createVertexArray();
        gl.bindVertexArray(vao);
        const buf = gl.createBuffer();
        gl.bindBuffer(gl.ARRAY_BUFFER, buf);
        gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([0, 0, 1, 0, 0, 1, 1, 1]), gl.STATIC_DRAW);
        gl.enableVertexAttribArray(0);
        gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
        quad = { prog, vao };
    }
    gl.useProgram(quad.prog);
    gl.bindVertexArray(quad.vao);
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, tex);
    gl.enable(gl.BLEND);
    gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
}

globalThis.render = function () {
    if (!ui) return;
    if (__RENDER__ === "gpu") {
        gpu.clear(0.05, 0.05, 0.08, 1);
        ui.draw(0, 0, SCALE);
        return;
    }
    gl.clearColor(0.05, 0.05, 0.08, 1);
    gl.clear(gl.COLOR_BUFFER_BIT);
    if (mode === "texture") drawTextureQuad(ui.texture);
    else ui.draw(0, 0, SCALE);
};
