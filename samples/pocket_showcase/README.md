# pocket_showcase — PocketJS ショーケース

[PocketJS](https://github.com/wamsoft/pocketjs) で書いた凝った UI を jsengine の `PocketUI` で動かすサンプル。
GLES 版・GPU 版とも同じコードで動く (`JSENGINE_USE_POCKET=ON` のビルド。 既定で ON)。

```
build/x64-windows/Release/jsengine.exe -data samples/pocket_showcase
```

同じ UI は `data/main.js` のデモ一覧からも開ける (GLES 版 Demo 14 / GPU 版 Demo 9、 Tab のメニューの「PocketJS」)。

## 画面

| タブ | 中身 | 使っている機能 |
| --- | --- | --- |
| ホーム | グラデーションの見出し、 回るスピナー、 通知トースト、 確認ダイアログ | `bg-gradient-to-r`、 `arc-*` + `animate-spin`、 `animate()`、 `after()`、 `Modal` |
| ステータス | 円弧のレベルゲージ、 伸び縮みするステータスバー、 レベルアップ | `animate(node, "arcSweep" / "width", …)` |
| 設定 | スライダー 2 本、 3 択、 スイッチ 2 つ、 初期化の確認 | `FocusGrid columns={1}` + 行ごとの `ActionHandler` (← →) |
| 図鑑 | 4x2 のタイル、 選ぶと詳細のダイアログ | `FocusGrid columns={4}`、 `focus:` |

## 操作

- L / R (Q・E、 PageUp・PageDown、 パッドの LB・RB): タブ切り替え。 タブの見出しはクリックでも
- 矢印 / 十字: フォーカス移動、 Enter / Space: 決定、 Esc / Backspace: 戻る、 マウス: クリック
- 設定タブのスライダーと 3 択: その行にフォーカスを置いて ← →

## jsengine とのやりとり

- jsengine → UI: `{ host, backend }` (見出しに出す動作環境)
- UI → jsengine: `{type:"se"}` (効果音)、 `{type:"volume", value}` (マスター音量 0..1)、
  `{type:"setting", key, value}`、 `{type:"action", id}`

`main.js` は `data/utils/pocket_app.js` の `PocketApp` を使い、 入力の割り当て・画面への収め方・行の受け取りを任せている。

## ファイル

- `main.js` — jsengine 側 (`.pkb`・フォント・効果音・`pocket_app.js` は `../../data/` のものを借りる)
- `ui/main.tsx` — UI (TSX / Solid)
- `ui/pocket.host.config.ts` — ホスト契約 (`pocket/host/pocket.host.json`、 640x360) と出力名
- `ui/package.json` — solid-js の版

UI を書き換えたら作り直す (bun が要る):

```
tools/build_pocket_ui.ps1 -PocketJs <pocketjs の checkout> -Ui samples/pocket_showcase/ui -Out data/pocket/showcase.pkb
```

画面の作り方は [`docs/pocketjs_guide.md`](../../docs/pocketjs_guide.md)。

## REPL での確認

`globalThis.__showcase` に `app` (PocketApp) と `log` (UI から届いたもの)。
`__showcase.app.extraButtons.add("BUTTON_R")` でキーを押したことにできる (離すのは `delete`)。
