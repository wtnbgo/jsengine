# pocket_hello — PocketJS の最小の例

[PocketJS](https://github.com/wamsoft/pocketjs) (TSX / Solid) で書いた 640x360 の UI を、 jsengine の `PocketUI` で 2 倍に描く。
GLES 版・GPU 版とも動く (`JSENGINE_USE_POCKET=ON` のビルド。 既定で ON)。

```
build/x64-windows/Release/jsengine.exe -data samples/pocket_hello
```

- 矢印: 選ぶ、 Enter / Space: 決定、 マウス: クリック
- T (GLES 版だけ): 表示の出し方を切り替える。 `ui.draw()` で直接描く / CPU で描いた画像を `ui.texture` として貼る

ボタンを押すと UI から `{type:"press", id, count}` が届き、 `main.js` が `{type:"state", value:{title}}` を返して見出しが変わる。

`main.js` は `PocketUI` を直接使い、 入力の受け渡しをすべて自分で書いている (仕組みを見るため)。 実際に使うときは、 それを済ませてくれる
`data/utils/pocket_app.js` の `PocketApp` が楽 (例は [pocket_showcase](../pocket_showcase/README.md)・[pocket_adv](../pocket_adv/README.md))。
パッドとタッチの入力も、 このサンプルには書いていない。

UI (`ui/main.tsx`) を書き換えたら `hello.pkb` を作り直す (bun が要る。 Linux / macOS は `tools/build_pocket_ui.sh`):

```
tools/build_pocket_ui.ps1 -PocketJs <pocketjs の checkout> -Ui samples/pocket_hello/ui -Out samples/pocket_hello/hello.pkb
```

作り方の手引きは [`docs/pocketjs_guide.md`](../../docs/pocketjs_guide.md)。

REPL での確認: `globalThis.__pocket` に `ui`、 `received` (届いた行)、 `held` (`"BUTTON_DOWN"` などを足すと押したことになる)、
`mode` (`"draw"` / `"texture"`)。
