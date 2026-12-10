// ============================================================
// PocketMenu — デモの選択メニュー (PocketJS の UI pocket/demo_menu.pkb) を重ねて出す
// ============================================================
//
// main_gles.js / main_gpu.js が共用する。 loadScript("utils/pocket_app.js") の後に読む。
//
//   PocketMenu.init({
//       title: "jsengine demos (GLES)",
//       items: [{ id: 1, key: "1", label: "三角形", desc: "WebGL の頂点色" }, ...],
//       onSelect(id) { ... },        // メニューで選んだ
//       current() { return demoMode; },
//   });
//   keydown の先頭で: if (PocketMenu.isOpen()) return;   (メニューが入力を持っていく)
//   update(dt):  PocketMenu.update();
//   render() の最後: PocketMenu.render();
//   PocketMenu.select(id) でメニューから選んだのと同じ動作 (REPL での確認用にも)。
//   Tab でメニューを開く / 閉じる (Esc・Backspace・選択でも閉じる)。 PocketUI の無いビルドでは何もしない。

(function () {
    "use strict";

    const PKB = "pocket/demo_menu.pkb";
    let app = null, opts = null, open = false, openedAt = 0;

    function ensure() {
        if (app || !opts || !globalThis.PocketApp || !PocketApp.available) return !!app;
        try {
            Canvas2D.loadFont("fonts/NotoSansJP-Regular.otf");
            Canvas2D.loadFont("fonts/NotoEmoji-Regular.ttf");
            app = new PocketApp(PKB, {
                fonts: ["Noto Sans JP", "NotoEmoji-Regular"],
                transparent: true,
                onMessage: onMessage,
            });
        } catch (e) {
            console.error("PocketMenu: " + e.message);
            opts = null;
            return false;
        }
        return true;
    }

    function onMessage(msg) {
        if (msg.type === "select") {
            close();
            if (opts.onSelect) opts.onSelect(msg.id);
        } else if (msg.type === "close") {
            close();
        }
    }

    function sendState() {
        const backend = globalThis.__RENDER__ === "gpu" && typeof gpu !== "undefined" ? "SDL_GPU (" + gpu.backend + ")" : "OpenGL ES 3.0 (WebGL 2)";
        app.send({
            open: open,
            title: opts.title,
            subtitle: backend,
            items: opts.items.map((it) => ({ id: it.id, key: it.key || "", label: it.label, desc: it.desc || "" })),
            current: opts.current ? opts.current() : null,
            serial: openedAt,     // 開くたびに変わる (UI 側はこれを見てフォーカスを今のデモに戻す)
        });
    }

    function openMenu() {
        if (!ensure()) return;
        open = true;
        openedAt++;
        PocketApp.releaseAll();
        sendState();
    }

    function close() {
        if (!open) return;
        open = false;
        PocketApp.releaseAll();
        if (app) sendState();
    }

    globalThis.PocketMenu = {
        init(o) {
            opts = o;
            addEventListener("keydown", (e) => {
                if (e.code === "Tab" && !e.repeat) { if (open) close(); else openMenu(); }
            });
        },
        get available() { return !!(globalThis.PocketApp && PocketApp.available); },
        isOpen() { return open; },
        open: openMenu,
        close,
        toggle() { if (open) close(); else openMenu(); },
        // メニューで選んだのと同じことをする (REPL からデモを切り替えるときにも使える)
        select(id) { onMessage({ type: "select", id }); },
        update() {
            if (!app) return;
            app.active = open;
            app.update();
        },
        render() {
            if (app && open) app.draw();
        },
        get app() { return app; },
    };
})();
