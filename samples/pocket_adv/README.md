# pocket_adv — PocketJS で組んだ ADV (ノベルゲーム) の画面一式

[PocketJS](https://github.com/wamsoft/pocketjs) (TSX / Solid) で書いた 1280x720 の UI を、 jsengine の `PocketUI` で動かすサンプル。
GLES 版・GPU 版とも同じコードで動く (`JSENGINE_USE_POCKET=ON` のビルド。 既定で ON)。

```
build/x64-windows/Release/jsengine.exe -data samples/pocket_adv
```

![選択肢](../../docs/images/pocketjs_adv_choice.png)

## 画面

| 画面 | 中身 | ソース |
| --- | --- | --- |
| タイトル | はじめから / つづきから / ロード / 設定 / おまけ (無効) / 終了 | `ui/title.tsx` |
| 本編 | 本文ウィンドウ (字送り)、 選択肢、 オート、 スキップ、 クイックメニュー、 ウィンドウの消去 | `ui/game.tsx` |
| 履歴 | 読んだ本文の一覧 (直近 100 行) | `ui/backlog.tsx` |
| セーブ / ロード | 6 枠 x 3 ページ。 上書きとロードは確認する | `ui/file.tsx` |
| 設定 | テキスト (見本つき) / サウンド / システム | `ui/config.tsx` |
| 共通 | 確認ダイアログ、 トースト、 画面下のヘルプ帯 | `ui/main.tsx`・`ui/parts.tsx` |

## 操作

どの操作も、 パッド・キーボード・マウス・タッチのどれでもできる。

| 操作 | キーボード | パッド | マウス・タッチ |
| --- | --- | --- | --- |
| 選ぶ | 矢印・WASD (押しっぱなしで動き続ける) | 十字・左スティック | 乗せる (マウス) |
| 決定・本文を送る | Enter・Space | A | クリック・タップ |
| 戻る。 本編では選択を外す・ウィンドウを消す / 出す | Esc・Backspace | B | 右クリック・「もどる」 |
| 値を変える | ← → | 左右 | 帯を押す・引っぱる、 項目を押す |
| タブ・ページを変える | Q・E | LB・RB | 見出し・番号を押す |
| 本編から設定 / 履歴 | X / Z | Y / X | クイックメニュー (履歴はホイール上でも) |
| 履歴を動かす | ↑ ↓ | 上下 | ホイール・ドラッグ |

選択肢が出ている間は、 ↓ でクイックメニューへ移り、 戻るで選択肢に戻る。

## 役割の分担

UI は表示と操作の通知だけをする。 物語の進行・場面の絵・音・保存は `main.js` が持つ。 UI は背景を塗らずに重ねる (`transparent: true`) ので、
場面は `main.js` が下に描く。 取り決めの型は `ui/state.ts` の `HostState` と `Command`。

- jsengine → UI (変わるたびにまるごと送る): `hasSave`、 `line` (今の行。 `seq` が変わったら新しい行)、 `choices`、 `bg`、 `log` (履歴)、
  `slots` (セーブ枠)、 `settings`、 `event` (トーストなど一回きりの知らせ)
- UI → jsengine: `start` / `continue` / `advance` / `choose` (index) / `save`・`load` (slot) / `qsave` / `qload` /
  `setting` (key, value) / `se` (kind) / `screen` (name) / `title` / `quit`

設定とセーブは localStorage の `pocket_adv:settings` と `pocket_adv:slots` に残る。

自分のゲームに使うときは、 まず `main.js` の `SCRIPT` (台本) と場面の絵を差し替える。 台本の 1 項目は次のどれか:

```js
{ bg: "roof", scene: "屋上" }                     // 場面を変える (絵は SCENES、 scene はセーブ枠に出る名前)
{ name: "葵", text: "「……」" }                    // 1 行 (地の文は name を空に)
{ choice: ["行く", "戻る"], jump: ["a", "b"] }    // 選択肢と行き先のラベル
{ label: "a" }  { jump: "end" }  { end: true }    // ラベル / 移動 / タイトルへ戻る
```

## 決まっていること・無いもの

- BGM・ボイスの音は無い (設定の値だけ持つ)。 「画面モード」と「終了」は通知が届くだけで、 実際には切り替えない・終わらない
- 2 本指の操作は無い。 履歴のスクロールバーのつまみは直接つかめない

## ファイル

- `main.js` — jsengine 側 (フォントと効果音は `../../data/` のもの、 入力は `data/utils/pocket_app.js` の `PocketApp`)
- `adv.pkb` — ビルドした UI
- `ui/state.ts` — ホストとの取り決め、 画面の重なり、 ヘルプ帯・確認ダイアログの状態
- `ui/nav.ts` — 十字キーの移動・ホバー・スライダー。 画面に依らないので、 ほかの UI に写して使える
- `ui/pocket.host.config.ts` — ホスト契約 (`pocket/host_hd/pocket.host.json`、 1280x720)

UI を書き換えたら作り直す (bun が要る。 Linux / macOS は `tools/build_pocket_ui.sh`):

```
tools/build_pocket_ui.ps1 -PocketJs <pocketjs の checkout> -Ui samples/pocket_adv/ui -Out samples/pocket_adv/adv.pkb
```

画面の作り方は [`docs/pocketjs_guide.md`](../../docs/pocketjs_guide.md)。

## REPL での確認

`globalThis.__adv` に `app` (PocketApp)、 `game`、 `settings`、 `slots`、 `log` (UI から届いたもの)、 `screen` (今の画面)。
