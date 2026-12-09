// ============================================================
// GPU 版 (JSENGINE_RENDER=GPU) の動作確認サンプル
// ============================================================
//
// WebGL (gl) の代わりの 2D 描画 API `gpu` を一通り使う:
//   - gpu.clear / gpu.fillRect (色の矩形・半透明)
//   - gpu.loadTexture + gpu.drawTexture (画像・部分切り出し・拡縮・合成モード)
//   - gpu.setMatrix (回転)
//   - gpu.setClipRect (矩形の切り抜き)
//   - Canvas2D (ThorVG) で描いた文字を gpu.drawTexture で重ねる
//   - gpu.createTexture + update (毎フレーム CPU で書き換えるテクスチャ)
//   - gpu.drawMesh (頂点色つきの任意のメッシュ。 外部描画部へ渡す関数表と同じ経路)
//   - まとめ描画: 同じテクスチャの小さな四角形を 400 個 (gpu.stats で描画回数を見る)
//
// 起動 (リポジトリルートから、 GPU 版のビルドで):
//   build/x64-windows-gpu/Release/jsengine.exe -data samples/gpu_hello
// GLES 版で起動したときは、 その旨を表示するだけ。
//
// 画像とフォントは data/ のものを借りる (このサンプルは置いていない)。

const DATA = "../../data/";

Canvas2D.loadFont(DATA + "fonts/OpenSans-Regular.ttf");
Canvas2D.loadFont(DATA + "fonts/NotoSansJP-Regular.otf");

const isGpu = globalThis.__RENDER__ === "gpu";
console.log("render backend: " + globalThis.__RENDER__ + (isGpu ? " (" + gpu.backend + ")" : ""));

let t = 0;
let img = null, pattern = null, dyn = null, hud = null;
const DYN = 64;
const dynPixels = new Uint8Array(DYN * DYN * 4);

if (isGpu) {
    img = gpu.loadTexture(DATA + "sample.png");
    pattern = gpu.loadTexture(DATA + "test_pattern.png");
    dyn = gpu.createTexture(DYN, DYN);
    hud = new Canvas2D(640, 120);
}

function drawHud() {
    hud.clearRect(0, 0, hud.width, hud.height);
    hud.fillStyle = "rgba(0,0,0,0.6)";
    hud.fillRect(0, 0, hud.width, hud.height);
    hud.fillStyle = "#ffffff";
    hud.font = "24px Open Sans";
    hud.fillText("jsengine GPU backend: " + gpu.backend, 16, 36);
    hud.font = "20px Noto Sans JP";
    hud.fillText("SDL_GPU + kzgpu の Mesh2D で描いています  t=" + t.toFixed(1), 16, 72);
    const st = gpu.stats;
    hud.fillText("画面 " + gpu.width + "x" + gpu.height + "   前フレーム: 描画 " + st.drawCalls + " 回 / 四角形 " + st.quads + " 個", 16, 104);
}

function updateDyn() {
    // 毎フレーム CPU で書き換える (動画のフレームと同じ流れ)
    for (let y = 0; y < DYN; y++) {
        for (let x = 0; x < DYN; x++) {
            const i = (y * DYN + x) * 4;
            const v = Math.sin(x * 0.2 + t * 3) * Math.cos(y * 0.2 - t * 2);
            dynPixels[i] = 128 + 127 * v;
            dynPixels[i + 1] = 128 - 127 * v;
            dynPixels[i + 2] = 255;
            dynPixels[i + 3] = 255;
        }
    }
    dyn.update(dynPixels);
}

globalThis.update = function (dt) {
    t += dt / 1000;
};

globalThis.render = function () {
    if (!isGpu) return;
    gpu.clear(0.12, 0.14, 0.2, 1);

    // 色の矩形 (不透明・半透明)
    gpu.fillRect(40, 160, 200, 120, [0.9, 0.2, 0.2, 1]);
    gpu.fillRect(120, 220, 200, 120, 0x8033cc66);   // 0xAARRGGBB

    // 画像そのまま・拡縮・部分切り出し
    if (img) {
        // sample.png は 8x8 なので拡大して見せる
        gpu.drawTexture(img, 380, 160, 128, 128);
        gpu.drawTexture(img, 520, 160, 128, 128, { opacity: 0.5 });
        gpu.drawTexture(img, 660, 160, 64, 64, { sx: 0, sy: 0, sw: 4, sh: 4 });
    }
    if (pattern) {
        gpu.drawTexture(pattern, 760, 160, 160, 160, { sx: 0, sy: 0, sw: pattern.width / 2, sh: pattern.height / 2 });
        gpu.drawTexture(pattern, 940, 160, 160, 160, { blend: "add", opacity: 0.6 });
    }

    // 回転 (中心 (1000, 480) のまわり)
    const c = Math.cos(t), s = Math.sin(t);
    gpu.setMatrix(c, s, -s, c, 1000, 480);
    gpu.fillRect(-60, -60, 120, 120, [1, 0.8, 0.2, 1]);
    if (pattern) gpu.drawTexture(pattern, -40, -40, 80, 80);
    gpu.resetMatrix();

    // 矩形の切り抜き
    gpu.setClipRect(40, 420, 300, 200);
    const off = (t * 80) % 300;
    for (let i = -1; i < 3; i++) gpu.fillRect(40 + off + i * 150, 420, 75, 200, [0.3, 0.6, 1, 1]);
    gpu.clearClipRect();

    // 任意のメッシュ (gpu.drawMesh): 頂点色つきの六角形を回す。 行列は setMatrix が効く
    {
        const pos = [0, 0], cols = [0xffffffff], idx = [];
        for (let k = 0; k <= 6; k++) {
            const a = k / 6 * Math.PI * 2;
            pos.push(Math.cos(a) * 90, Math.sin(a) * 90);
            // メモリ上 R,G,B,A (α 掛け済み) = 0xAABBGGRR
            cols.push(k % 2 ? 0xffff6020 : 0xff20c0ff);
            if (k > 0) idx.push(0, k, k + 1);
        }
        gpu.setMatrix(Math.cos(-t), Math.sin(-t), -Math.sin(-t), Math.cos(-t), 760, 560);
        gpu.drawMesh({ positions: new Float32Array(pos), colors: new Uint32Array(cols), indices: idx, opacity: 0.9 });
        gpu.resetMatrix();
    }

    // まとめ描画: 同じテクスチャ・同じ合成が続くので 1 回の描画になる
    if (pattern) {
        for (let i = 0; i < 400; i++) {
            const a = i * 0.157 + t * 0.5;
            const r = 30 + (i % 20) * 4;
            gpu.drawTexture(pattern, 1140 + Math.cos(a) * r - 6, 600 + Math.sin(a) * r * 0.6 - 6, 12, 12, { opacity: 0.4 + 0.6 * ((i % 5) / 4) });
        }
    }

    // CPU で書き換えるテクスチャ
    updateDyn();
    gpu.drawTexture(dyn, 400, 440, 192, 192);

    // Canvas2D の文字を重ねる
    drawHud();
    gpu.drawTexture(hud, 20, 20);
};

// 自動確認用: REPL から __gpuHello.t を見る
globalThis.__gpuHello = { get t() { return t; } };
