// ============================================================
// PocketApp — PocketUI (PocketJS の UI) を動かすときの定型をまとめた小さな部品
// ============================================================
//
// loadScript("utils/pocket_app.js") で globalThis.PocketApp が使える (GLES 版・GPU 版とも)。
// PocketUI そのものの API は manual_gles.js / manual_gpu.js の PocketUI 節を参照。
//
//   const app = new PocketApp("pocket/showcase.pkb", {
//       fonts: ["Noto Sans JP", "NotoEmoji-Regular"],   // 省略時は登録済みの全フォント
//       transparent: false,                             // true で背景を塗らずに重ねる
//       rightButton: "BUTTON_CROSS",                    // 右クリックで押したことにするボタン (省略時は何もしない)
//       onMessage(msg) { ... },                         // UI から届いた 1 行 (JSON を解いたもの)
//   });
//   update(dt): app.update();     // 入力を渡して 1 フレーム進め、 UI からの行を onMessage に渡す
//   render():   app.draw();       // 画面いっぱい (縦横比を保って中央) に描く。 app.draw(x, y, scale) でも可
//   app.send({ ... });            // UI へ状態を送る ({"type":"state","value":...} に包む)
//   app.active = false;           // 入力を渡さない (メニューを上に重ねている間など)
//   app.close();
//
// 入力を PocketUI のボタンとポインタに変える:
//   キーボード: 矢印・WASD = 十字、 Enter・Space = ○、 Esc・Backspace = ×、 Q・PageUp = L、 E・PageDown = R、
//               Z = □、 X = △、 F1 = START、 F2 = SELECT
//   ゲームパッド: 十字・左スティック、 A = ○、 B = ×、 X = □、 Y = △、 LB = L、 RB = R、 Start、 Back
//   マウス: 位置と左ボタン (UI の論理座標に直して渡す)、 ホイール (ui.scroll)。 UI 側は pocket.host.config.ts の
//           features に "input.pointer" (ホイールは "input.scroll" も) を入れておくこと
//   タッチ: 最初の 1 本の指をマウスの左ボタンと同じに渡し、 離したらポインタを画面の外へ出す
//           (最後に触れたものがホバーのまま残らないように)

(function () {
    "use strict";

    const KEYMAP = {
        ArrowUp: "BUTTON_UP", ArrowDown: "BUTTON_DOWN", ArrowLeft: "BUTTON_LEFT", ArrowRight: "BUTTON_RIGHT",
        KeyW: "BUTTON_UP", KeyS: "BUTTON_DOWN", KeyA: "BUTTON_LEFT", KeyD: "BUTTON_RIGHT",
        Enter: "BUTTON_CIRCLE", Space: "BUTTON_CIRCLE", NumpadEnter: "BUTTON_CIRCLE",
        Escape: "BUTTON_CROSS", Backspace: "BUTTON_CROSS",
        KeyQ: "BUTTON_L", KeyE: "BUTTON_R", PageUp: "BUTTON_L", PageDown: "BUTTON_R",
        KeyZ: "BUTTON_SQUARE", KeyX: "BUTTON_TRIANGLE",
        F1: "BUTTON_START", F2: "BUTTON_SELECT",
    };

    // 全 PocketApp で共有する入力の状態 (リスナーは 1 回だけ登録)
    const keys = new Set();
    // presses: 左ボタン・指が押された回数 (1 フレームの間に押して離しても取りこぼさないように数える)
    // away: 指が離れて、 指している所が無い
    const mouse = { x: 0, y: 0, down: false, right: false, dx: 0, dy: 0, presses: 0, away: false };
    let finger = null;   // 追っている指 (Touch.identifier)
    function at(e) { mouse.x = e.clientX; mouse.y = e.clientY; mouse.away = false; }
    function trackedTouch(e) { return Array.from(e.changedTouches || []).find((t) => t.identifier === finger); }
    // SDL はタッチからマウスのイベントも作る。 どちらが先に届いても同じ結果になる (マウスを作らない機種ではこちらだけ)
    function touchEnd(e) {
        const t = trackedTouch(e);
        if (!t) return;
        at(t);
        finger = null;
        mouse.down = false;
        mouse.away = true;
    }
    let listening = false;
    function listen() {
        if (listening) return;
        listening = true;
        addEventListener("keydown", (e) => { if (KEYMAP[e.code]) keys.add(KEYMAP[e.code]); });
        addEventListener("keyup", (e) => { if (KEYMAP[e.code]) keys.delete(KEYMAP[e.code]); });
        addEventListener("mousemove", at);
        addEventListener("mousedown", (e) => {
            at(e);
            if (e.button === 0) { mouse.down = true; mouse.presses++; }
            if (e.button === 2) mouse.right = true;
        });
        addEventListener("mouseup", (e) => {
            if (e.button === 0) mouse.down = false;
            if (e.button === 2) mouse.right = false;
        });
        addEventListener("touchstart", (e) => {
            const t = (e.changedTouches || [])[0];
            if (finger !== null || !t) return;
            finger = t.identifier;
            at(t);
            mouse.down = true;
            mouse.presses++;
        });
        addEventListener("touchmove", (e) => { const t = trackedTouch(e); if (t) at(t); });
        addEventListener("touchend", touchEnd);
        addEventListener("touchcancel", touchEnd);
        addEventListener("wheel", (e) => { mouse.dx += e.deltaX || 0; mouse.dy += e.deltaY || 0; });
    }

    function padMask() {
        if (typeof navigator === "undefined" || !navigator.getGamepads) return 0;
        let m = 0;
        for (const p of navigator.getGamepads()) {
            if (!p) continue;
            const b = (i) => p.buttons[i] && p.buttons[i].pressed;
            const ax = p.axes[0] || 0, ay = p.axes[1] || 0;
            if (b(12) || ay < -0.5) m |= PocketUI.BUTTON_UP;
            if (b(13) || ay > 0.5) m |= PocketUI.BUTTON_DOWN;
            if (b(14) || ax < -0.5) m |= PocketUI.BUTTON_LEFT;
            if (b(15) || ax > 0.5) m |= PocketUI.BUTTON_RIGHT;
            if (b(0)) m |= PocketUI.BUTTON_CIRCLE;
            if (b(1)) m |= PocketUI.BUTTON_CROSS;
            if (b(2)) m |= PocketUI.BUTTON_SQUARE;
            if (b(3)) m |= PocketUI.BUTTON_TRIANGLE;
            if (b(4)) m |= PocketUI.BUTTON_L;
            if (b(5)) m |= PocketUI.BUTTON_R;
            if (b(9)) m |= PocketUI.BUTTON_START;
            if (b(8)) m |= PocketUI.BUTTON_SELECT;
        }
        return m;
    }

    function screenSize() {
        if (globalThis.__RENDER__ === "gpu" && typeof gpu !== "undefined") return [gpu.width, gpu.height];
        return [window.innerWidth || 1280, window.innerHeight || 720];
    }

    class PocketApp {
        static get available() { return typeof PocketUI !== "undefined"; }

        constructor(pkb, opts = {}) {
            if (typeof PocketUI === "undefined") throw new Error("PocketUI がありません (JSENGINE_USE_POCKET=OFF のビルド)");
            listen();
            const o = { transparent: !!opts.transparent };
            if (opts.fonts) o.fonts = opts.fonts;
            this.ui = new PocketUI(pkb, o);
            this.onMessage = opts.onMessage || null;
            this.active = true;
            this.received = [];          // 届いた行 (確認用に直近 50 件)
            this.extraButtons = new Set();   // REPL などから押したことにするボタン名 ("BUTTON_DOWN" など)
            this.layout = { x: 0, y: 0, scale: 1 };
            this.rightButton = opts.rightButton || null;
            this._presses = mouse.presses;   // ここまでの押下は渡し済み
            this._wasDown = false;
            this._late = false;          // 離すのを 1 フレーム待たせている
            this._x = this._y = 0;       // 前のフレームに渡した位置
        }

        get width() { return this.ui.width; }
        get height() { return this.ui.height; }

        // 画面いっぱいに収める配置 (縦横比を保って中央)
        fit() {
            const [w, h] = screenSize();
            const scale = Math.min(w / this.ui.width, h / this.ui.height);
            this.layout = { x: (w - this.ui.width * scale) / 2, y: (h - this.ui.height * scale) / 2, scale };
            return this.layout;
        }

        send(value) { this.ui.post(JSON.stringify({ type: "state", value })); }
        post(obj) { this.ui.post(JSON.stringify(obj)); }

        update() {
            if (!this.ui) return;
            const L = this.layout;
            if (this.active) {
                let mask = padMask();
                for (const k of keys) mask |= PocketUI[k];
                for (const k of this.extraButtons) mask |= PocketUI[k];
                if (mouse.right && this.rightButton) mask |= PocketUI[this.rightButton];
                this.ui.buttons = mask;
                // 前のフレームから 1 度でも押されていれば、 もう離れていても 1 フレームは押したことにする
                let down = mouse.down || mouse.presses !== this._presses;
                // 離したのと同じフレームで動いていたら、 その場所まで引っぱってから離す (離す位置は UI に届かないので)
                const late = !down && this._wasDown && !this._late && (mouse.x !== this._x || mouse.y !== this._y);
                if (late) down = true;
                this._late = late;
                this._x = mouse.x; this._y = mouse.y;
                // 指が離れたら、 離したことを同じ場所で 1 フレーム伝えてから外へ出す
                if (mouse.away && !down && !this._wasDown) this.ui.setPointer(-1, -1, false);
                else this.ui.setPointer((mouse.x - L.x) / L.scale, (mouse.y - L.y) / L.scale, down);
                this._wasDown = down;
                if (this.ui.scroll && (mouse.dx || mouse.dy)) this.ui.scroll(mouse.dx / L.scale, mouse.dy / L.scale);
            } else {
                this.ui.buttons = 0;
                this.ui.setPointer(-1, -1, false);
                this._wasDown = false;
            }
            this._presses = mouse.presses;
            mouse.dx = mouse.dy = 0;
            this.ui.tick();
            let line;
            while ((line = this.ui.receive()) !== null) {
                this.received.push(line);
                if (this.received.length > 50) this.received.shift();
                let msg = null;
                try { msg = JSON.parse(line); } catch (e) { continue; }
                if (this.onMessage) this.onMessage(msg);
            }
        }

        // 引数なしなら fit() の配置で描く
        draw(x, y, scale) {
            if (!this.ui) return false;
            if (x === undefined) { const L = this.fit(); x = L.x; y = L.y; scale = L.scale; }
            else this.layout = { x, y, scale };
            return this.ui.draw(x, y, scale);
        }

        // 押しっぱなしのキーを離したことにする (画面を切り替えた直後に決定キーが残らないように)
        static releaseAll() { keys.clear(); mouse.down = mouse.right = false; }

        close() {
            if (this.ui) this.ui.close();
            this.ui = null;
        }
    }

    globalThis.PocketApp = PocketApp;
})();
