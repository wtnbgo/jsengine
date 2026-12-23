# PocketJS で画面 (UI) を作る

jsengine で PocketJS の UI を動かすための手引き。 PocketJS 本家の資料 (docs/ とサイトの解説) を、
jsengine で使う範囲に絞ってまとめたもの。 細かい仕様は末尾の「本家資料」を参照。

以下 `<pocketjs>` は PocketJS の checkout (文字計測の口を足した fork、 https://github.com/wamsoft/pocketjs の
`krkrz-text-provider` ブランチ)、 `<name>` は自分のサンプル名を表す。

## 1. 全体像

UI は **TSX + Solid** で書き、 `pocket compile` で 1 つのパッケージ (`.pkb`: スクリプト・スタイル表・画像をまとめたもの)
にする。 jsengine 側は `new PocketUI("xxx.pkb")` で読み込み、 毎フレーム入力を渡して `tick()` し、 `draw()` で描く。
UI のレイアウト (flexbox)・スタイル・アニメーションは PocketJS のコア (Rust) が持ち、 描画命令の列を作る。
jsengine は kzpocket 経由でその命令列を GPU 版なら SDL_GPU、 GLES 版なら GL (または CPU のラスタ → テクスチャ) で描く。
文字の計測・折り返し・描画は jsengine のフォント登録 (glyphware) が受け持つので、 日本語や絵文字は登録したフォントで出る。
UI とゲーム本体 (main.js) のやりとりは JSON 1 行ずつのメッセージだけ。

```
ui/main.tsx ──pocket compile──▶ xxx.pkb ──PocketUI──▶ tick / draw (jsengine)
                                   ▲  ui.post(JSON) / ui.receive() で main.js とやりとり
```

## 2. 準備

要るもの:

- `JSENGINE_USE_POCKET=ON` でビルドした jsengine (README の「PocketJS UI」参照)。 `typeof PocketUI === "function"` なら使える
- [bun](https://bun.sh/)
- `<pocketjs>` の checkout (一度 `bun install` しておく)。 npm 版の `@pocketjs/framework` は文字計測の口を持たないので使わない

サンプルのフォルダ構成 (`samples/pocket_hello/` と同じ形):

```
samples/<name>/
  main.js                  jsengine 側 (PocketUI を作って動かす)
  <name>.pkb               ビルドした UI (コミットする)
  ui/
    package.json
    pocket.host.config.ts
    main.tsx               UI の入口
```

`ui/package.json` は solid-js だけを依存に書く (`@pocketjs/framework` はビルドスクリプトが checkout への
junction を `node_modules` に作る)。 solid-js の版は `<pocketjs>` の package.json と合わせる。

```json
{
  "name": "jsengine-<name>-ui",
  "private": true,
  "dependencies": { "solid-js": "1.9.14" }
}
```

`ui/pocket.host.config.ts` はアプリの宣言。 `host` は jsengine のホスト契約を相対パスで指す。 契約は 2 つ:
`pocket/host/pocket.host.json` (id `jsengine`、 640x360) と `pocket/host_hd/pocket.host.json` (id `jsengine-hd`、
1280x720)。 どちらも 60Hz、 入力はボタン・カーソル・ポインタ・ホイール。 `PocketUI` は .pkb を順に両方の契約で
起こしてみて、 合う方を使う (JS 側で選ぶものは無い。 640x360 は 2 倍、 1280x720 は等倍で画面いっぱいになる)。

```ts
import { defineHostConfig } from "@pocketjs/framework/host-config";

export default defineHostConfig({
  host: "../../../pocket/host/pocket.host.json",
  app: {
    id: "jsengine.pocket.<name>",   // 逆ドメイン形式 (小文字)
    title: "<name>",
    version: "0.1.0",
    entry: "main.tsx",              // 設定ファイルからの相対
    output: "<name>",               // 出力名 (小文字・数字・ハイフン)。 dist/<name>.pkb になる
    framework: "solid",
    viewport: { fixed: { logical: [640, 360], presentation: "native" } },
    features: ["text.glyphs.baked", "input.buttons", "input.pointer", "input.scroll"],
  },
});
```

- `viewport` はホスト契約にある大きさでないと通らない (`pocket/host` なら 640x360、 `pocket/host_hd` なら 1280x720)。
  1280x720 で作る例は `samples/pocket_adv/ui/pocket.host.config.ts`
- `features` は使う機能の宣言。 コンパイル時に固定され、 `hasFeature("…")` (`@pocketjs/framework/platform`) が定数になる。
  使えるのはホスト契約 (`pocket.host.json`) の capabilities にあるものだけ。 マウス・タッチを受けるなら `input.pointer`、
  ホイールは `input.scroll` を入れる (指も `input.pointer` で届く。 `input.touch` は無い)。
- アニメーションの keyframes を使うときは `app.theme` も書く (7 章)。

## 3. 最小の画面

`ui/main.tsx`:

```tsx
import { createSignal } from "solid-js";
import { mount } from "@pocketjs/framework/solid";
import { Text, View } from "@pocketjs/framework/solid/components";

function App() {
  const [count, setCount] = createSignal(0);
  return (
    <View class="w-full h-full flex-col items-center justify-center gap-3 bg-slate-900">
      <Text class="text-xl text-white font-bold">こんにちは</Text>
      <View class="px-4 py-2 rounded-xl bg-blue-600 focus:bg-orange-500 transition duration-150"
            focusable onPress={() => setCount(count() + 1)}>
        <Text class="text-base text-white">押した回数: {count()}</Text>
      </View>
    </View>
  );
}

mount(() => <App />);
```

`main.js` (jsengine 側。 pocket_hello から最小限を抜いたもの):

```js
Canvas2D.loadFont("../../data/fonts/NotoSansJP-Regular.otf");   // 先にフォントを登録する
const ui = new PocketUI("<name>.pkb");                             // fonts 省略 = 登録済み全部を登録順に
const SCALE = 2;                                                   // 640x360 → 1280x720

const KEYMAP = { ArrowUp: "BUTTON_UP", ArrowDown: "BUTTON_DOWN", ArrowLeft: "BUTTON_LEFT",
                 ArrowRight: "BUTTON_RIGHT", Enter: "BUTTON_CIRCLE", Escape: "BUTTON_CROSS" };
const held = new Set();
addEventListener("keydown", (e) => { if (KEYMAP[e.code]) held.add(KEYMAP[e.code]); });
addEventListener("keyup", (e) => { if (KEYMAP[e.code]) held.delete(KEYMAP[e.code]); });
let mx = 0, my = 0, down = false;
addEventListener("mousemove", (e) => { mx = e.clientX; my = e.clientY; });
addEventListener("mousedown", (e) => { if (e.button === 0) down = true; });
addEventListener("mouseup", (e) => { if (e.button === 0) down = false; });

globalThis.update = function (dt) {
    let mask = 0;
    for (const name of held) mask |= PocketUI[name];
    ui.buttons = mask;                              // 押されているボタン (ビットの和)
    ui.setPointer(mx / SCALE, my / SCALE, down);    // UI の論理座標で
    ui.tick();                                      // 1 フレーム進める
    let line;
    while ((line = ui.receive()) !== null) console.log("from UI: " + line);
};
globalThis.render = function () {
    if (__RENDER__ === "gpu") gpu.clear(0, 0, 0, 1);
    else { gl.clearColor(0, 0, 0, 1); gl.clear(gl.COLOR_BUFFER_BIT); }
    ui.draw(0, 0, SCALE);                           // 拡大しても文字はにじまない
};
```

`PocketUI` の API (`texture` / `data` で CPU ラスタを WebGL テクスチャとして使う形など) は `manual.js` の PocketUI 節を参照。

## 4. レイアウトとスタイル

スタイルは **ビルド時に解決される Tailwind のサブセット**。 実行時に CSS を解釈する仕組みは無い。
コンパイラはソース中の文字列リテラルを全部見て、 **すべての語が対応ユーティリティならスタイル**、 1 語でも違えば
ただの文字列として扱う (`class` 属性で通らなかった語はビルド時に警告が出る)。

レイアウト (flexbox、 taffy):

| 種類 | 使えるもの |
| --- | --- |
| 方向・折り返し | `flex` `flex-row` `flex-col` `flex-wrap` |
| 伸縮 | `flex-1` `grow` `grow-0` `shrink-0` `basis-N` `gap-N` |
| 揃え | `justify-start/center/end/between/around`、 `items-start/center/end/stretch` (これで全部。 evenly / baseline は無い) |
| 大きさ | `w-N` `h-N` `w-full` `h-full` `min-w-N` `min-h-N` `max-w-N` `max-h-N` (割合は `-full` だけ) |
| 余白 | `p-N` `px-N` `py-N` `pt/pr/pb/pl-N`、 `m-N` `mx-N` `my-N` `mt/mr/mb/ml-N` |
| 配置 | `absolute` `relative` `inset-N` `top/right/bottom/left-N` `z-N` `hidden` |
| 切り抜き | `overflow-hidden` (子を自分の箱で切る) |

単位: 数値は Tailwind と同じく **N × 4 px** (`p-2` = 8px、 `p-2.5` = 10px)。 `w-[123]` / `w-[123px]` で px 直接指定
(角括弧の中だけ負の値可: `top-[-10]`。 `-mt-2` のような書き方は不可)。 px は UI の論理座標 (640x360 基準)。

見た目:

| 種類 | 使えるもの |
| --- | --- |
| 色 | `bg-` `text-` `border-` `from-` `via-` `to-` に Tailwind v3 標準パレット (`slate-900` など 19 系統 × 50〜950)、 `white` `black` `transparent`、 任意色 `bg-[#8899aa]` `bg-[#00000080]` (末尾 2 桁はアルファ) |
| グラデーション | `bg-gradient-to-t/b/l/r` + `from-*` (`via-*`) `to-*` (上下左右の 4 方向だけ) |
| 角丸 | `rounded` (4) `rounded-sm/md/lg/xl` (2/6/8/12) `rounded-[N]`。 `rounded-full` は同じリテラルに `w-N h-N` が要る (半径をビルド時に決めるため) |
| 枠線 | `border` (1px) `border-2/4/8` `border-[N]`、 `border-{色}` は幅 1px も付く |
| その他 | `opacity-N` (0〜100) `shadow` `shadow-md` `shadow-lg` |
| 文字 | `text-2xs/xs/sm/base/lg/xl/2xl/4xl/5xl` (10/12/14/16/18/20/24/36/54 px)、 `font-bold` `text-left/center/right` `leading-N` `tracking-wide`、 `text-wrap` (箱の幅で折り返す。 既定は `\n` でだけ改行) |
| 変形 | `translate-x/y-N` `scale-N` (`scale-105` = 1.05) `rotate-N` `origin-*` (レイアウトをやり直さないのでアニメーション向き) |
| 状態 | `focus:` (フォーカス中) `active:` (押している間) を任意のユーティリティに付けられる |

文字サイズ・装飾は `<Text>` 自身に付ける (親から文字スタイルを受け継ぐ)。 文字サイズは上の表の値だけ
(それ以外は `app.fonts.slots` での宣言が要る)。

**動的なスタイル** (class を実行時に組み立てることはできない):

1. 完全なリテラル同士の三項演算子: `class={on() ? "p-2 bg-red-500" : "p-2 bg-slate-700"}` (切り替えで transition も効く)
2. `style={{ width: w(), translateX: x() }}`: キーは CSS 名ではなく PocketJS のプロパティ名 (`bgColor` `radius`
   `translateX` `opacity` など、 `contracts/spec/spec.ts` の PROP)。 キーを消しても元に戻らないので戻す値を書く
3. `animate()` (7 章)

使えない・制限:

- `classList`、 テンプレート文字列での class 組み立て (`` class={`a ${b}`} ``) はビルドエラー
- `hover:` は `input.pointer` のあるホスト専用で、 jsengine ではビルドエラー (代わりに `focus:` / `active:`)
- `bevel-*` と `rounded*` は同居不可、 `font-mono` は 12/14/16px だけ
- 角丸は 4 隅同じ値だけ。 角丸の背景は子を角丸に切らない

## 5. 部品

基本 (`@pocketjs/framework/solid/components`。 `@pocketjs/framework/components` でも同じ):

| 部品 | 主な props | 用途 |
| --- | --- | --- |
| `View` | `class` `style` `focusable` `onPress` `ref` | 唯一の箱。 `focusable` + `onPress` でボタンになる |
| `Text` | `class` `style` | 文字列 (子の文字列と `{signal()}` は 1 本の行としてまとめて組まれる) |
| `Image` | `class` `src` | 画像。 `src` はパスではなく名前で、 ビルドが `.png` / `.svg` を探して pkb に詰める (入口と同じ場所 → `assets/images/` → `assets/`) |
| `Screen` | View と同じ | 1 画面の根 (既定 `relative flex-col w-full h-full bg-slate-50 overflow-hidden`) |
| `Focusable` | View と同じ | `focusable` を付けた View |
| `FocusScope` | `active` `autoFocus` `restoreFocus` | 中だけでフォーカスを回す (パネル・メニュー用) |
| `FocusGrid` / `Grid` | `columns` `wrap` `active` (`Grid` は `gap`) | 上下左右を表として移動する。 配置は flexbox で別に作る |
| `ActionHandler` | `button` `onPress` `onHold` `onRelease` `holdMs` `repeatMs` `active` `allowWhenBlocked` | フォーカスと無関係にボタンを受ける |
| `Portal` | 子 | 最前面の層 (overlay root) に出す |
| `Modal` | `open` `class` `panelClass` | 暗幕 + 中央パネル。 中にフォーカスを閉じ込め、 背後のボタン処理を止める |
| `ActionBar` | View と同じ | 画面下に固定する帯 (Portal) |
| `Lazy` | `when` `reveal` `fallback` 子は関数 | 必要になったときだけ中身を作る |
| `Gallery` | `count` `page` `onPageChange` `renderPage` | L/R で 1 画面ずつ横に送る (下の注意参照) |

リスト・条件分岐は solid-js の `Show` / `For` / `Index` / `Switch` / `Match` を使う (`For` は並べ替えでノードを移動し、
フォーカスやアニメーションの状態を保つ)。

ほかのモジュール:

- `VirtualList` (`@pocketjs/framework/virtual-list`): 行の高さが一定の長いリスト。 `count` `rowHeight` `height`
  `renderRow(i)` `onRowPress(i)` `onNearEnd`、 ハンドル (`ref`) で `scrollToIndex(i, "center")` `focusRow(i)`。
  十字キーで行フォーカスとスクロール追従をやってくれる
- `createScroller` / `bindDpadScroll` (`@pocketjs/framework/kinetics`): 自前のスクロール面。
  `overflow-hidden` の箱の中身に `style={{ translateY: -s.offset() }}`、 毎フレーム `onFrame(() => s.step())`
- `@pocketjs/framework/classic`: `ClassicButton` `ClassicPanel` `ClassicSheet` (下からせり上がる確認シート)
  `ClassicBar` `ClassicFooter` `ClassicList` `ClassicSpinner` `ClassicSelection` などの既成の見た目。
  `ClassicButton` はタッチ (ポインタ) で押す部品で十字キーのフォーカスは取らない

注意:

- **`Gallery` は内部で幅 480 (PSP の画面) を決め打ちしている** (`SCREEN_W`)。 640x360 の jsengine ではページの位置がずれるので、
  横送りは `animate()` で自作する
- 本家には別系統の UI 層 `@pocketjs/framework/ui` (PocketUI kit: `VStack` `HStack` `Toggle` `Segmented` `Progress`
  `Picker` `Scroll` `Deck` `confirm` など、 テーマで見た目が変わる) もあるが、 独自のレイアウトと文字の仕組みを持ち、
  jsengine での動作は確かめていない。 この手引きは上の Solid の部品を前提にする

## 6. 入力とフォーカス

jsengine 側は毎フレーム `ui.buttons` と `ui.setPointer(x, y, down)` で入力を渡す。 `PocketUI` が定数で出しているのは
`BUTTON_UP / DOWN / LEFT / RIGHT / CIRCLE (決定) / CROSS (取消) / START / SELECT` と
`BUTTON_TRIANGLE / SQUARE / L / R` (値は本家の BTN と同じ。 UI 側では `BTN.TRIANGLE` `BTN.SQUARE` `BTN.LTRIGGER` `BTN.RTRIGGER`)。
`data/utils/pocket_app.js` の `PocketApp` を使うと、 キーボード・パッド・マウス・タッチからこの割り当てまでを済ませてくれる
(Q・E / LB・RB = L・R、 Z = □、 X = △ など。 manual の PocketUI 節)。
UI 側では同じものを `BTN` (`@pocketjs/framework/input`) で受ける。

フォーカスの規則 (本家の既定):

- フォーカスは常に 1 つ (か無し)。 `focusable` な View を **文書順** (木を深さ優先でたどった順) に並べ、
  **DOWN / RIGHT で次、 UP / LEFT で前** に動く。 端で止まる (ループしない)。 画面上の位置で動くのではない
- CIRCLE でフォーカス中の `onPress`。 そのノードに `onPress` が無ければ、 いちばん近い祖先の `onPress` が呼ばれる
- フォーカス中の見た目は `focus:` で書く (コアが切り替えるので JS は動かない)
- 上下左右を表として動かしたいときは `FocusGrid columns={N}`。 **`columns={1}` にすると左右でフォーカスが動かなくなる**
  ので、 左右で値を変える行 (スライダー・選択肢) を縦に並べるときに使える
- フォーカスしているノードが消えると、 次の兄弟 → 前の兄弟 → 祖先の順に自動で移る
- コードから: `focusNode(node)` / `getFocused()` (`@pocketjs/framework/input`)、 `node` は `ref` で取る

### マウス (ポインタ)

jsengine は `ui.setPointer(x, y, down)` でマウスの位置と左ボタンを、 `ui.scroll(dx, dy)` でホイールを渡す
(`PocketApp` が済ませる)。 UI 側は `pocket.host.config.ts` の `features` に **`"input.pointer"`** (ホイールを受けるなら
**`"input.scroll"`** も) を入れる (ホスト契約には両方ある)。

- 左ボタンの押下はタッチと同じ扱い。 **`focusable` な View** の `onPress` がクリック (タップ) で呼ばれる。
  押した点の「当たり」はレイアウトの箱で決まり、 そこから **いちばん近い focusable な祖先** が押される
- **`focusable` でない View の `onPress` はクリックでは呼ばれない** (十字キーの移動に入れたくない見出しなど)。
  その場合は `createGesture({ region: { node: () => node }, onTap })` (`@pocketjs/framework/gesture`) で受ける
  (ショーケースのタブ見出し)
- ホバー (押さずに乗っている) はフォーカスとは別。 位置は `pointer()`、 その下のものは `hitNode(x, y)` /
  `hitFocusable(x, y)` (`@pocketjs/framework/input`)。 マウスを動かしたらフォーカスを移したいときは `onFrame` で
  位置が変わったときだけ `focusNode(hitFocusable(p.x, p.y))` する (デモメニュー・ショーケースがそうしている。
  `onFrame` は部品の中か `mount` の後で登録する。 `mount` より前だと消される)
- ホイールは `onScroll((e) => { ...; return true; })` で受ける (`e.dy` が正で下へ、 `true` で使い切る)
- **`Modal` は閉じている間も画面いっぱいの外枠が残り、 クリックの当たりを全部取ってしまう** (本家の不具合)。
  `<Show when={開いている}>` で囲んで、 開いている間だけ置く
- 画面いっぱいの `absolute inset-0` の View (背景や重ね用) も、 その上の何も無いところのクリックを取る。
  色を塗っていない重ね用の箱は置かない

### パッド・マウス・タッチのどれでも操作できる画面

本家のままだと足りないところと、 `samples/pocket_adv/ui/nav.ts` / `parts.tsx` での埋め方 (画面に依らないので写して使える):

| 足りないところ | 埋め方 |
| --- | --- |
| `FocusGrid` の中から十字キーで外 (見出しのボタンなど) へ出られない。 格子の外は文書順でしか動かない | `setupFocusNav(root, blocked)`: `pushFocusController(root, (dir) => ...)` で移動を引き受け、 `nodeLayout` を親まで足した画面上の位置から、 押した向きのいちばん近いものへ動かす。 画面ごとの `FocusGrid` は要らなくなる |
| 十字キーを押しっぱなしにしても 1 回しか動かない | 同上 (0.4 秒で動き出し 0.1 秒おき) |
| 止まっているマウスが、 パッドで動かしたフォーカスを奪う | `setupHover(leave)`: 位置が変わったときだけ動かし、 引っぱっている間は動かさない |
| スライダーがマウス・指で動かない | `setupTrack(node, set)`: `createGesture` の `onDown` / `onMove` で、 帯の幅を 0..1 とした位置を渡す。 当たりは見た目の帯より縦に広い箱にする |
| 3 択などの行を押すと「次へ」になる | 項目ごとに `createGesture({ region: { node }, onTap })` で、 押した項目に決める |

- 左右で値を変える行は `keepHorizontal(node)` を付けると、 その行にいる間は左右でフォーカスが動かない
- `Modal` が開いている間は `blocked` を真にして、 本家のフォーカスの閉じ込めに任せる
- 指には「乗せるだけ」が無いので、 ホバーでしか見えない情報を作らない。 押せるものは指で押せる大きさ (1280x720 で縦 40 以上が目安) に
- タッチは `PocketApp` が最初の 1 本の指を左ボタンとして渡す。 2 本指 (ピンチ) は届かない

ボタンを直接受ける:

```tsx
import { ActionHandler } from "@pocketjs/framework/components";
import { BTN, getFocused } from "@pocketjs/framework/input";
import { onButtonPress, onFrame } from "@pocketjs/framework/lifecycle";

onButtonPress(BTN.CROSS, () => goBack());                      // 押した瞬間だけ
onFrame((buttons) => { if (buttons & BTN.UP) scrollUp(); });    // 毎フレーム押下状態を見る
<ActionHandler button={BTN.RIGHT} holdMs={400} repeatMs={100}
               onPress={step} onHold={step} active={() => getFocused() === row} />
```

`active` は毎フレーム評価されるので、 上の例のように「この行にフォーカスがあるときだけ」も書ける。
`Modal` が開いている間は背後の `onButtonPress` / `ActionHandler` は止まる (止めたくないものは `allowWhenBlocked`)。

本家の HIG は「決定 = ○、 戻る = ×、 戻るは自分の画面の 1 段上へ (根では何もしない)」を基本にしている。
`useActions` (`@pocketjs/framework/actions`) で意図 (confirm / back / action / option …) を宣言して操作説明の文字列
(`legend()`) を作る仕組みもある (jsengine では未確認。 △・□・L・R のボタン自体は `PocketUI` の定数で渡せる)。

## 7. 状態とアニメーション

状態は Solid そのまま: `createSignal` / `createMemo` / `createEffect` / `onMount` / `onCleanup` (`solid-js`)。
signal を読んだ箇所 (文字・`class` の三項・`style`) だけが更新される。

時間で動かす:

- **`setTimeout` は当てにしない** (ゲスト側には実時間のタイマーが無く、 本家も使わない方針)。
  一定時間後は `after(秒, cb)` (`@pocketjs/framework/clock`、 戻り値は取り消し関数)、 毎フレームは `onFrame`
- UI の時間は `ui.tick()` 1 回 = 1/60 秒で進む (アニメーションもこれで進む)

アニメーションは 3 通り。 どれも始めたあとはコアが毎 tick 進めるので JS は動かない:

1. **transition クラス**: スタイルが切り替わったとき (`focus:` / `active:` の切替、 三項の class 切替) に補間する。
   `transition` (色・不透明度・変形) `transition-colors` `transition-opacity` `transition-transform` `transition-all`、
   `duration-N` `delay-N` (ms) `ease-linear/in/out/in-out/spring/out-back` (既定 150ms・in-out)
2. **`animate` / `spring`** (`@pocketjs/framework/animation`):

   ```tsx
   import { animate, spring, cancelAnim } from "@pocketjs/framework/animation";
   import type { NodeMirror } from "@pocketjs/framework/components";
   let panel: NodeMirror | undefined;
   onMount(() => { if (panel) spring(panel, "translateY", 0); });   // style の 40 から 0 へ
   <View ref={panel} style={{ translateY: 40 }} class="p-3 rounded-xl bg-white">…</View>
   // animate(node, "opacity", 1, { dur: 300, easing: "out", delay: 100 }) は id を返す → cancelAnim(id)
   ```

   値の単位: 位置・大きさは px、 `scale` は倍率、 `rotate` は度、 `opacity` は 0〜1、 色は `"#rrggbb"`。
   `translateX/Y` `scale` `rotate` `opacity` 色はレイアウトをやり直さない。 `width` などは毎フレーム組み直すので常用しない
3. **keyframes を焼き込む**: `app.theme` に Tailwind 形式の `keyframes` / `animation` を書き、 `animate-<名前>` で付ける。
   組み込みは `animate-spin` `animate-ping` `animate-pulse` `animate-bounce`。 `%`・`calc()` は不可 (px / 度 / 色の絶対値で書く)

   ```ts
   // pocket.host.config.ts の app に追加
   theme: {
     keyframes: { blink: { from: { opacity: 1 }, "50%": { opacity: 0.2 }, to: { opacity: 1 } } },
     animation: { blink: "blink 1s ease-in-out infinite" },
   },
   // TSX 側: <View class="w-[8] h-[8] bg-white animate-blink" />
   ```

## 8. jsengine とのやりとり

UI 側は `connectOverlay` (`@pocketjs/framework/overlay-host`) で 1 本のチャネルを開く。

```tsx
import { connectOverlay } from "@pocketjs/framework/overlay-host";

type State = { title: string; hp: number };                 // jsengine → UI
type Command = { type: "press"; id: string } | { type: "close" };   // UI → jsengine

const [state, setState] = createSignal<State>({ title: "", hp: 0 });
const overlay = connectOverlay<State, Command>((s) => setState(s));
// ボタンを押したら
overlay.send({ type: "press", id: "start" });
```

jsengine 側:

```js
// UI へ: type が "state" の行だけが connectOverlay のコールバックに value として渡る
ui.post(JSON.stringify({ type: "state", value: { title: "タイトル", hp: 10 } }));

// UI から: send() したオブジェクトがそのまま JSON 1 行で届く
let line;
while ((line = ui.receive()) !== null) {
    const cmd = JSON.parse(line);
    if (cmd.type === "press") { /* ... */ }
}
```

- jsengine → UI は「状態を丸ごと送る」形。 `type` が `"state"` 以外の行は UI に渡らない (`"pointer"` は内部用)。
  一回きりの出来事を伝えたいときは state に通し番号などを入れて UI 側で差を見る
- UI → jsengine は形が自由 (pocket_hello は `{"type":"press",...}`)。 型を `Command` に書いておくと TSX 側で検査される
- `connectOverlay` は **アプリで 1 回だけ** 呼び (根のコンポーネントなど)、 受けた状態は signal で配る
  (2 回呼ぶと受信をそれぞれが取り合う)
- UI ができる前に `post` した行は UI がチャネルを開くまで溜まる (pocket_hello は作成直後に送っている)
- ゲームの状態は jsengine 側が持ち、 UI は表示と操作の通知だけにすると分けやすい (本家 overlay の想定もこの形)

## 9. 文字・フォント

- UI の文字は jsengine のフォント登録 (glyphware) で組んで描く。 **`new PocketUI` の前に `Canvas2D.loadFont(path)` で登録する**
- `new PocketUI(pkb, { fonts: ["Noto Sans JP", "NotoEmoji-Regular"] })` の `fonts` が使う順 (= フォールバックの順)。
  名前 (alias / ファイル名 / family) かパスで書く。 省くと登録済みの全フォントを登録順に使う
- どのフォントにも無い文字は U+FFFD (無ければ ?) で描く
- 大きさは `text-*` クラスで選ぶ。 `font-bold` は太字の別フォントを指定する口が無く、 同じフォントを太らせて描く
  (kzpocket の実装)
- 折り返しは `text-wrap` + 幅のある箱。 改行位置・禁則は jsengine 側 (kzpocket の ShapedTextSource、 吉里吉里Z と共通) が決める
- 本家の `app.fonts` (Inter などから字形を焼き込む設定) や実行時の字形配信の話 (docs/DYNAMIC_TEXT.md) は jsengine では使わない

## 10. 複数画面・画面遷移

本家にはルーターも画面スタックも無い。 **画面の切り替えは普通の signal** で書く。

```tsx
import { createSignal, Match, Switch } from "solid-js";
import { onButtonPress } from "@pocketjs/framework/lifecycle";
import { BTN } from "@pocketjs/framework/input";

type Page = "title" | "menu" | "settings";
const [stack, setStack] = createSignal<Page[]>(["title"]);
const push = (p: Page) => setStack([...stack(), p]);
const back = () => { if (stack().length > 1) setStack(stack().slice(0, -1)); };   // 根では何もしない
const top = () => stack()[stack().length - 1];

function App() {
  onButtonPress(BTN.CROSS, back);
  return (
    <Switch>
      <Match when={top() === "title"}><TitlePage onStart={() => push("menu")} /></Match>
      <Match when={top() === "menu"}><MenuPage onSettings={() => push("settings")} /></Match>
      <Match when={top() === "settings"}><SettingsPage /></Match>
    </Switch>
  );
}
```

- 画面を外すとその中のノード・`onFrame`・`onButtonPress` は片付く。 出入りの動きは各画面の `onMount` で `animate` / `spring`
- **タブ**: 見出しを `focusable` な View の並びにして `onPress` で選択 signal を変え、 中身を `Switch` で出し分ける。
  選択中の見出しは三項の class で色を変える
- **ダイアログ**: `<Modal open={open}>` (フォーカスが中に閉じ込められ、 背後のボタン処理が止まる)。
  中で `onButtonPress` を使うなら `allowWhenBlocked`。 既成の見た目なら `ClassicSheet`
- **パネル** (サイドメニューなど): `FocusScope active={opened}` で囲むと中だけでフォーカスが回る
- **重い画面**: `Lazy when={...}` で必要になるまで作らない
- 画面の中身は契約の大きさ (640x360 か 1280x720) 固定で書く (`useViewport()` で大きさは取れるが、 jsengine では変わらない)
- **画面スタック一式の例**: `samples/pocket_adv/ui/` (ADV の画面一式)。 `state.ts` に画面スタック (push / replace / back)・
  ホストとの取り決め・フォーカス中の項目の説明 (ヘルプ帯)・確認ダイアログをまとめ、 画面ごとにファイルを分けている。
  物語の進行・セーブの中身・設定の保存はホスト (main.js) が持ち、 UI は表示と操作の通知だけ。 本編の画面は地を塗らず
  (`transparent: true`)、 main.js が描いた場面の上に重ねる

## 11. ビルドと確認

ビルド (リポジトリのルートで、 PowerShell):

```powershell
.\tools\build_pocket_ui.ps1 -PocketJs <pocketjs> -Ui samples/<name>/ui -Out samples/<name>/<name>.pkb
```

`-Ui` / `-Out` を省くと pocket_hello を作る。 スクリプトがしていること:

1. `ui/` で `bun install` (solid-js を入れる)
2. `ui/node_modules/@pocketjs/framework` が無ければ `<pocketjs>` への junction を作る
3. `bun <pocketjs>/tools/pocket.ts compile --config pocket.host.config.ts` (出力は `ui/dist/`、 中間物の
   `<output>.styles.ts` もここに出るので、 クラスがどう解決されたかを見られる)
4. `ui/dist/*.pkb` の最初の 1 つを `-Out` へコピー

起動: `build/x64-windows/Release/jsengine.exe -data samples/<name>` (GPU 版のビルドでも同じ)。
`.pkb` は main.js からの相対で読む。 UI だけ直したときは pkb を作り直して再起動するだけで、 jsengine のビルドは要らない。

REPL での確認 (`-replfile <dir>`、 仕組みは CLAUDE.md の REPL の項): pocket_hello は `globalThis.__pocket` に
`ui` / `received` (UI から届いた行) / `held` (押しているボタン名の Set) を出しているので、 外から操作して確かめられる。

```js
__pocket.held.add("BUTTON_DOWN")      // 押す (次の update から効く)
__pocket.held.delete("BUTTON_DOWN")   // 離す (押した瞬間の処理は 1 フレーム以上空けて離す)
__pocket.received                      // UI から届いた JSON 行
captureScreen("shot.png")             // 画面を保存して見る
```

自分のサンプルでも同じように `globalThis.__<name>` を出しておくと検証が楽になる。

## 12. よくある落とし穴

- **`ui/` に `tsconfig.json` を置かない** (junction 先の PocketJS 本体の型検査が通らなくなる)
- **不透明度 0 のノードにはフォーカスできない** (focusNode が効かない)。 画面をフェードインさせるなら `opacity: 0.01`
  から始めるか、 フェードが済んでからフォーカスする (`Modal` も開くときにフェードするので、 中のボタンへのフォーカスは
  `after(0.2, ...)` で)
- **部品 (コンポーネント) の `ref` に三項演算子を渡さない**: `ref={i === 0 ? first : undefined}` は呼ばれない。
  `ref={(n) => { if (i === 0) first(n); }}` と関数で渡す
- 画面いっぱいの `createGesture` (タップで本文送りなど) は、 既定の「タップでフォーカスできるものを押す」より先に
  タップを取る。 その中で `hitFocusable(c.x, c.y)` を見て、 あれば `pressNode` で押す (samples/pocket_adv/ui/game.tsx)
- `onScroll` は部品が消えても外れない。 `onCleanup(onScroll(...))` で外す (`onFrame` は自動で外れる)
- 画面を切り替えた ○ / × を、 新しく出た画面の `ActionHandler` がもう一度受けることがある。 入った直後の数フレームは
  `active` を偽にしておく (game.tsx の `ready`)
- `pocket/host/pocket.host.json` (ホスト契約) を変えたら `pocket_profile.h` を作り直してコミットする:
  `bun <pocketjs>/tools/pocket.ts host export --target pocket/host/pocket.host.json --out pocket/host/export`。
  大きさや機能を足すのはここ (viewport を変えるとアプリ側の `viewport` も合わせる)。 1280x720 の契約
  (`pocket/host_hd`) も同じ手順で `--target pocket/host_hd/pocket.host.json --out pocket/host_hd/export`。
  契約を増やすときは `src/pocketui_profile_<名前>.cpp` を足して `src/pocketui.cpp` の試す順に入れる
  (`pocket_profile.h` は中身が全部 static で名前も同じなので、 契約ごとに別の翻訳単位に入れる)
- 新しいサンプルを足すときは `.gitignore` の許可も足す (`samples/*` と `package.json` が既定で無視されているので、
  `!samples/<name>` と `!samples/<name>/ui/package.json`)。 `ui/dist/` と `ui/node_modules/` はコミットしない
- class は **完全なリテラル** で書く。 1 語でも未対応の語が混ざると全体がただの文字列になり、 スタイルが付かない
  (`class` 属性ならビルド時の警告で分かる)
- `rounded-full` は同じリテラルに `w-N h-N` が要る。 `w-full` との組み合わせは不可
- `hover:` は `features` に `"input.pointer"` を入れたときだけ使える (無いとビルドエラー)。 優先順は 基本 → `hover:` →
  `focus:` → `active:`。 タッチには「乗せる」が無いので、 `hover:` でしか分からない情報は作らない
- `Gallery` は幅 480 決め打ち (5 章)
- `setTimeout` ではなく `after()` / `onFrame`
- 押されたままのボタンで開いた画面が、 同じボタンをもう一度押されたと受け取ることがある。
  `onButtonPress(..., { latched: true })` / `ActionHandler latched` で一度離されるまで無視できる
- `ui.tick()` 1 回が UI の 1/60 秒なので、 update を 60Hz 以外で回すと UI のアニメーションの速さが変わる
- 背景を角丸にしても子は角丸に切られない (本家の注意。 角を見せたいときは子を内側に寄せる)

## 13. 本家資料

PocketJS リポジトリ内の資料。 サイト (https://pocketjs.dev/docs/) と同じ内容が `site/content/docs/` にある。

| 資料 | 内容 |
| --- | --- |
| PocketJS リポジトリの site/content/docs/getting-started.md | はじめての画面 |
| PocketJS リポジトリの site/content/docs/components.md | View / Text / Image / Sprite、 Solid の制御構文、 classic 部品 |
| PocketJS リポジトリの site/content/docs/app-shell.md | Screen / Focusable / FocusScope / FocusGrid / ActionHandler / Portal / Modal / ActionBar / Grid / Lazy / Gallery |
| PocketJS リポジトリの site/content/docs/styling.md | 使えるクラスの全一覧と規則 |
| PocketJS リポジトリの site/content/docs/input-focus.md | フォーカスの規則、 ボタン、 カーソル、 フレーム処理 |
| PocketJS リポジトリの site/content/docs/animation.md | transition / animate / spring / keyframes |
| PocketJS リポジトリの site/content/docs/reactivity.md | Solid の状態管理 |
| PocketJS リポジトリの site/content/docs/app-config.md | `pocket.host.config.ts` の全項目 |
| PocketJS リポジトリの site/content/docs/touch-gestures.md、 docs/TOUCH.md | ジェスチャー、 VirtualList、 createScroller |
| PocketJS リポジトリの site/content/docs/api.md | API リファレンス (型と既定値) |
| PocketJS リポジトリの docs/HIG.md | 操作の作法 (決定・戻る・凡例・画面の作り) |
| PocketJS リポジトリの docs/MODALITY.md | 機種ごとの入力の違いと `modality` / `supports()` |
| PocketJS リポジトリの docs/DESIGN.md | 全体設計、 Tailwind サブセットの決まり |
| PocketJS リポジトリの docs/POCKETUI.md | 別系統の UI 層 `@pocketjs/framework/ui` |
| PocketJS リポジトリの docs/DYNAMIC_TEXT.md、 docs/TEXT_RESOURCES.md | 字形の焼き込み・配信 (jsengine では使わない) |
| PocketJS リポジトリの apps/ | 実例 (hero: 最小、 gallery: Grid / Lazy / Gallery、 motions: keyframes、 cards: spring など) |
