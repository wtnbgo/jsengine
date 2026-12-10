// ============================================================
// main_gpu.js - GPU (SDL_GPU) 版のデモ (data/main.js が __RENDER__ === "gpu" のとき読む)
// ============================================================
//
// WebGL (gl) は無く、 2D 描画 API `gpu` と Canvas2D で描く。 画像・フォント・音は data/ の共有のもの。
//   Tab   : PocketJS で作ったデモメニュー (pocket/demo_menu.pkb)
//   1..9  : デモを直接選ぶ  /  [ ] : 前後のデモ
//   Space : ビープ音
//   F3    : 左上の案内を出す / 消す
//
//   1: 図形と画像     fillRect / drawTexture / 切り出し / 合成モード / 回転 / 切り抜き
//   2: Canvas2D 文字  フォント・揃え・多言語 (Canvas2D で描いて gpu.drawTexture で重ねる)
//   3: Canvas2D 図形  パス・円弧・線 (毎フレーム描き直す)
//   4: メッシュ       gpu.drawMesh で画像を波打たせる・頂点色
//   5: スプライト     同じテクスチャの四角形を大量に (まとめ描画、 ↑↓ で数を変える)
//   6: CPU テクスチャ 毎フレーム CPU で書き換えるテクスチャ (プラズマ)
//   7: 動画           MoviePlayer (title.webm) を GpuTexture.update で毎フレーム送る
//   8: 音             Web Audio (ビープ・BGM のフェード・SE、 AudioGroup)
//   9: PocketJS       PocketJS で作った UI のショーケース (pocket/showcase.pkb)
//
// 起動オプション: -demo N で最初のデモを選ぶ

const W = gpu.width, H = gpu.height;

Canvas2D.loadFont("fonts/OpenSans-Regular.ttf");
Canvas2D.loadFont("fonts/OpenSans-Bold.ttf");
Canvas2D.loadFont("fonts/NotoSansJP-Regular.otf");
Canvas2D.loadFont("fonts/NotoSansSC-Regular.otf");
Canvas2D.loadFont("fonts/NotoEmoji-Regular.ttf");
Canvas2D.loadFont("fonts/RobotoMono-VariableFont_wght.ttf", "Mono");

const audioCtx = new AudioContext();
function playBeep() {
    const b = audioCtx.createBufferSource("beep.wav");
    b.volume = 0.5;
    b.start();
}

let demo = 1;
let t = 0;
let showHelp = true;
for (let i = 0; typeof __args !== "undefined" && i < __args.length; i++) {
    if (__args[i] === "-demo" && i + 1 < __args.length) demo = parseInt(__args[i + 1]) || 1;
}

const DEMOS = [
    { id: 1, key: "1", label: "図形と画像", desc: "矩形・画像・合成モード・回転・切り抜き" },
    { id: 2, key: "2", label: "Canvas2D 文字", desc: "フォント・揃え・多言語" },
    { id: 3, key: "3", label: "Canvas2D 図形", desc: "パス・円弧・線のアニメーション" },
    { id: 4, key: "4", label: "メッシュ", desc: "gpu.drawMesh で画像を波打たせる" },
    { id: 5, key: "5", label: "スプライト", desc: "まとめ描画で大量の四角形 (↑↓)" },
    { id: 6, key: "6", label: "CPU テクスチャ", desc: "毎フレーム書き換えるテクスチャ" },
    { id: 7, key: "7", label: "動画", desc: "MoviePlayer → GpuTexture.update" },
    { id: 8, key: "8", label: "音", desc: "Web Audio・BGM のフェード・SE" },
    { id: 9, key: "9", label: "PocketJS", desc: "PocketJS で作った UI のショーケース" },
];

// ------------------------------------------------------------
// 共通の素材
// ------------------------------------------------------------
const tex = {
    sample: gpu.loadTexture("sample.png"),
    pattern: gpu.loadTexture("test_pattern.png"),
};
const help = new Canvas2D(460, 210);
let helpDirty = true;

function drawHelp() {
    const c = help;
    c.clearRect(0, 0, c.width, c.height);
    c.fillStyle = "rgba(0,0,0,0.65)";
    c.fillRect(0, 0, c.width, c.height);
    c.fillStyle = "#ffd24d";
    c.font = "22px Noto Sans JP";
    c.fillText("jsengine デモ (GPU 版)", 14, 32);
    c.fillStyle = "#88ccff";
    c.font = "16px Noto Sans JP";
    const d = DEMOS[demo - 1];
    c.fillText("Demo " + demo + ": " + d.label + " — " + d.desc, 14, 60);
    c.fillStyle = "#ffffff";
    c.font = "15px Noto Sans JP";
    const lines = [
        "Tab: デモメニュー (PocketJS)   1..9 / [ ]: デモ切替",
        "Space: ビープ   F3: この案内を消す",
        "SDL_GPU: " + gpu.backend + "   画面 " + W + "x" + H,
        "前フレーム: 描画 " + lastStats.drawCalls + " 回 / 四角形 " + lastStats.quads + " 個",
    ];
    if (demoHelp[demo]) lines.push(demoHelp[demo]());
    for (let i = 0; i < lines.length; i++) c.fillText(lines[i], 14, 92 + i * 24);
}
const demoHelp = {};
let lastStats = { drawCalls: 0, quads: 0 };

// ------------------------------------------------------------
// Demo 1: 図形と画像
// ------------------------------------------------------------
function render1() {
    gpu.clear(0.12, 0.14, 0.2, 1);
    gpu.fillRect(60, 260, 220, 140, [0.9, 0.2, 0.2, 1]);
    gpu.fillRect(150, 320, 220, 140, 0x8033cc66);          // 0xAARRGGBB の半透明
    const modes = ["alpha", "add", "multiply", "screen", "opaque"];
    for (let i = 0; i < modes.length; i++) {
        const x = 420 + i * 150;
        gpu.fillRect(x, 260, 130, 130, [0.25, 0.45, 0.8, 1]);
        gpu.drawTexture(tex.pattern, x + 15, 275, 100, 100, { blend: modes[i], opacity: 0.8 });
        label1(modes[i], x + 65, 410);
    }
    // 部分切り出しと拡大 (sample.png は 8x8)
    gpu.drawTexture(tex.sample, 60, 500, 128, 128);
    gpu.drawTexture(tex.sample, 200, 500, 128, 128, { sx: 0, sy: 0, sw: 4, sh: 4 });
    // 回転
    const c = Math.cos(t), s = Math.sin(t);
    gpu.setMatrix(c, s, -s, c, 560, 570);
    gpu.fillRect(-70, -70, 140, 140, [1, 0.8, 0.2, 1]);
    gpu.drawTexture(tex.pattern, -50, -50, 100, 100);
    gpu.resetMatrix();
    // 切り抜き
    gpu.setClipRect(760, 480, 420, 180);
    gpu.fillRect(760, 480, 420, 180, [0.1, 0.1, 0.15, 1]);
    const off = (t * 90) % 140;
    for (let i = -1; i < 4; i++) gpu.fillRect(760 + off + i * 140, 480, 70, 180, [0.3, 0.6, 1, 1]);
    gpu.clearClipRect();
}
const labels1 = {};
function label1(text, cx, y) {
    let c = labels1[text];
    if (!c) {
        c = labels1[text] = new Canvas2D(140, 30);
        c.fillStyle = "#ffffff";
        c.font = "18px Open Sans";
        c.textAlign = "center";
        c.fillText(text, 70, 22);
    }
    gpu.drawTexture(c, cx - 70, y);
}

// ------------------------------------------------------------
// Demo 2: Canvas2D の文字
// ------------------------------------------------------------
let text2 = null;
function render2() {
    gpu.clear(0.1, 0.1, 0.12, 1);
    if (!text2) {
        const c = text2 = new Canvas2D(1200, 520);
        c.fillStyle = "#ffffff";
        c.font = "40px Open Sans";
        c.fillText("Open Sans 40px — The quick brown fox", 20, 60);
        c.font = "36px Noto Sans JP";
        c.fillText("日本語: 吾輩は猫である。名前はまだ無い。", 20, 130);
        c.font = "36px Noto Sans SC";
        c.textLocale = "zh-CN";
        c.fillText("简体中文: 你好，世界", 20, 195);
        c.textLocale = "";
        c.font = "36px NotoEmoji-Regular";
        c.fillText("😀 🎮 🚀 ✨", 20, 260);
        c.font = "24px Mono";
        c.fillStyle = "#9fe870";
        c.fillText("const gpu = 'SDL_GPU'; // RobotoMono (alias \"Mono\")", 20, 310);
        // 揃え
        c.strokeStyle = "#ff6060";
        c.beginPath(); c.moveTo(600, 340); c.lineTo(600, 500); c.stroke();
        c.font = "28px Noto Sans JP";
        c.fillStyle = "#ffd24d";
        const al = ["left", "center", "right"];
        for (let i = 0; i < 3; i++) { c.textAlign = al[i]; c.fillText("textAlign = " + al[i], 600, 380 + i * 45); }
        c.textAlign = "left";
        // 縁取り
        c.font = "48px Noto Sans JP";
        c.lineWidth = 3;
        c.strokeStyle = "#3080ff";
        c.strokeText("縁取り strokeText", 760, 470);
    }
    gpu.drawTexture(text2, 40, 200);
}

// ------------------------------------------------------------
// Demo 3: Canvas2D の図形 (毎フレーム描き直す)
// ------------------------------------------------------------
const shape3 = new Canvas2D(900, 460);
function render3() {
    gpu.clear(0.08, 0.1, 0.14, 1);
    const c = shape3;
    c.clearRect(0, 0, c.width, c.height);
    for (let i = 0; i < 12; i++) {
        const a = t * 0.8 + i * Math.PI / 6;
        c.fillStyle = "hsl(" + ((i * 30 + t * 40) % 360) + ",80%,60%)";
        c.beginPath();
        c.arc(450 + Math.cos(a) * 170, 230 + Math.sin(a) * 170, 26 + 10 * Math.sin(t * 2 + i), 0, Math.PI * 2);
        c.fill();
    }
    c.save();
    c.translate(450, 230);
    c.rotate(-t);
    c.strokeStyle = "#ffffff";
    c.lineWidth = 6;
    c.lineJoin = "round";
    c.beginPath();
    for (let k = 0; k <= 10; k++) {
        const r = k % 2 ? 50 : 110, a = k / 10 * Math.PI * 2;
        if (k === 0) c.moveTo(r * Math.cos(a), r * Math.sin(a)); else c.lineTo(r * Math.cos(a), r * Math.sin(a));
    }
    c.closePath();
    c.stroke();
    c.restore();
    gpu.drawTexture(c, (W - c.width) / 2, 220);
}

// ------------------------------------------------------------
// Demo 4: メッシュ (画像を波打たせる + 頂点色)
// ------------------------------------------------------------
const GX = 32, GY = 18;
const mesh4 = { pos: new Float32Array((GX + 1) * (GY + 1) * 2), uv: new Float32Array((GX + 1) * (GY + 1) * 2),
    col: new Uint32Array((GX + 1) * (GY + 1)), idx: [] };
for (let y = 0; y <= GY; y++) for (let x = 0; x <= GX; x++) {
    const i = y * (GX + 1) + x;
    mesh4.uv[i * 2] = x / GX; mesh4.uv[i * 2 + 1] = y / GY;
    if (x < GX && y < GY) mesh4.idx.push(i, i + 1, i + GX + 1, i + 1, i + GX + 2, i + GX + 1);
}
function render4() {
    gpu.clear(0.05, 0.06, 0.1, 1);
    const w = 800, h = 450, ox = (W - w) / 2, oy = 200;
    for (let y = 0; y <= GY; y++) for (let x = 0; x <= GX; x++) {
        const i = y * (GX + 1) + x;
        const wave = Math.sin(x * 0.4 + t * 3) * 14 + Math.cos(y * 0.5 + t * 2) * 10;
        mesh4.pos[i * 2] = ox + x / GX * w + Math.sin(y * 0.3 + t * 2) * 8;
        mesh4.pos[i * 2 + 1] = oy + y / GY * h + wave;
        const v = Math.round(180 + 75 * Math.sin(x * 0.3 + y * 0.2 + t * 2));
        mesh4.col[i] = 0xff000000 | (255 << 16) | (v << 8) | v;    // メモリ上 R,G,B,A = 0xAABBGGRR
    }
    gpu.drawMesh({ positions: mesh4.pos, uvs: mesh4.uv, colors: mesh4.col, indices: mesh4.idx, texture: tex.pattern });
}

// ------------------------------------------------------------
// Demo 5: スプライト (まとめ描画)
// ------------------------------------------------------------
let spriteCount = 2000;
const sprites = [];
function ensureSprites() {
    while (sprites.length < spriteCount) {
        sprites.push({ x: Math.random() * W, y: Math.random() * H, vx: (Math.random() - 0.5) * 300, vy: (Math.random() - 0.5) * 300,
            s: 8 + Math.random() * 20, o: 0.3 + Math.random() * 0.7 });
    }
    sprites.length = spriteCount;
}
demoHelp[5] = () => "↑↓: 数 " + spriteCount + "  (同じテクスチャなので 1 回で描ける)";
function update5(dt) {
    ensureSprites();
    const s = dt / 1000;
    for (const p of sprites) {
        p.x += p.vx * s; p.y += p.vy * s;
        if (p.x < 0 || p.x > W) p.vx = -p.vx;
        if (p.y < 0 || p.y > H) p.vy = -p.vy;
    }
}
function render5() {
    gpu.clear(0.1, 0.12, 0.1, 1);
    for (const p of sprites) gpu.drawTexture(tex.pattern, p.x - p.s / 2, p.y - p.s / 2, p.s, p.s, { opacity: p.o });
}

// ------------------------------------------------------------
// Demo 6: CPU で書き換えるテクスチャ
// ------------------------------------------------------------
const PW = 256, PH = 144;
const plasmaTex = gpu.createTexture(PW, PH);
const plasmaPix = new Uint8Array(PW * PH * 4);
function render6() {
    gpu.clear(0, 0, 0, 1);
    for (let y = 0; y < PH; y++) for (let x = 0; x < PW; x++) {
        const v = Math.sin(x * 0.06 + t * 2) + Math.sin(y * 0.08 - t * 1.5) + Math.sin((x + y) * 0.04 + t) + Math.sin(Math.hypot(x - PW / 2, y - PH / 2) * 0.1 - t * 3);
        const i = (y * PW + x) * 4;
        plasmaPix[i] = 128 + 127 * Math.sin(v * Math.PI);
        plasmaPix[i + 1] = 128 + 127 * Math.sin(v * Math.PI + 2.1);
        plasmaPix[i + 2] = 128 + 127 * Math.sin(v * Math.PI + 4.2);
        plasmaPix[i + 3] = 255;
    }
    plasmaTex.update(plasmaPix);
    gpu.drawTexture(plasmaTex, 0, 0, W, H);
}

// ------------------------------------------------------------
// Demo 7: 動画
// ------------------------------------------------------------
let movie = null, movieTex = null, movieError = "";
function enter7() {
    if (movie || movieError) return;
    if (typeof MoviePlayer === "undefined") { movieError = "MoviePlayer がありません (JSENGINE_USE_MOVIE_PLAYER=OFF)"; return; }
    if (!fs.exists("title.webm")) { movieError = "data/title.webm がありません (リリース zip には入っていません)"; return; }
    movie = new MoviePlayer("title.webm", { loop: true, volume: 0.6 });
    movie.play();
}
function leave7() { if (movie) { movie.stop(); movie = null; movieTex = null; } }
demoHelp[7] = () => movie ? "再生位置 " + movie.currentTime.toFixed(1) + " / " + movie.duration.toFixed(1) + " 秒" : movieError;
function render7() {
    gpu.clear(0, 0, 0, 1);
    if (!movie) return;
    const data = movie.data;
    if (!data || movie.width <= 0) return;
    if (!movieTex || movieTex.width !== movie.width) movieTex = gpu.createTexture(movie.width, movie.height);
    movieTex.update(data);
    const s = Math.min(W / movie.width, H / movie.height);
    gpu.drawTexture(movieTex, (W - movie.width * s) / 2, (H - movie.height * s) / 2, movie.width * s, movie.height * s);
}

// ------------------------------------------------------------
// Demo 8: 音
// ------------------------------------------------------------
const bgmGroup = audioCtx.createGroup(), seGroup = audioCtx.createGroup();
let bgm = null, bgmGain = null, bgmOn = false;
const ses = ["select", "confirm", "cancel", "fire", "pause"];
demoHelp[8] = () => "B: BGM " + (bgmOn ? "停止 (フェード)" : "再生 (フェード)") + "   1..5 ではなく Z X C V N: SE";
function toggleBgm() {
    if (!bgmOn) {
        bgm = audioCtx.createBufferSource("bgm/title.wav");
        bgm.loop = true;
        bgm.group = bgmGroup;
        bgmGain = audioCtx.createGain();
        bgmGain.gain.setValueAtTime(0, audioCtx.currentTime);
        bgmGain.gain.linearRampToValueAtTime(0.8, audioCtx.currentTime + 1.5);
        bgm.connect(bgmGain).connect(audioCtx.destination);
        bgm.start();
        bgmOn = true;
    } else {
        const b = bgm;
        bgmGain.gain.linearRampToValueAtTime(0, audioCtx.currentTime + 1.0);
        setTimeout(() => b.stop(), 1100);
        bgmOn = false;
    }
    helpDirty = true;
}
function playSe(i) {
    const s = audioCtx.createBufferSource("se/" + ses[i] + ".wav");
    s.group = seGroup;
    s.start();
    se8Flash[i] = 1;
}
const se8Flash = [0, 0, 0, 0, 0];
const se8Labels = new Canvas2D(900, 60);
function render8() {
    gpu.clear(0.08, 0.06, 0.12, 1);
    for (let i = 0; i < 5; i++) {
        se8Flash[i] = Math.max(0, se8Flash[i] - 0.03);
        const f = se8Flash[i];
        gpu.fillRect(190 + i * 180, 320, 150, 150, [0.3 + 0.7 * f, 0.3 + 0.4 * f, 0.6, 1]);
    }
    const level = bgmOn ? 0.5 + 0.5 * Math.abs(Math.sin(t * 4)) : 0.05;
    gpu.fillRect(190, 520, 870 * level, 30, [0.3, 0.9, 0.5, 1]);
    if (!se8Labels._drawn) {
        se8Labels._drawn = true;
        se8Labels.fillStyle = "#ffffff";
        se8Labels.font = "22px Noto Sans JP";
        se8Labels.textAlign = "center";
        const keys = ["Z", "X", "C", "V", "N"];
        for (let i = 0; i < 5; i++) se8Labels.fillText(keys[i] + ": " + ses[i], 75 + i * 180, 36);
    }
    gpu.drawTexture(se8Labels, 190, 260);
}

// ------------------------------------------------------------
// Demo 9: PocketJS ショーケース
// ------------------------------------------------------------
let pocket9 = null, pocketMissing = null;
function enter9() {
    if (pocket9 || !PocketApp.available) return;
    try {
        pocket9 = new PocketApp("pocket/showcase.pkb", {
            fonts: ["Noto Sans JP", "NotoEmoji-Regular"],
            onMessage(msg) {
                if (msg.type === "se") playBeep();
                if (msg.type === "volume") audioCtx.masterVolume = msg.value;
            },
        });
        pocket9.send({ host: "jsengine (GPU)", backend: "SDL_GPU " + gpu.backend });
    } catch (e) { console.error("Demo 9: " + e.message); }
}
function render9() {
    gpu.clear(0, 0, 0, 1);
    if (pocket9) { pocket9.draw(); return; }
    if (!pocketMissing) {
        pocketMissing = new Canvas2D(900, 80);
        pocketMissing.fillStyle = "#ffffff";
        pocketMissing.font = "24px Noto Sans JP";
        pocketMissing.fillText("このビルドには PocketUI がありません (JSENGINE_USE_POCKET=OFF)", 20, 48);
    }
    gpu.drawTexture(pocketMissing, 80, 320);
}

// ------------------------------------------------------------
// 切り替え・入力・ライフサイクル
// ------------------------------------------------------------
const enters = { 7: enter7, 9: enter9 };
const leaves = { 7: leave7 };

function switchDemo(n) {
    if (n < 1) n = DEMOS.length;
    if (n > DEMOS.length) n = 1;
    if (leaves[demo] && n !== demo) leaves[demo]();
    demo = n;
    if (enters[demo]) enters[demo]();
    helpDirty = true;
    console.log("Demo " + demo + ": " + DEMOS[demo - 1].label);
}

addEventListener("keydown", (e) => {
    if (PocketMenu.isOpen()) return;   // メニューを開いている間はメニューが入力を持っていく
    if (demo === 9 && pocket9) {       // PocketJS のデモは UI が矢印・決定を使う
        if (e.code === "BracketLeft") switchDemo(demo - 1);
        if (e.code === "BracketRight") switchDemo(demo + 1);
        if (e.key >= "1" && e.key <= "8") switchDemo(+e.key);
        return;
    }
    if (e.code === "Space" && !e.repeat) playBeep();
    if (e.key >= "1" && e.key <= "9") switchDemo(+e.key);
    if (e.code === "BracketLeft") switchDemo(demo - 1);
    if (e.code === "BracketRight") switchDemo(demo + 1);
    if (e.code === "F3") showHelp = !showHelp;
    if (demo === 5) {
        if (e.code === "ArrowUp") spriteCount = Math.min(50000, spriteCount * 2);
        if (e.code === "ArrowDown") spriteCount = Math.max(250, spriteCount / 2 | 0);
        helpDirty = true;
    }
    if (demo === 8) {
        if (e.code === "KeyB" && !e.repeat) toggleBgm();
        const k = ["KeyZ", "KeyX", "KeyC", "KeyV", "KeyN"].indexOf(e.code);
        if (k >= 0) playSe(k);
    }
});

loadScript("utils/pocket_app.js");
loadScript("utils/pocket_menu.js");
PocketMenu.init({
    title: "jsengine デモ (GPU 版)",
    items: DEMOS,
    current: () => demo,
    onSelect: (id) => switchDemo(id),
});

const renders = { 1: render1, 2: render2, 3: render3, 4: render4, 5: render5, 6: render6, 7: render7, 8: render8, 9: render9 };
let helpTimer = 0;

globalThis.update = function (dt) {
    t += dt / 1000;
    if (demo === 5) update5(dt);
    if (demo === 9 && pocket9) { pocket9.active = !PocketMenu.isOpen(); pocket9.update(); }
    PocketMenu.update();
    helpTimer += dt;
    if (helpTimer > 500) { helpTimer = 0; helpDirty = true; }
};

globalThis.render = function () {
    renders[demo]();
    if (showHelp && demo !== 9) {
        if (helpDirty) { lastStats = gpu.stats; drawHelp(); helpDirty = false; }
        gpu.drawTexture(help, 16, 16);
    }
    PocketMenu.render();
};

globalThis.done = function () { leave7(); };

switchDemo(demo);
console.log("GPU demo ready. Tab: demo menu (PocketJS), 1-9 / [ ] switch demos");

// REPL 確認用
globalThis.__demo = { get demo() { return demo; }, switchDemo, DEMOS };
