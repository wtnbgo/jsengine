# gpu_hello — GPU 版の 2D 描画 API の一巡

GPU 版 (`JSENGINE_RENDER=GPU`) で WebGL の代わりに使う `gpu` を、 1 画面で一通り使う。

```
build/x64-windows-gpu/Release/jsengine.exe -data samples/gpu_hello
```

GLES 版で起動すると、 描画の系統 (`gles`) をログに出すだけで何も描かない。

| 見られるもの | API |
| --- | --- |
| 色の矩形・半透明 | `gpu.clear` / `gpu.fillRect` |
| 画像 (部分の切り出し・拡大縮小・合成モード) | `gpu.loadTexture` / `gpu.drawTexture` |
| 回転 | `gpu.setMatrix` |
| 矩形の切り抜き | `gpu.setClipRect` |
| 文字 | `Canvas2D` に描いて `gpu.drawTexture` で重ねる |
| 毎フレーム CPU で書き換えるテクスチャ | `gpu.createTexture` + `update` |
| 頂点色つきのメッシュ | `gpu.drawMesh` |
| 小さな四角形 400 個のまとめ描画 | `gpu.stats` で描画回数が分かる |

API の詳しい説明は [`manual_gpu.js`](../../manual_gpu.js)。 画像とフォントは `../../data/` のものを借りる。
