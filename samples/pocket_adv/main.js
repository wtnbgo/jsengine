// ============================================================
// PocketJS の ADV 画面一式 (PocketUI、 1280x720)
// ============================================================
//
// ui/ で組んだ ADV の画面 (タイトル・本編・選択肢・履歴・セーブ/ロード・設定・確認ダイアログ) を動かす
// ホスト側。 画面の見た目と操作は UI (.pkb) が持ち、 ここは «ゲーム本体» の役:
//   - 物語を 1 行ずつ進め、 今の行・選択肢・履歴を UI へ送る (小さな台本 SCRIPT)
//   - 場面の背景を描く (UI は transparent で、 本編の画面は地を塗らずにこの上に重なる)
//   - セーブ枠と設定を localStorage に残す、 効果音・音量
// GLES 版・GPU 版とも同じコードで動く。
//
// 起動 (リポジトリルートから):
//   build/x64-windows/Release/jsengine.exe -data samples/pocket_adv
// UI を書き換えたら作り直す:
//   tools/build_pocket_ui.ps1 -PocketJs <pocketjs の checkout> -Ui samples/pocket_adv/ui -Out samples/pocket_adv/adv.pkb
// UI は 1280x720 のホスト契約 (pocket/host_hd) で作ってあり、 PocketUI は .pkb に合う契約を自分で選ぶ。
// フォント・効果音・入力の部品 (utils/pocket_app.js) は data/ のものを借りる。

const DATA = "../../data/";
loadScript(DATA + "utils/pocket_app.js");

// ------------------------------------------------------------
// 台本 (bg: 場面を変える / name・text: 1 行 / choice: 選択肢 → jump 先 / label・jump / end)
// ------------------------------------------------------------
const SCRIPT = [
    { bg: "school", scene: "夜の校舎" },
    { name: "", text: "　夜の校舎は、昼とはまるで別の生きもののように見えた。" },
    { name: "", text: "　窓の外で雲が動くたび、廊下に落ちた月の光がゆっくりと形を変える。" },
    { name: "葵", text: "「……ねえ。ほんとうに、ここでいいの？」" },
    { name: "湊", text: "「忘れ物を取りに来ただけだって。すぐ終わるよ」" },
    { name: "葵", text: "「そういうことじゃなくて。わたしが訊いてるのは――」" },
    { name: "", text: "　言いかけて、葵は口をつぐんだ。廊下の奥で、何かが軋む音がした。" },
    { name: "湊", text: "「聞こえた？」" },
    { name: "葵", text: "「……うん。上のほうから」" },
    { choice: ["屋上へ行ってみる", "教室に戻る", "その場で待つ"], jump: ["roof", "class", "wait"] },

    { label: "roof" },
    { bg: "roof", scene: "屋上" },
    { name: "", text: "　重い扉を押し開けると、冷たい風が二人の髪をさらっていった。" },
    { name: "葵", text: "「わあ……。街の灯り、こんなに見えるんだ」" },
    { name: "湊", text: "「音の正体は、これか。扉の蝶番が風で鳴ってたんだな」" },
    { jump: "end" },

    { label: "class" },
    { name: "", text: "　教室に戻ると、机の上に見覚えのないノートが一冊置かれていた。" },
    { name: "湊", text: "「……誰のだろう。名前は書いてないな」" },
    { name: "葵", text: "「明日、先生に届けておこうよ」" },
    { jump: "end" },

    { label: "wait" },
    { name: "", text: "　息をひそめて待つ。けれど、音はそれきり二度と聞こえなかった。" },
    { name: "葵", text: "「気のせい、だったのかな」" },
    { name: "湊", text: "「たぶんね。……帰ろうか」" },

    { label: "end" },
    { name: "", text: "　月はいつの間にか高く昇り、校舎の影を短くしていた。" },
    { name: "", text: "（このサンプルの物語はここまでです。次へ進むとタイトルに戻ります）" },
    { end: true },
];
const LABELS = {};
SCRIPT.forEach((c, i) => { if (c.label) LABELS[c.label] = i; });

// ------------------------------------------------------------
// 設定・セーブ (localStorage)
// ------------------------------------------------------------
const SLOT_COUNT = 18, QSLOT = 18;   // 0..17 が枠、 18 がクイックセーブ (UI の state.ts と同じ)
const DEFAULT_SETTINGS = {
    textSpeed: 60, autoWait: 40, winAlpha: 80, skipUnread: false,
    master: 80, bgm: 70, se: 80, voice: 90, mute: false, screenMode: 0,
};
function loadJson(key, def) {
    try { const s = localStorage.getItem(key); return s ? JSON.parse(s) : def; } catch (e) { return def; }
}
const settings = Object.assign({}, DEFAULT_SETTINGS, loadJson("pocket_adv:settings", {}));
const slots = loadJson("pocket_adv:slots", []);
while (slots.length <= QSLOT) slots.push(null);
function saveSettings() { localStorage.setItem("pocket_adv:settings", JSON.stringify(settings)); }
function saveSlots() { localStorage.setItem("pocket_adv:slots", JSON.stringify(slots)); }

// ------------------------------------------------------------
// 音
// ------------------------------------------------------------
const audioCtx = new AudioContext();
function applyVolume() { audioCtx.masterVolume = settings.mute ? 0 : settings.master / 100; }
applyVolume();
function sound(kind) {
    const b = audioCtx.createBufferSource(DATA + "beep.wav");
    b.volume = (settings.se / 100) * (kind === "move" ? 0.25 : kind === "cancel" ? 0.3 : 0.45);
    b.start();
}

// ------------------------------------------------------------
// 物語の進行
// ------------------------------------------------------------
const game = {
    pos: 0,          // SCRIPT の次に読む位置
    bg: "school", scene: "",
    line: { seq: 0, name: "", text: "" },
    choices: null, jump: null,
    log: [],         // { name, text }
};
let screen = "title";
let eventSeq = 0, event = null;
function notify(kind, text) { event = { seq: ++eventSeq, kind, text }; }

// 次の行 (か選択肢) まで台本を進める
function run() {
    for (;;) {
        const c = SCRIPT[game.pos++];
        if (!c || c.end) { notify("title"); screen = "title"; return; }
        if (c.bg) { game.bg = c.bg; game.scene = c.scene; continue; }
        if (c.label !== undefined) continue;
        if (c.choice) { game.choices = c.choice; game.jump = c.jump; return; }
        if (c.jump) { game.pos = LABELS[c.jump]; continue; }
        game.line = { seq: game.line.seq + 1, name: c.name, text: c.text };
        game.log.push({ name: c.name, text: c.text });
        if (game.log.length > 100) game.log.shift();
        return;
    }
}
function newGame() {
    game.pos = 0; game.bg = "school"; game.scene = ""; game.choices = null; game.jump = null; game.log = [];
    run();
}

function now() {
    const d = new Date(), p = (n) => String(n).padStart(2, "0");
    return d.getFullYear() + "/" + p(d.getMonth() + 1) + "/" + p(d.getDate()) + " " + p(d.getHours()) + ":" + p(d.getMinutes());
}
function excerpt(t, n) {
    const c = [...t.replace(/^[　\s]+/, "")];
    return c.length > n ? c.slice(0, n).join("") + "…" : c.join("");
}
function snapshot() {
    // 選択肢を出しているときは、 その手前の行から再開する (pos は選択肢の次を指しているので 1 つ戻す)
    return {
        date: now(), time: Date.now(), scene: game.scene, bg: game.bg,
        text: excerpt(game.line.text, 21),
        game: { pos: game.choices ? game.pos - 1 : game.pos, bg: game.bg, scene: game.scene, line: game.line, choices: game.choices, jump: game.jump, log: game.log.slice(-60) },
    };
}
function restore(s) {
    const g = s.game;
    game.pos = g.pos; game.bg = g.bg; game.scene = g.scene; game.log = g.log.slice();
    game.choices = g.choices; game.jump = g.jump;
    game.line = { seq: game.line.seq + 1, name: g.line.name, text: g.line.text };   // seq を進めて字送りをやり直させる
    if (game.choices) game.pos++;
}
function newest() {
    let best = -1;
    slots.forEach((s, i) => { if (s && (best < 0 || s.time > slots[best].time)) best = i; });
    return best;
}

// UI へ送る state (枠は表示に要るものだけ)
function sendState() {
    if (!app) return;
    app.send({
        hasSave: newest() >= 0,
        line: game.line, choices: game.choices, bg: game.bg, log: game.log,
        slots: slots.slice(0, SLOT_COUNT).map((s) => (s ? { date: s.date, scene: s.scene, bg: s.bg, text: s.text } : null)),
        settings,
        event,
    });
}

function onMessage(msg) {
    log.push(msg);
    if (log.length > 50) log.shift();
    switch (msg.type) {
        case "se": sound(msg.kind); return;   // state は変わらない
        case "screen": screen = msg.name; return;
        case "start": newGame(); break;
        case "continue": { const i = newest(); if (i >= 0) restore(slots[i]); else newGame(); break; }
        case "advance": if (!game.choices) run(); break;
        case "choose":
            if (game.choices) { game.pos = LABELS[game.jump[msg.index]]; game.choices = null; game.jump = null; run(); }
            break;
        case "save": slots[msg.slot] = snapshot(); saveSlots(); notify("toast", "No." + (msg.slot + 1) + " にセーブしました"); break;
        case "load": if (slots[msg.slot]) restore(slots[msg.slot]); break;
        case "qsave": slots[QSLOT] = snapshot(); saveSlots(); notify("toast", "クイックセーブしました"); sound("ok"); break;
        case "qload":
            if (slots[QSLOT]) { restore(slots[QSLOT]); notify("toast", "クイックロードしました"); }
            else notify("toast", "クイックセーブがありません");
            break;
        case "setting":
            settings[msg.key] = msg.value;
            saveSettings();
            if (msg.key === "master" || msg.key === "mute") applyVolume();
            if (msg.key === "se") sound("ok");   // 大きさを聞かせる
            if (msg.key === "screenMode") console.log("screenMode = " + msg.value + " (このサンプルでは切り替えない)");
            break;
        case "title": screen = "title"; break;
        case "quit": notify("toast", "サンプルなので終了しません (ウィンドウを閉じてください)"); break;
    }
    sendState();
}

// ------------------------------------------------------------
// 場面の背景 (Canvas2D で一度だけ描いておく。 グラデーションは帯を重ねて作る)
// ------------------------------------------------------------
function bands(ctx, y0, y1, c0, c1, step) {
    for (let y = y0; y < y1; y += step) {
        const t = (y - y0) / (y1 - y0);
        const c = c0.map((v, i) => Math.round(v + (c1[i] - v) * t));
        ctx.fillStyle = "rgb(" + c[0] + "," + c[1] + "," + c[2] + ")";
        ctx.fillRect(0, y, 1280, step + 1);
    }
}
function stars(ctx, n, h, seed) {
    let s = seed;
    const rnd = () => ((s = (s * 1103515245 + 12345) & 0x7fffffff) / 0x7fffffff);
    for (let i = 0; i < n; i++) {
        ctx.fillStyle = "rgba(255,255,255," + (0.3 + rnd() * 0.7).toFixed(2) + ")";
        const r = rnd() < 0.15 ? 2 : 1;
        ctx.fillRect(Math.floor(rnd() * 1280), Math.floor(rnd() * h), r, r);
    }
}
function moon(ctx, x, y, r) {
    ctx.fillStyle = "rgba(236,232,206,0.12)";
    ctx.beginPath(); ctx.arc(x, y, r * 1.8, 0, Math.PI * 2); ctx.fill();
    ctx.fillStyle = "#ece8ce";
    ctx.beginPath(); ctx.arc(x, y, r, 0, Math.PI * 2); ctx.fill();
}
function drawSchool() {
    const c = new Canvas2D(1280, 720);
    bands(c, 0, 720, [16, 20, 44], [40, 44, 80], 8);
    stars(c, 120, 300, 7);
    moon(c, 1040, 120, 46);
    // 校舎 (窓に月明かり)
    c.fillStyle = "#11121e"; c.fillRect(80, 250, 1120, 470);
    c.fillStyle = "#171a2a"; c.fillRect(520, 190, 240, 80);
    for (let row = 0; row < 4; row++) {
        for (let col = 0; col < 12; col++) {
            const lit = (row * 7 + col * 3) % 11 === 0;
            c.fillStyle = lit ? "#c8b878" : "#232842";
            c.fillRect(120 + col * 90, 290 + row * 100, 56, 64);
        }
    }
    c.fillStyle = "#0a0a12"; c.fillRect(0, 640, 1280, 80);
    return c;
}
function drawRoof() {
    const c = new Canvas2D(1280, 720);
    bands(c, 0, 720, [26, 20, 52], [118, 72, 104], 8);
    stars(c, 160, 360, 3);
    moon(c, 260, 140, 54);
    // 街の灯り
    let s = 11;
    const rnd = () => ((s = (s * 1103515245 + 12345) & 0x7fffffff) / 0x7fffffff);
    c.fillStyle = "#1a1426"; c.fillRect(0, 430, 1280, 290);
    for (let i = 0; i < 260; i++) {
        c.fillStyle = rnd() < 0.5 ? "rgba(255,214,140,0.85)" : "rgba(160,200,255,0.7)";
        c.fillRect(Math.floor(rnd() * 1280), 440 + Math.floor(rnd() * 120), 3, 2);
    }
    // フェンス
    c.fillStyle = "#0c0a12"; c.fillRect(0, 560, 1280, 160);
    c.fillStyle = "#2a2436";
    c.fillRect(0, 470, 1280, 6);
    for (let x = 0; x < 1280; x += 64) c.fillRect(x, 470, 4, 100);
    return c;
}
const SCENES = { school: drawSchool(), roof: drawRoof() };

// GLES 版: Canvas2D のテクスチャを画面いっぱいに貼る小さなシェーダー
let blit = null;
function initBlit() {
    const vs = "#version 300 es\nlayout(location=0) in vec2 p; out vec2 uv; void main(){ uv = vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5); gl_Position = vec4(p, 0.0, 1.0); }";
    const fs = "#version 300 es\nprecision mediump float; in vec2 uv; uniform sampler2D t; out vec4 o; void main(){ o = texture(t, uv); }";
    const sh = (type, src) => { const s = gl.createShader(type); gl.shaderSource(s, src); gl.compileShader(s); return s; };
    const prog = gl.createProgram();
    gl.attachShader(prog, sh(gl.VERTEX_SHADER, vs));
    gl.attachShader(prog, sh(gl.FRAGMENT_SHADER, fs));
    gl.linkProgram(prog);
    const vao = gl.createVertexArray();
    gl.bindVertexArray(vao);
    const buf = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, buf);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 1, -1, -1, 1, 1, 1]), gl.STATIC_DRAW);
    gl.enableVertexAttribArray(0);
    gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
    gl.bindVertexArray(null);
    blit = { prog, vao };
}
function drawScene(c) {
    if (__RENDER__ === "gpu") { gpu.drawTexture(c, 0, 0); return; }
    if (!blit) initBlit();
    gl.disable(gl.BLEND);
    gl.useProgram(blit.prog);
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, c.texture);
    gl.bindVertexArray(blit.vao);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
    gl.bindVertexArray(null);
}

// ------------------------------------------------------------
// PocketUI
// ------------------------------------------------------------
let app = null;
let message = "";
const log = [];   // UI から届いたもの (REPL での確認用)

if (!PocketApp.available) {
    message = "このビルドには PocketUI がありません (JSENGINE_USE_POCKET=ON でビルド)";
    console.log(message);
} else {
    Canvas2D.loadFont(DATA + "fonts/NotoSansJP-Regular.otf");
    app = new PocketApp("adv.pkb", { fonts: ["Noto Sans JP"], transparent: true, rightButton: "BUTTON_CROSS", onMessage });
    sendState();
}

globalThis.__adv = { get app() { return app; }, game, settings, slots, log, get screen() { return screen; } };   // REPL での確認用

globalThis.update = function (dt) {
    if (app) app.update();
};

globalThis.render = function () {
    if (__RENDER__ === "gpu") gpu.clear(0.02, 0.02, 0.04, 1);
    else { gl.clearColor(0.02, 0.02, 0.04, 1); gl.clear(gl.COLOR_BUFFER_BIT); }
    // 本編とその上に重ねる画面 (履歴などは地を塗るので見えない) の下に場面を描く
    if (screen !== "title") drawScene(SCENES[game.bg] || SCENES.school);
    if (app) app.draw();
    else if (message) console.log(message), (message = "");
};
