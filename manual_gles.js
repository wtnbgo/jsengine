// ============================================================
// jsengine API リファレンス — GLES 版
// ============================================================
//
// GLES 版 (既定のビルド。 OpenGL ES 3.0 で描き、 WebGL 2.0 互換の gl を持つ) の JavaScript API 一覧。
// GPU 版 (SDL_GPU) の一覧は manual_gpu.js。 同じ内容 (共通の API) は両方に載せてある。
// 実行用ではなく参照用 (JavaScript の形で書いた説明)。
//
// 目次:
//   はじめに (起動・ビルド・どちらの版か)
//   ライフサイクル / グローバル
//   ファイル読み込み / ES Module
//   タイマー
//   ImageBitmap (画像)
//   Web Audio
//   Canvas 2D
//   コンソール / Web Storage / ファイル
//   イベント (キー・マウス・タッチ・ポインタ・ゲームパッド)
//   WebGL 2.0 (gl)
//   PocketJS の UI (PocketUI)
//   動画 (MoviePlayer)
//   内蔵ブラウザシム (sysinit.js)
//   JS フレームワーク (data/framework)
//   RPG Maker MV 起動
//   REPL / 自動操作
//   GLES 版と GPU 版の違い

// ************************************************************
// はじめに (起動・ビルド・どちらの版か)
// ************************************************************
//
// ビルド (Windows): make prebuild && make build   (preset x64-windows、 出力 build/x64-windows/Release/jsengine.exe)
//   CMake を直接: cmake --preset x64-windows && cmake --build build/x64-windows --config Release
//   PocketJS の UI (PocketUI) は標準で入る。 PocketJS の C SDK は kzpocket が用意する
//   (bun と cargo があれば作り、 無ければ作成済みを取る。 -DKZPOCKET_SDK_SOURCE=PREBUILT で必ず作成済み)。
//   手元の SDK を使うなら -DKZPOCKET_SDK_DIR=<sdk>。 用意できないと configure が止まるので、 要らなければ
//   -DJSENGINE_USE_POCKET=OFF (PocketUI 無しのビルド。 typeof PocketUI で分かる)
// ビルド (Linux / macOS): 同じく make prebuild && make build (preset x64-linux / x64-macos / arm64-macos)。
//   macOS の GLES は ANGLE (Metal) で動く (vcpkg が作り、 dylib を exe の隣にコピーする)。 Linux はシステムの EGL / GLES。
//
// 起動:
//   jsengine                       // data/main.js を読む (data/ がベースパス)
//   jsengine -data <dir>           // <dir>/main.js を読む。 相対パスはすべて <dir> から
//   jsengine -debug / -quiet       // ログを詳しく / 警告とエラーだけ
//   jsengine -demo N               // (付属デモ) 最初のデモ番号
//   jsengine -repl / -replfile <d> // REPL (後述)
//   jsengine -sysinit <path>       // 内蔵のブラウザシムの代わりに外部ファイルを使う (開発用)
//   jsengine -rpgmv <project>      // RPG Maker MV のプロジェクトをそのまま起動 (後述)
//
// 付属デモ: data/main.js が __RENDER__ を見て main_gles.js を読む。 Tab で PocketJS のデモメニュー。
// 画像・フォント・音・ライブラリ・PocketJS の UI (data/pocket/) は GLES 版と GPU 版で共有。
//
// 画面の大きさ: JS から見える画面は論理サイズ (既定 1280x720、 window.resizeTo(w, h) で変える。
//   window.innerWidth / innerHeight もこの値)。 ウィンドウマネージャがウィンドウを違う大きさにしたり
//   最大化したりしても、 描画は論理サイズのまま縦横比を保って拡大縮小して出す (余白は黒)。
//   マウス・タッチの clientX / clientY は論理座標で届く。
//
// どちらの版で動いているか:
if (globalThis.__RENDER__ === "gles") { /* gl がある */ }
// 両方で動くコードを書くなら __RENDER__ で分ける (描画以外の API は共通)。

// ************************************************************
// ライフサイクル（グローバル関数として定義すると C++ 側から呼ばれる）
// ************************************************************

function update(dt) {}   // 毎フレーム呼ばれる。dt = 前フレームからの経過ミリ秒
function render() {}     // 毎フレーム（update の後）呼ばれる。描画処理を記述
function done() {}       // アプリ終了時に呼ばれる。リソース解放用

// グローバルフラグ:
//   globalThis.__DEBUG__   — Debug ビルドで true / Release ビルドで false。
//                            jsengine.cpp が NDEBUG の有無で渡す。本番では出したくない
//                            ログを if (globalThis.__DEBUG__) { ... } でガード。
//   globalThis.__RENDER__  — 描画の系統。 "gles" (WebGL の gl がある) / "gpu" (SDL_GPU の gpu がある)。
//                            CMake の JSENGINE_RENDER=GLES|GPU で決まる (どちらか一方だけ)。
//   typeof PocketUI        — "function" なら PocketJS の UI が使える (標準。 SDK を作れなかったビルドには無い)。
//   globalThis.__args      — コマンドライン引数の配列 (自分のオプションを読むのに使う)

// ************************************************************
// ファイル読み込み
// ************************************************************
loadScript("path/to/file.js");  // JS ファイルを読み込み実行（グローバルスコープ）

// ************************************************************
// ES Module ロード
// ************************************************************
// main.js は ES Module として実行される（top-level await 対応）
// ライフサイクル関数は globalThis に明示登録が必要:
//   globalThis.update = update;
//   globalThis.render = render;
//   globalThis.done = done;

var mod = loadModule("path/to/module.mjs");  // ESM を読み込み、名前空間オブジェクトを返す
// mod.exportedFunction(), mod.exportedValue 等でアクセス

var result = awaitPromise(somePromise);      // Promise を同期的に解決して結果を返す
// 同期 API (例: Image の src setter) から 内蔵シム (sysinit.js) でラップされた
// createImageBitmap など Promise を返す関数を呼ぶ際にも使う

// ************************************************************
// タイマー / アニメーションフレーム
// ************************************************************
var id = setTimeout(callback, delayMs);       // 遅延実行
var id = setInterval(callback, intervalMs);    // 定期実行
clearTimeout(id);                              // キャンセル
clearInterval(id);                             // キャンセル
var id = requestAnimationFrame(callback);      // 次フレームで実行（callback(timestamp)）
cancelAnimationFrame(id);
performance.now();                             // SDL_GetTicks() ベースのミリ秒

// ************************************************************
// ImageBitmap（画像読み込み）
// ************************************************************
// SDL3_image 経由で画像を読み込み、RGBA ピクセルデータを持つオブジェクトを返す。
// BMP, PNG, JPG に対応。パスはベースパスからの相対パス。

var img = createImageBitmap("image.png");
img.width;      // 画像の幅（ピクセル）
img.height;     // 画像の高さ（ピクセル）
img.data;       // RGBA ピクセルデータ（ArrayBuffer）

// gl.texImage2D に直接渡せる:
gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, img.width, img.height, 0,
              gl.RGBA, gl.UNSIGNED_BYTE, img);

// 注: 内蔵シム (sysinit.js) が globalThis.createImageBitmap を
// Blob / ArrayBuffer 対応の Promise を返すラッパーに置き換わる。
// 同期的に使う場合は awaitPromise(createImageBitmap(...)) でアンラップする。

// --- メモリ上の画像をデコードする (jsengine 拡張) ---
// 引数は PNG / JPG / BMP のファイルの中身 (ArrayBuffer。TypedArray は不可)。失敗すると、同期版は throw、
// Async 版は reject (引数が不正なときはその場で throw)
var raw = decodeImageBuffer(fs.readBinary("image.png"));   // => { width, height, data } (data は RGBA の ArrayBuffer)
decodeImageBufferAsync(fs.readBinary("image.png")).then(function (raw) { /* 同じ形 */ });
//   Async 版はワーカースレッドでデコードする。多数の画像は Promise.all でまとめると速い

// ************************************************************
// Web Audio API（miniaudio + SDL3 ベース）
// ************************************************************
// miniaudio エンジンで再生
// 対応フォーマット: WAV, MP3, FLAC, OGG Vorbis/Opus

var audioCtx = new AudioContext();
audioCtx.sampleRate;                   // 読み取り専用（通常 48000）
audioCtx.currentTime;                  // 読み取り専用: アプリ起動からの経過秒数（setValueAtTime 等の基準）
audioCtx.state;                        // "running" | "suspended" | "closed"
audioCtx.destination;                  // ダミーノード（互換性のため）
audioCtx.masterVolume = 0.8;           // マスターボリューム（0.0 ~ 1.0+）
audioCtx.resume();                     // Promise<undefined>: 再生再開
audioCtx.suspend();                    // Promise<undefined>: 一時停止
audioCtx.close();                      // Promise<undefined>: 全停止

// --- AudioBufferSourceNode (拡張: ファイル直接ロード) ---
// jsengine 独自の簡略 API: createBufferSource(path) でファイルを直接読み込み即再生可能
var beep = audioCtx.createBufferSource("beep.wav");
beep.volume = 1.0;                     // ボリューム（0.0 ~ 1.0+）。GainNode 無しでも localVolume として効く
beep.pan = 0.0;                        // パン（-1.0=左, 0.0=中央, 1.0=右）
beep.loop = false;                     // ループ再生
beep.ended;                            // 読み取り専用: 再生終了したか
beep.buffer = audioBuf;                // AudioBuffer 代入で別ソースに差し替え (decodeAudioData 経由)
beep.group  = audioGroup;              // AudioGroup に attach (jsengine 拡張、後述)
beep.start();                          // 再生開始（先頭から、引数 when/offset は受け取るが無視）
beep.stop();                           // 再生停止

// --- WebAudio spec 表面シム (実音には反映しないが標準コードを動かすための互換) ---
beep.loopStart = 0;                    // 数値フィールドのみ (ループ範囲指定はネイティブ未対応)
beep.loopEnd = 0;
beep.playbackRate.value = 1.0;         // AudioParam ダミー (実ピッチ変更は無効)
beep.playbackRate.setValueAtTime(1.0, 0);              // no-op
beep.playbackRate.linearRampToValueAtTime(1.0, 0);     // no-op
var panner = audioCtx.createPanner();  // PannerNode 互換ダミー (パンは効かない)
panner.panningModel;                   // "equalpower"
panner.setPosition(0, 0, 0);           // no-op
panner.connect(audioCtx.destination);  // no-op

// --- AudioBuffer + decodeAudioData (標準) ---
// fetch でファイルを ArrayBuffer として読み込み、decodeAudioData でデコードして再利用可能な AudioBuffer に
var ab = await fetch("bgm.mp3").then(function(r) { return r.arrayBuffer(); });
var audioBuf = await audioCtx.decodeAudioData(ab);
audioBuf.sampleRate;                   // サンプルレート (Hz)
audioBuf.length;                       // チャンネルあたりのサンプル数
audioBuf.duration;                     // 秒
audioBuf.numberOfChannels;             // チャンネル数
//   注: audioBuf.getChannelData(ch) は未実装で、常に長さ 0 の Float32Array を返す (波形は読めない。再生専用)

// --- AudioBufferSourceNode (標準: 引数なし + .buffer 代入) ---
var bgm = audioCtx.createBufferSource();
bgm.buffer = audioBuf;
bgm.loop = true;
bgm.start();

// --- GainNode + AudioParam (フェードイン/アウト) ---
var gain = audioCtx.createGain();
gain.gain.value = 1.0;                                          // 即時設定
gain.gain.setValueAtTime(1.0, audioCtx.currentTime);            // 時刻指定で値を設定
gain.gain.linearRampToValueAtTime(0.0, audioCtx.currentTime + 2.0); // 2秒かけて 0.0 へ線形フェード
gain.gain.exponentialRampToValueAtTime(0.5, audioCtx.currentTime + 1.0); // 指数フェード
gain.gain.cancelScheduledValues(audioCtx.currentTime);          // 予約された自動化を取り消し

// --- 接続 (グラフ構築) ---
bgm.connect(gain).connect(audioCtx.destination);
// gain にぶら下げた source の実効ボリュームは source.volume × gain.value × (上流 gain の値…)
// gain.disconnect() / source.disconnect() で接続解除（解除後は source.volume のみが反映）
//
// 注: GainNode は jsengine では「ソフトウェア音量倍率」として実装されており、実際の
//     ma_node グラフ上のノードではない。BGM/SE のグルーピング用途には AudioGroup を使う。
// 寿命管理: WebAudio 仕様準拠で、接続中の GainNode と再生中の BufferSourceNode は
//          JS 参照が切れても GC されない (内部で selfHold が JSValue を保持)。

// --- AudioGroup (jsengine 拡張: ma_sound_group のラッパ) ---
// WebAudio に無いが、master/BGM/SE のような階層的グループ音量を JS GC と無関係に
// 安定動作させたい場合に使う。source.group = grp で attach すると、
// ネイティブグラフ上で stream → group → master と流れる。
var bgmGroup = audioCtx.createGroup();                 // (parent 省略 = master 直下)
var seGroup  = audioCtx.createGroup();
bgmGroup.volume = 0.8;                                 // 0..1、即時反映 (ramp 非対応)
seGroup.volume  = 1.0;

var se = audioCtx.createBufferSource();
se.buffer = audioBuf;
se.group  = seGroup;                                   // SE グループに attach
se.start();
// se の JS 参照を捨てても、再生中はネイティブグラフ上でグループ経由で鳴り続ける。
// seGroup.volume の変更は se を含む group 配下すべての source に即時反映される。
//
// 重要: gain.connect(group) は無効 (GainNode と AudioGroup は別系統)。group attach は
//       必ず source.group = grp 経由で行う。

// ************************************************************
// Canvas 2D API（ThorVG ベース・ビットマップ保持型）
// ************************************************************
// オフスクリーン 2D 描画キャンバス。各描画操作は即座にピクセルバッファに反映される。
// clearRect で明示的にクリアされるまでバッファ内容を保持する。
// flush() で GL テクスチャにアップロードし、WebGL から利用可能。
// 内蔵シムの canvas.getContext("2d") が返す 2D コンテキストとしても使用される。

// フォントは jsengine 全体の登録 (glyphware、 吉里吉里Z と同じフォントエンジン) に入る。
// Canvas2D の文字と PocketUI が同じ登録を使う。 登録順がフォールバックの順 (どのフォントにも無い文字は U+FFFD)
Canvas2D.loadFont("font.ttf");                          // フォントファイル読み込み（ファイル名 / family / "family Style" で参照可能）。 戻り値は引く名前
Canvas2D.loadFont("font.ttf", "MyFont");                // alias 名で登録（任意のフォント名で使用可能）

// ロード済みフォントの名前と内部 family / style 名を取得 (見つからなければ null)
var info = Canvas2D.fontInfo("NotoSansJP-Regular");      // => { name: "NotoSansJP-Regular", family: "Noto Sans JP", style: "Regular" }
var list = Canvas2D.listFonts();                         // => [{ name, family, style }, ...] 登録順
// ctx.font は "サイズpx ファイル名" / "サイズpx 'family 名'" / 'サイズpx "family Style"' のいずれでも指定可

var ctx = new Canvas2D(512, 512);                        // オフスクリーンキャンバス作成
ctx.width;                                               // 読み取り専用
ctx.height;                                              // 読み取り専用
ctx.texture;                                             // WebGLTexture 互換オブジェクト（flush 後に利用可）

// --- スタイル ---
ctx.fillStyle = "#ff0000";                               // "#rrggbb", "#rrggbbaa", "rgba(r,g,b,a)", "rgb(r,g,b)", "hsl(h,s%,l%)", "hsla(h,s%,l%,a)", 色名
ctx.strokeStyle = "blue";
ctx.lineWidth = 2.0;
ctx.globalAlpha = 1.0;                                   // 0.0 ~ 1.0
ctx.lineCap = "butt";                                    // "butt" | "round" | "square"
ctx.lineJoin = "miter";                                  // "miter" | "round" | "bevel"
ctx.globalCompositeOperation = "source-over";            // ダミー（現在固定）
ctx.imageSmoothingEnabled = true;                        // ダミー（現在固定）

// --- 矩形（即座にバッファに描画） ---
ctx.fillRect(x, y, w, h);
ctx.strokeRect(x, y, w, h);
ctx.clearRect(x, y, w, h);                              // ピクセルバッファを直接クリア

// --- パス ---
ctx.beginPath();
ctx.moveTo(x, y);
ctx.lineTo(x, y);
ctx.bezierCurveTo(cp1x, cp1y, cp2x, cp2y, x, y);
ctx.rect(x, y, w, h);
ctx.arc(cx, cy, r, startAngle, endAngle, counterclockwise);  // 角度はラジアン
ctx.closePath();
ctx.fill();                                              // ThorVG Shape で即座に描画
ctx.stroke();
ctx.clip();                                              // 現在のパスを以降の描画のクリップマスクに設定
                                                         // (現在の transform が baked-in、save/restore でスタッキング)
                                                         // fill-rule 引数 / Path2D 引数は未対応

// --- テキスト ---
ctx.font = "24px FontName";                              // "サイズpx フォント名"
ctx.textAlign = "left";                                  // "left" | "center" | "right" | "start" | "end"
ctx.textBaseline = "alphabetic";                         // "top" | "hanging" | "middle" | "alphabetic" | "ideographic" | "bottom"
ctx.textLocale = "ja-JP";                                // BCP47 (シェイピングの言語ヒント)。"zh-CN"/"zh-TW" 等
ctx.fillText("Hello", x, y);                             // y は textBaseline で指定した位置に対応
ctx.strokeText("Hello", x, y);
var m = ctx.measureText("Hello");
// m: { width, actualBoundingBoxAscent, actualBoundingBoxDescent,
//      fontBoundingBoxAscent, fontBoundingBoxDescent } (CSS px)

// --- 画像描画（ThorVG Picture ベース） ---
ctx.drawImage(image, dx, dy);                            // 3引数: 原寸描画
ctx.drawImage(image, dx, dy, dw, dh);                    // 5引数: リサイズ描画
ctx.drawImage(image, sx, sy, sw, sh, dx, dy, dw, dh);   // 9引数: 切り出し+リサイズ
// image: createImageBitmap() の戻り値、または data プロパティを持つオブジェクト

// --- ピクセル操作（C++ 側で直接バッファアクセス） ---
var imgData = ctx.getImageData(x, y, w, h);              // => { width, height, data: Uint8ClampedArray(RGBA) }
ctx.putImageData(imgData, dx, dy);                       // RGBA バッファを直接書き込み
// imgData.data は CSS Canvas 仕様の Uint8ClampedArray なので imgData.data[i]
// で各バイトに直接アクセス可能（PIXI.TextMetrics.measureFont 等の R チャネル
// スキャンに必須）。putImageData は Uint8ClampedArray / ArrayBuffer 両対応。

// --- 変換 ---
ctx.save();
ctx.translate(x, y);
ctx.rotate(angle);                                       // ラジアン
ctx.scale(sx, sy);
ctx.setTransform(a, b, c, d, e, f);                     // 変換行列を直接設定
ctx.restore();

// --- 描画確定 ---
ctx.flush();                                             // 蓄積描画をバッファに反映 + dirty 領域を GL テクスチャにアップロード
// flush 後に ctx.texture を gl.bindTexture で使用可能
// ctx.texture の getter でも自動的に flush される
// getImageData も自動的に蓄積描画を反映してからバッファを読み出す
// 注: 描画操作（fillRect, fill, stroke, fillText, drawImage 等）は蓄積され、
//     flush / texture取得 / getImageData 時にまとめて ThorVG で描画される（遅延描画）
//     clearRect / putImageData / blitPixels は先に蓄積分を反映してから実行される
// WebGL で使う: gl.bindTexture(gl.TEXTURE_2D, ctx.texture) してから四角形を描く (中身は α 掛け済みの RGBA)

// ************************************************************
// コンソール
// ************************************************************
console.log("message", arg1, arg2);   // SDL_Log へ出力
console.error("message", arg1, arg2); // SDL_LogError へ出力

// ************************************************************
// Web Storage API（ブラウザ互換）
// ************************************************************
// データはデフォルトで `SDL_GetPrefPath("jsengine","jsengine")` 配下の
// localStorage.json に JSON 形式で永続化される。

localStorage.setItem("key", "value");           // 値を保存（自動永続化）
localStorage.getItem("key");                    // => "value" | null
localStorage.removeItem("key");                 // キーを削除（自動永続化）
localStorage.clear();                           // 全データ削除（自動永続化）
localStorage.key(0);                            // => インデックス指定でキー名取得 | null
localStorage.length;                            // => 保存されているキーの数

// --- localStorage.setPath(orgName, appName) - jsengine 拡張 ---
// 保存先ディレクトリを SDL_GetPrefPath(orgName, appName) で得たパスに切り替え、
// メモリ上のデータを新パスのファイルから読み直す。 アプリケーションごとに
// 保存域を分けたい場合 (例: RPG Maker MV プロジェクトを gameTitle で分離する
// ケース) は **main.js 冒頭で setItem 等より前に呼ぶ**。 切り替え後に書いた
// データは新パスに書かれ、 デフォルトパスのデータは置き去りになる。
//   localStorage.setPath("jsengine_rpgmv", "Project1");
//   // → %APPDATA%/jsengine_rpgmv/Project1/localStorage.json に切り替わる

// ************************************************************
// File System Access API（同期版・ブラウザ互換構造）
// ************************************************************
// SDL3 のファイル関数を使用。パスは fs.basePath (-data で渡したフォルダ、既定は data/) からの相対か、絶対パス。

// --- 基準になるフォルダ (読み取り用。どれも絶対パスで末尾に区切りつき) ---
fs.basePath;   // 相対パスの基準
fs.prefPath;   // ユーザーごとの保存先 (localStorage.json もここ。Windows なら %APPDATA%/jsengine/jsengine/)
fs.tempPath;   // 一時ファイル用。組み込む側が渡したときだけ入る (通常の実行では空文字列)

// --- ショートカット関数 ---
fs.readText("path/to/file.txt");                        // => string（ファイル全体を読み込み）
fs.readBinary("path/to/file.bin");                      // => ArrayBuffer
fs.writeText("path/to/file.txt", "content");            // テキストを書き込み
fs.writeBinary("path/to/file.bin", buf);                // ArrayBuffer / TypedArray を書き込み (TypedArray は offset/length を尊重)
fs.exists("path/to/file.txt");                          // => boolean
fs.stat("path/to/file.txt");                            // => { type, size, createTime, modifyTime, accessTime } | null
                                                        //    type: "file" | "directory" | "other"
fs.mkdir("path/to/dir");                                // ディレクトリ作成（親も含む）
fs.remove("path/to/file.txt");                          // ファイルまたは空ディレクトリを削除
fs.rename("old/path", "new/path");                      // 名前変更 / 移動

// --- ネイティブファイルダイアログ (jsengine 拡張、デスクトップのみ) ---
// SDL_ShowOpenFileDialog の Promise ラッパ。選択で絶対パス、キャンセルで null。
// filters は省略可。pattern は拡張子を ';' 区切り ("*" で全ファイル)。
// ダイアログは同時に 1 つまで (2 重に開くと throw)。
fs.showOpenFileDialog([
    { name: "PSD ファイル", pattern: "psd" },
    { name: "すべてのファイル", pattern: "*" }
]).then(function(path) {
    if (path) { var buf = fs.readBinary(path); /* 絶対パスもそのまま読める */ }
});

// --- FileSystemFileHandle ---
var fileHandle = fs.getFileHandle("path/to/file.txt");               // 既存ファイルを取得
var fileHandle = fs.getFileHandle("path/to/file.txt", {create:true});// なければ作成

fileHandle.kind;      // "file"
fileHandle.name;      // ファイル名

var file = fileHandle.getFile();    // File オブジェクトを取得
file.name;                          // ファイル名
file.size;                          // バイトサイズ
file.text();                        // => string（全テキスト読み込み）
file.arrayBuffer();                 // => ArrayBuffer（全バイナリ読み込み）

var writable = fileHandle.createWritable();   // WritableStream を取得
writable.write("text data");                  // 文字列を追加
writable.write(arrayBuffer);                  // バイナリを追加
writable.close();                             // ファイルに書き出し

// --- FileSystemDirectoryHandle ---
var dirHandle = fs.getDirectoryHandle("path/to/dir");               // 既存ディレクトリ
var dirHandle = fs.getDirectoryHandle("path/to/dir", {create:true});// なければ作成

dirHandle.kind;       // "directory"
dirHandle.name;       // ディレクトリ名

var entries = dirHandle.entries();                      // => [[name, handle], ...]
                                                        //    handle は FileHandle or DirectoryHandle
var sub = dirHandle.getFileHandle("file.txt");           // 子ファイルを取得
var sub = dirHandle.getFileHandle("file.txt", {create:true});
var sub = dirHandle.getDirectoryHandle("subdir");        // 子ディレクトリを取得
var sub = dirHandle.getDirectoryHandle("subdir", {create:true});
dirHandle.removeEntry("file.txt");                       // 子エントリを削除

// ************************************************************
// イベントシステム（ブラウザ互換）
// ************************************************************
addEventListener("eventType", callback);    // イベントリスナー登録
removeEventListener("eventType", callback); // イベントリスナー解除

// --- KeyboardEvent ("keydown", "keyup") ---
addEventListener("keydown", function(e) {
    e.type;      // "keydown"
    e.key;       // "a", "Enter", "ArrowLeft", "Shift", "Control", "Alt", "Meta", ...
    e.code;      // "KeyA", "Enter", "ArrowLeft", "ShiftLeft", "ControlRight", ...
    e.keyCode;   // SDL_Keycode 値（レガシー互換）
    e.altKey;    // boolean
    e.ctrlKey;   // boolean
    e.shiftKey;  // boolean
    e.metaKey;   // boolean (Windows/Command キー)
    e.repeat;    // boolean (キーリピート)
});

addEventListener("keyup", function(e) {
    // keydown と同じプロパティ（repeat は常に false）
});

// --- MouseEvent ("mousedown", "mouseup", "mousemove") ---
addEventListener("mousedown", function(e) {
    e.type;       // "mousedown"
    e.clientX;    // マウス X 座標（ウィンドウ内ピクセル）
    e.clientY;    // マウス Y 座標（ウィンドウ内ピクセル）
    e.button;     // 0=左, 1=中, 2=右, 3=X1, 4=X2
    e.buttons;    // 押下中ボタンのビットマスク
    e.movementX;  // X 移動量
    e.movementY;  // Y 移動量
    e.altKey;     // boolean
    e.ctrlKey;    // boolean
    e.shiftKey;   // boolean
    e.metaKey;    // boolean
});

addEventListener("mouseup", function(e) {
    // mousedown と同じプロパティ
});

addEventListener("mousemove", function(e) {
    // mousedown と同じプロパティ（movementX/Y に前フレームからの差分）
});

// --- WheelEvent ("wheel") ---
addEventListener("wheel", function(e) {
    e.type;       // "wheel"
    e.deltaX;     // 横スクロール量（ピクセル近似）
    e.deltaY;     // 縦スクロール量（下方向が正、ピクセル近似）
    e.deltaZ;     // 常に 0
    e.deltaMode;  // 常に 0 (DOM_DELTA_PIXEL)
    e.clientX;    // マウス X 座標
    e.clientY;    // マウス Y 座標
    e.altKey;     // boolean
    e.ctrlKey;    // boolean
    e.shiftKey;   // boolean
    e.metaKey;    // boolean
});

// --- PointerEvent ("pointerdown", "pointermove", "pointerup", "pointercancel") ---
// マウス/タッチ両方を統一的に扱える Pointer Events 仕様。C++ 側で mouse*/touch* と
// 並行してネイティブ発火する 。
// pointerover / pointerout / pointerupoutside / pointerleave / pointerenter /
// gotpointercapture / lostpointercapture は未発火 (shim 側で登録を no-op で吸収)。
addEventListener("pointerdown", function(e) {
    // MouseEvent のプロパティ (clientX/Y, button, buttons, movement*, modifier keys) を全て継承
    e.pointerId;          // マウス=1, タッチ=fingerID+2 (衝突回避)
    e.pointerType;        // "mouse" | "touch"
    e.isPrimary;          // 主要ポインタか (常に true)
    e.pressure;           // 0.0 ~ 1.0 (mouse=0.5 押下中/0.0 通常, touch=実際の force)
    e.tangentialPressure; // 0.0 (ペン専用、未対応)
    e.width;              // 接触面サイズ (常に 1.0)
    e.height;             // 同上
    e.tiltX; e.tiltY;     // スタイラスティルト (常に 0)
    e.twist;              // スタイラスツイスト (常に 0)
});

addEventListener("pointermove", function(e) { /* pointerdown と同じ */ });
addEventListener("pointerup",   function(e) { /* pointerdown と同じ。pressure=0 */ });
addEventListener("pointercancel", function(e) { /* タッチキャンセル時のみ発火 */ });

// --- GamepadEvent ("gamepadconnected", "gamepaddisconnected") ---
// SDL3 の SDL_Gamepad 経由でコントローラ接続/切断を検出。e.gamepad に Gamepad オブジェクト。
addEventListener("gamepadconnected", function(e) {
    console.log("Gamepad connected:", e.gamepad.id, "index=" + e.gamepad.index);
});

// --- navigator.getGamepads() ---
// 接続中のゲームパッドを poll する。スロット順 (index) 配列。未接続位置は null。
var pads = navigator.getGamepads();   // (Gamepad | null)[]
if (pads[0]) {
    var p = pads[0];
    p.id;            // "Xbox Series Controller" 等
    p.index;         // 0..n-1
    p.connected;     // true
    p.timestamp;     // 接続時刻 (ms, performance.now ベース)
    p.mapping;       // "standard" 固定
    p.axes;          // 数値配列 [-1.0..1.0]: [LX, LY, RX, RY]
    p.buttons;       // ボタン配列 (W3C 標準 17 個):
                     //   0=A 1=B 2=X 3=Y 4=LB 5=RB 6=LT 7=RT
                     //   8=Back 9=Start 10=L3 11=R3
                     //   12=Up 13=Down 14=Left 15=Right 16=Guide
    p.buttons[0].pressed;   // boolean
    p.buttons[0].value;     // 0.0 ~ 1.0 (LT/RT は連続値、他は 0 / 1)
    p.buttons[0].touched;   // = pressed
}

// --- TouchEvent ("touchstart", "touchmove", "touchend", "touchcancel") ---
addEventListener("touchstart", function(e) {
    e.type;                        // "touchstart"
    e.touches;                     // Touch オブジェクトの配列
    e.changedTouches;              // 変更のあった Touch の配列
    e.touches[0].identifier;       // タッチ識別子
    e.touches[0].clientX;          // X 座標（ウィンドウ内ピクセル）
    e.touches[0].clientY;          // Y 座標（ウィンドウ内ピクセル）
    e.touches[0].pageX;            // = clientX
    e.touches[0].pageY;            // = clientY
    e.touches[0].force;            // 圧力（0.0 ~ 1.0）
});

addEventListener("touchmove", function(e) {
    // touchstart と同じプロパティ
});

addEventListener("touchend", function(e) {
    // touches は空配列、changedTouches に離れた指の情報
});

addEventListener("touchcancel", function(e) {
    // touchend と同じ構造
});

// ************************************************************
// WebGL 2.0 互換 API（グローバル gl オブジェクト）
// ************************************************************
//
// WebGL2RenderingContext 互換。GLES 3.0 にマッピングされている。
// シェーダは "#version 300 es" を使用する。
//
// 対応機能カテゴリ:
//
//   コンテキスト情報
//     getContextAttributes, isContextLost, getSupportedExtensions,
//     getExtension, getParameter, getError
//
//   シェーダ / プログラム
//     createShader, deleteShader, shaderSource, compileShader,
//     getShaderParameter, getShaderInfoLog, getShaderSource, isShader,
//     createProgram, deleteProgram, attachShader, detachShader,
//     linkProgram, useProgram, validateProgram, isProgram,
//     getProgramParameter, getProgramInfoLog,
//     bindAttribLocation, getAttribLocation, getUniformLocation,
//     getActiveAttrib, getActiveUniform
//
//   バッファ (VBO/IBO/UBO)
//     createBuffer, deleteBuffer, isBuffer, bindBuffer,
//     bufferData, bufferSubData
//
//   テクスチャ (2D/3D/CubeMap/2DArray)
//     createTexture, deleteTexture, isTexture, bindTexture,
//     activeTexture, texParameteri, texParameterf,
//     texImage2D, texSubImage2D, texImage3D,
//     texStorage2D, texStorage3D,
//     copyTexImage2D, copyTexSubImage2D,
//     generateMipmap, pixelStorei, readPixels
//     ※ pixelStorei(UNPACK_PREMULTIPLY_ALPHA_WEBGL, true) は本物処理。
//        source が straight alpha (= HTMLCanvasElement 以外、 Image 等) の場合
//        CPU 側で premultiply してから glTexImage2D に渡す。 Canvas は既に
//        premultiplied (Canvas2D._getRGBA 由来) なので二重適用しない。
//        UNPACK_FLIP_Y_WEBGL / UNPACK_COLORSPACE_CONVERSION_WEBGL は no-op。
//
//   フレームバッファ / レンダーバッファ
//     createFramebuffer, deleteFramebuffer, isFramebuffer, bindFramebuffer,
//     framebufferTexture2D, framebufferRenderbuffer, checkFramebufferStatus,
//     createRenderbuffer, deleteRenderbuffer, isRenderbuffer, bindRenderbuffer,
//     renderbufferStorage, drawBuffers, blitFramebuffer
//
//   VAO (Vertex Array Object)
//     createVertexArray, deleteVertexArray, isVertexArray, bindVertexArray
//
//   頂点属性
//     enableVertexAttribArray, disableVertexAttribArray,
//     vertexAttribPointer, vertexAttribIPointer, vertexAttribDivisor,
//     vertexAttrib1f, vertexAttrib2f, vertexAttrib3f, vertexAttrib4f
//
//   Uniform
//     uniform[1234][fi](location, ...)        — スカラー
//     uniform[1234][fiu]v(location, array)     — ベクトル/配列 (TypedArray または plain Array)
//     uniformMatrix[234]fv(location, transpose, array)
//     uniformMatrix[2x3|2x4|3x2|3x4|4x2|4x3]fv(location, transpose, array)
//     ※ array 引数は TypedArray / ArrayBuffer / plain Array いずれも可。
//        bufferData / bufferSubData / clearBuffer*v も同様。
//
//   描画
//     drawArrays, drawElements,
//     drawArraysInstanced, drawElementsInstanced
//
//   ステート管理
//     enable, disable, isEnabled, viewport, scissor
//
//   クリア
//     clearColor, clearDepth, clearStencil, clear,
//     clearBufferfv, clearBufferiv, clearBufferuiv, clearBufferfi
//
//   カラー / 深度 / ステンシル
//     colorMask, depthMask, depthFunc, depthRange,
//     blendFunc, blendFuncSeparate, blendEquation, blendEquationSeparate, blendColor,
//     stencilFunc, stencilFuncSeparate, stencilMask, stencilMaskSeparate,
//     stencilOp, stencilOpSeparate
//
//   ラスタライザ
//     cullFace, frontFace, lineWidth, polygonOffset, sampleCoverage
//
//   Uniform Block
//     getUniformBlockIndex, uniformBlockBinding,
//     bindBufferBase, bindBufferRange
//
//   Transform Feedback
//     createTransformFeedback, deleteTransformFeedback, bindTransformFeedback,
//     beginTransformFeedback, endTransformFeedback, transformFeedbackVaryings
//
//   Query
//     createQuery, deleteQuery, beginQuery, endQuery
//
//   Sampler
//     createSampler, deleteSampler, bindSampler,
//     samplerParameteri, samplerParameterf
//
//   その他
//     hint, flush, finish
//
// 定数は WebGL 2.0 仕様に準拠（gl.TRIANGLES, gl.TEXTURE_2D, gl.FLOAT 等）。
// 詳細は MDN WebGL2RenderingContext リファレンスを参照。

// ************************************************************
// PocketJS の UI（グローバル PocketUI クラス）
// ************************************************************
// PocketJS (TSX/Solid) でコンパイルした UI パッケージ (.pkb) を動かして描く。
// 文字は glyphware (吉里吉里Z と同じフォントエンジン) で組む。 typeof PocketUI で有無を確かめる。
var ui = new PocketUI("hello.pkb", { fonts: ["Noto Sans JP", "fonts/x.ttf", ...] }); // fonts はフォールバックの順 (名前かパス)
// fonts を省くと Canvas2D.loadFont で登録済みの全フォントを登録順に使う
// オプション draw (既定 true): ui.draw で直接描く。 texture (既定 false): CPU のラスタも動かし ui.data / ui.texture を出す
//   new PocketUI("hello.pkb", { texture: true, draw: false });   // テクスチャだけ (pixi.js などに貼る用)
ui.width; ui.height;                   // UI の論理サイズ。 ホスト契約は 640x360 (pocket/host) と 1280x720 (pocket/host_hd) の 2 つで、
                                       // .pkb が作られた方を自動で選ぶ (pocket.host.config.ts の host で決まる)
// update(dt) の中で:
ui.buttons = PocketUI.BUTTON_DOWN | PocketUI.BUTTON_CIRCLE;   // 押されているボタン (ビットの和)
//   BUTTON_UP / DOWN / LEFT / RIGHT / CIRCLE (決定) / CROSS (取消) / START / SELECT
//   BUTTON_TRIANGLE / SQUARE / L / R (UI 側では BTN.TRIANGLE / SQUARE / LTRIGGER / RTRIGGER)
ui.setPointer(x, y, down);             // UI の論理座標でのマウス (押していなくても毎フレーム渡す。 down = 左ボタン)
ui.scroll(dx, dy);                     // ホイールの量 (UI の論理 px、 dy が正で下へ = WheelEvent.deltaY と同じ向き。 次の tick まで足し込む)
//   UI 側は pocket.host.config.ts の features に "input.pointer" (ホイールは "input.scroll" も) が要る。
//   押下はタッチと同じ扱いで、 focusable な View の onPress がクリックで呼ばれる。 PocketApp はこの 2 つを済ませる
ui.tick();                             // 1 フレーム進める
var line = ui.receive();               // UI から届いた JSON 1 行 (無ければ null)。 while で全部読む
ui.post(JSON.stringify({ type: "state", value: {...} }));  // UI へ 1 行 (UI 側 connectOverlay の形)
// render() の中で:
ui.draw(x, y, scale);                  // 今の描画先へ scale 倍で (拡大しても文字はにじまない)
//   いま bind されている GL のフレームバッファ・ビューポート (左上原点) へ。 GL の状態は描いたあと戻すので
//   WebGL / pixi.js / three.js の描画の間に挟んでよい。 draw: false なら何もせず false
ui.texture;                            // texture: true のとき: UI の論理サイズの WebGL テクスチャ ({_id}、 RGBA、 1 行目が上)。
                                       // 読むたびに変わった範囲だけ送る。 それ以外は null
ui.data;                               // texture: true: 論理サイズの RGBA 画像 (ArrayBuffer の写し)。 それ以外は null
ui.transparent = true;                 // 背景の不透明な黒を描かず、 下の画面に重ねる (new の { transparent: true } でも)
ui.stats;                              // 直近の draw の { items, vertices, skipped }
ui.close();                            // すぐ手放す (しなくても GC で手放す)
// 利用例: samples/pocket_hello/main.js (UI ソースは samples/pocket_hello/ui/、 tools/build_pocket_ui.ps1 (Linux / macOS は tools/build_pocket_ui.sh) で .pkb を作る)
//
// 定型をまとめた部品 data/utils/pocket_app.js (loadScript で globalThis.PocketApp):
//   var app = new PocketApp("pocket/showcase.pkb", { transparent: false, onMessage: function (msg) { ... } });
//   update: app.update();   // キー・マウス・タッチ・ゲームパッドを渡して 1 フレーム進め、 届いた行を onMessage へ
//   render: app.draw();     // 画面いっぱい (縦横比を保って中央) に描く
//   app.send({ ... });      // {"type":"state","value":...} で UI へ
//   app.active = false;     // 入力を渡さない (上にメニューを重ねている間など)
//   app.draw(x, y, scale);  // 場所と倍率を自分で決めて描く (マウスの座標もこれに合わせて換算される)
//   app.fit();              // 引数なしの draw() が使う配置 { x, y, scale } を計算する
//   app.close();            // 手放す
//   PocketApp.available;    // このビルドで PocketUI が使えるか (使えないときに new すると throw)
//   PocketApp.releaseAll(); // 押しっぱなしのキー・マウスを離したことにする (画面を切り替えた直後など)
//   入力の割り当て: 矢印・WASD = 十字、 Enter・Space = ○、 Esc・Backspace = ×、 Q・PageUp = L、 E・PageDown = R、
//                   Z = □、 X = △、 F1 = START、 F2 = SELECT / パッド: A = ○、 B = ×、 X = □、 Y = △、 LB・RB = L・R
//   タッチ: 最初の 1 本の指をマウスの左ボタンと同じに渡す (離したらポインタは画面の外へ)
//   右クリック: { rightButton: "BUTTON_CROSS" } を渡すと、 そのボタンを押したことにする
// デモ一覧のメニュー data/utils/pocket_menu.js (globalThis.PocketMenu、 UI は pocket/ui/demo_menu):
//   PocketMenu.init({ title, items: [{ id, key, label, desc }], current: () => id, onSelect: (id) => ... });
//   update の最後に PocketMenu.update()、 render の最後に PocketMenu.render()。 Tab で開閉 (isOpen() の間は自前のキー処理を止める)
//   PocketMenu.open() / close() / toggle() / select(id)、 PocketMenu.available (このビルドで使えるか)
// 凝った例: samples/pocket_showcase (タブ・円弧ゲージ・スライダー・スイッチ・ダイアログ・トースト)
//          samples/pocket_adv (1280x720 の ADV 画面一式: タイトル・本文ウィンドウ・選択肢・履歴・セーブ/ロード・設定・確認ダイアログ。
//          UI は transparent で、 下に main.js が場面を描く)
// UI の作り方 (TSX/Solid、 .pkb のビルド) は docs/pocketjs_guide.md

// ************************************************************
// 動画再生 (WebM / VP8 / VP9 / Vorbis / Opus)
// ************************************************************
//
// CMake オプション `JSENGINE_USE_MOVIE_PLAYER` (default ON) で有効化。
// wamsoft/movie-player + libvpx + libvorbis + libopus を内部で使用。
// 音声は内部の SDLAudioSink が SDL_AudioStream へ直接流す。

// --- グローバル MoviePlayer クラス (jsengine 拡張) ---
var mp = new MoviePlayer("path/to/video.webm");                  // 既定: rgba, loop=false, volume=1
var mp = new MoviePlayer("video.webm", { loop: true, volume: 0.5 });

// colorFormat オプションで YUV plane 経路に切替可能 (movie-player の新 plane API 使用)。
// "rgba" (default): decoder 側 で YUV→RGBA 変換済み、 mp.data に packed RGBA を 1 plane で公開。
//                   余計な memcpy 無しで host バッファに直書込みする高速経路。
// "i420": Y/U/V 3 plane (Y=W×H, U,V=W/2×H/2 の 8bit 単一チャネル)。 mp.planes / mp.getPlane(i) で取得。
// "nv12": Y + UV interleaved 2 plane (UV plane は 2 byte/pixel)。
// "nv21": Y + VU interleaved 2 plane。
var mpYuv = new MoviePlayer("video.webm", { colorFormat: "i420", loop: true });
mpYuv.colorFormat;       // => "i420"
mpYuv.planeCount;        // => 3
var planes = mpYuv.planes;          // => [{width,height,data}, ...] (RGBA mode は 1 要素)
var Y = mpYuv.getPlane(0);          // 単一 plane 取得 (planes 配列を毎フレーム作るより安い)

// YUV plane を WebGL に upload (3 つの単一チャネルテクスチャ)
// 注: GLES3 では sized internalformat 必須 (gl.R8 = 0x8229)
gl.bindTexture(gl.TEXTURE_2D, yTex);
gl.texImage2D(gl.TEXTURE_2D, 0, gl.R8, Y.width, Y.height, 0, gl.RED, gl.UNSIGNED_BYTE, Y.data);
// 同様に U / V を別テクスチャに上げ、 fragment shader で YUV→RGB 合成する
//   y = texture(uY, uv).r;  u = texture(uU, uv).r - 0.5;  v = texture(uV, uv).r - 0.5;
//   r = y + 1.5748*v;  g = y - 0.1873*u - 0.4681*v;  b = y + 1.8556*u;  (BT.709 limited range)
//
// 注意: VP9 decoder は coded (stride-padded) 幅で plane を出すので、 plane.width が
//   videoWidth より大きい場合がある (例: 1920 → 1984)。 shader 側で uv 座標を
//   videoWidth/plane.width で normalize するか、 plane.width をテクスチャ幅として
//   使い、 描画 quad の UV 範囲を制限する。

mp.play();          // 引数 true で loop ON にして再生 (= mp.play(true))
mp.pause();         // 一時停止 (※ state 反映は非同期: 同フレーム内に mp.paused を読んでも
                    //   まだ false のことがある。 1 フレーム待ってから判定するのが安全)
mp.resume();        // pause からの再開
mp.stop();          // 停止 (Seek(0) ではなく STOP 状態へ)
mp.seek(12.5);      // 秒指定の seek (前のキーフレームに snap される ※ Cue 間隔次第)

mp.width;           // 動画ピクセル幅 (videoWidth と同値)
mp.height;          // 動画ピクセル高さ (videoHeight と同値)
mp.videoWidth;      // HTMLVideoElement 互換 alias
mp.videoHeight;
mp.duration;        // 秒 (Number)
mp.currentTime;     // 現在再生位置 (秒、 setter で seek)
mp.paused;          // bool
mp.ended;           // bool (再生完了状態)
mp.loop;            // bool getter/setter
mp.volume;          // 0..1 getter/setter

// 最新フレームの RGBA を ArrayBuffer で取得。 texImage2D に渡せる。
var rgba = mp.data;   // ArrayBuffer (length = width*height*4) or null
gl.bindTexture(gl.TEXTURE_2D, tex);
gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, mp.width, mp.height, 0, gl.RGBA, gl.UNSIGNED_BYTE, mp);
// ↑ `mp` を直接渡す (qjs_get_pixels が mp.data を読む)。 width/height は明示指定。
// 二回目以降は同じテクスチャに texSubImage2D で更新する方が効率的:
gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, mp.width, mp.height, gl.RGBA, gl.UNSIGNED_BYTE, mp);

// --- ブラウザ互換 HTMLVideoElement (sim) ---
// 内部で MoviePlayer を生成して透過的にラップ。 既存ブラウザコード (pixi の video texture
// 等) がそのまま動く。
var video = document.createElement("video");
video.src = "path/to/video.webm";   // ← この時点で内部 MoviePlayer 生成
video.loop = true;
video.volume = 0.7;
video.play();                        // Promise を返す (resolved)
video.addEventListener("loadedmetadata", function(){ console.log("got", video.videoWidth); });
video.addEventListener("ended", function(){ console.log("done"); });
gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, video);
// MoviePlayer 未ビルド時 (JSENGINE_USE_MOVIE_PLAYER=OFF) は HTMLVideoElement は no-op シム
// として動き、 src 設定しても再生されない。 canPlayType() が "" を返すので feature 検出可。

// --- 使用例 (Demo 13) ---
// data/main_gles.js の Demo 13 が実例:
//   - \\ (Backslash) で Demo 13 起動: data/title.webm を全画面クワッドに texImage2D で表示
//   - Shift + \\ で native (new MoviePlayer) と sim (HTMLVideoElement.src) を切替

// ************************************************************
// 内蔵 sysinit.js (ブラウザシム、 自動評価)
// ************************************************************
//
// jsengine はビルド時に src/sysinit.js を unsigned char 配列として
// 取り込み、 main.js のロード前に自動評価する。 アプリ側で明示的に
// loadScript で呼ぶ必要はない。 内容:
//   window, document (createElement / fonts / body / head / documentElement),
//   navigator, location (search/hash/host/origin), screen,
//   HTMLCanvasElement (getContext("2d") で Canvas2D、 "webgl" / "webgl2" で gl を返す),
//   HTMLVideoElement / HTMLAudioElement / Audio (no-op シム、 再生は不可),
//   Image (createImageBitmap ベース),
//   WebGLRenderingContext / WebGL2RenderingContext,
//   XMLHttpRequest (responseType="arraybuffer" は fs.readBinary を使用),
//   fetch (fs.readText ベース),
//   Event, CustomEvent, URL, webkitAudioContext エイリアス,
//   Object.getOwnPropertyDescriptors ポリフィル
//
// 開発時オプション:
//   jsengine -sysinit <path>          // 内蔵ではなく外部ファイルから読む (リビルド不要)
//   jsengine -sysinit src/sysinit.js  // src/ の最新を即反映する典型用法
//
// 使用方法:
//   loadScript("lib/pixi.min.js");  // pixi.js v7.4.3 動作確認済み
//   var THREE = loadModule("lib/three.module.min.js");  // three.js r176 (ESM)

// ************************************************************
// オプショナル: JS フレームワーク（data/framework/）
// ************************************************************
// ゲーム制作の boilerplate を減らす薄い土台。loadScript で読み込むと
// globalThis に Scene / SceneManager / Input / Assets / SoundManager /
// SaveData / I18n / PerfHud が登録される。Demo 11 が利用例。
//
// 推奨ロード順 (依存関係順):
//   (ブラウザシムは内蔵なので polyfill.js / browser_shim.js は要らない)
//   loadScript("lib/pixi.min.js");                  // assets_ext / ui_effects は PIXI に依存
//   loadScript("lib/pixi-ui-deps-shim.js");          // typed-signals + tweedle 実装
//   loadScript("lib/pixi-ui.js");                    // FancyButton / Slider / ProgressBar 等
//   loadScript("framework/scene_manager.js");
//   loadScript("framework/input_action.js");
//   loadScript("framework/assets_ext.js");
//   loadScript("framework/sound_manager.js");        // assets_ext.js の後
//   loadScript("framework/save_data.js");
//   loadScript("framework/i18n.js");
//   loadScript("framework/perf_hud.js");             // PIXI overlay 利用なら PIXI 後
//   loadScript("framework/ui_effects.js");           // PIXI + tweedle 必須
//
// --- SceneManager (Cocos2d Director 風) ---
// class MyScene extends Scene {
//     enter(args) {}   // push / replace で 1 回
//     exit() {}        // pop / replace で 1 回
//     pause() {}       // 上に別シーンが push された時
//     resume() {}      // 上のシーンが pop された時
//     update(dt) {}    // 毎フレーム (上位の pauseBelow で止まる)
//     render() {}      // 毎フレーム (上位の hideBelow で隠れる)
//     handleEvent(e) {} // 最上位シーンのみ
// }
// SceneManager.push(scene, args, opts);    // opts: { pauseBelow, hideBelow }
// SceneManager.pop();
// SceneManager.replace(scene, args, opts);
// SceneManager.clear();                    // 全シーン破棄 (Demo 切替時など、各 exit が走る)
// SceneManager.top();
// SceneManager.count();                    // スタック深さ (leak 監視用)
//
// // フェード遷移 (tweedle_js が必要)
// SceneManager.transitionTarget = sceneRoot;  // 起動時 1 回。fade 対象 (alpha を弄る)
// await SceneManager.replaceWithFade(new NextScene(), { duration: 400 });
// await SceneManager.pushWithFade(new ModalScene(), { duration: 300 });
// SceneManager.isTransitioning();          // 遷移中なら true (ボタン連打防止に使う)
//
// SceneManager.update(dt);                 // 毎フレーム呼ぶ
// SceneManager.render();
// SceneManager.handleEvent(e);
//
// --- Input (Unity InputAction 風) ---
// Input.bind("jump", ["Space", "Gamepad:A"]);
// Input.bind("left",  ["ArrowLeft",  "KeyA", "Gamepad:DpadLeft",  "Gamepad:LeftStickLeft"]);
// Input.bind("right", ["ArrowRight", "KeyD", "Gamepad:DpadRight", "Gamepad:LeftStickRight"]);
// Input.addBinding("jump", "KeyZ");        // 今の割り当てに 1 つ足す (bind は置き換え)
// Input.unbind("jump");                    // 割り当てを消す
// Input.update();                          // 毎フレーム呼ぶ
// Input.isPressed("jump");
// Input.isJustPressed("jump");
// Input.isJustReleased("jump");
// Input.getValue("right") - Input.getValue("left");   // -1..1 の合成
// Input.getValue("Gamepad:LeftStickX 等の full-axis bind"); // -1..1 を直接
// source 文字列: KeyboardEvent.code ("KeyA", "Space", ...),
//   "Mouse:Left" / "Mouse:Middle" / "Mouse:Right",
//   "Gamepad:A" / "B" / "X" / "Y" / "LB" / "RB" / "LT" / "RT" / "Back" / "Start" /
//     "L3" / "R3" / "DpadUp" / "DpadDown" / "DpadLeft" / "DpadRight" / "Guide",
//   "Gamepad:LeftStickX" / "LeftStickY" / "RightStickX" / "RightStickY" (full-axis -1..1),
//   "Gamepad:LeftStickUp" / "LeftStickDown" / "LeftStickLeft" / "LeftStickRight" 等 (半軸 0..1)
// 注: 1 source あたり +/- 両方向を持つキー組合せ ("ArrowLeft|ArrowRight" 等の構文) は無い。
//     方向別アクションに分けて getValue の差分を取るパターンが標準。
//
// キーバインド設定 UI (リバインドフロー) 用:
//   var src = await Input.captureNext();                     // 次の 1 入力を待つ
//   var src = await Input.captureNext({ timeoutMs: 5000 });  // timeout 付き
//   var src = await Input.captureNext({ cancelOnEsc: false }); // Esc も普通の入力として扱う
//   Input.captureCancel();                                   // 進行中の capture を null で解決
//   // src 例: "KeyZ" / "Mouse:Left" / "Gamepad:A" / "Gamepad:LeftStickRight" / null (キャンセル/timeout)
//   // 注: 開始時点で押されているキー/ボタンは「離して再プレス」しないと拾われない
//
//   var snap = Input.snapshotBindings();        // 現在のバインドの deep copy
//   Input.restoreBindings(snap);                // snapshot から一括復元
//   var json = Input.serialize();               // localStorage 保存用
//   Input.deserialize(json);                    // 起動時に復元
//
// --- Assets (PIXI.Assets 拡張 + 音声プリローダ + AudioGroup) ---
// フォント (.ttf .otf) は PIXI.Assets の LoadParser として登録され、
// Canvas2D.loadFont を呼んで family/style を返す。
//   PIXI.Assets.add({ alias: "ui_font", src: "fonts/Roboto.ttf" });
//   await PIXI.Assets.load("ui_font");
//   var info = PIXI.Assets.get("ui_font");   // { url, family, style }
//   ctx.font = "24px " + info.family;
//
// 音声 (.mp3 .wav .ogg .flac .opus .m4a) は PIXI.Assets を経由せず
// 自前 fetch + decodeAudioData でプリロードする (PIXI v7 のリゾルバが
// ブラウザ標準 URL コンストラクタに依存しており jsengine のシムと非互換のため):
//   await Assets.preloadAudio({ bgm: "bgm.mp3", se_ok: "se/ok.wav" });
//   var buf = Assets.getAudio("bgm");       // AudioBuffer
//   Assets.play("bgm", { loop: true, volume: 0.5, group: Assets.bgmGroup });
//   Assets.unloadAudio("bgm");              // 個別解放
//   Assets.unloadAllAudio();                // 全解放 (Demo 切替時等)
//   Assets.audioBufferCount();              // キャッシュ件数 (PerfHud 等の監視用)
//   Assets.listAudioAliases();              // [alias, ...]
//
// 出力経路:
//   source ──┬─ bgmGroup ─┐
//            └─ seGroup ──┴── ctx master (= AudioEngine master) ── destination
//   - master 音量: Assets.audioContext.masterVolume = 0..1
//   - BGM 音量:    Assets.bgmGroup.volume          = 0..1
//   - SE 音量:     Assets.seGroup.volume           = 0..1
//
// --- SoundManager (BGM クロスフェード / SE) ---
// SoundManager.playBgm(alias, { fadeIn, volume });
//   - 同 alias を再生中なら no-op、別 alias ならクロスフェード (BGM 用 localGain 経由)
//   - 実 audio 経路は Assets.bgmGroup に attach
// SoundManager.stopBgm(fadeOut);
// SoundManager.pauseBgm(level, dur);   // ダッキング (Pause メニュー等)
// SoundManager.resumeBgm(dur);
// SoundManager.playSe(alias, { volume });   // Assets.seGroup に attach するだけ
// SoundManager.tick();                  // AudioGroup ベース化で no-op に。互換のため残置
//
// --- Demo 11 が使う localStorage キー一覧 (参考) ---
// "demo11_volumes"  — { master, bgm, se } 各 0..1
// "demo11_locale"   — "en" | "ja" | "zh-CN"
// "demo11_keybinds" — Input.serialize() の出力
// "demo11:slot:N"   — SaveData のセーブスロット (N=0..2)
// "demo11:meta"     — SaveData の latestSlot 等
// "demo11:quick"    — SaveData の quick save (未使用)

// --- SaveData (localStorage 上のセーブスロット管理) ---
// SaveData.init({
//     namespace: "mygame",
//     slots: 3,
//     schemaVersion: 1,
//     migrate: function(data, fromVer, toVer) {     // 任意
//         // 旧スキーマから新スキーマへ変換 (null 返却で「読めない」扱い)
//         return data;
//     },
// });
//
// SaveData.save(slot, data, { label: "..." });      // スロットに保存
// var d  = SaveData.load(slot);                     // スロットから読込 (無ければ null)
// SaveData.delete(slot);                            // 削除
// SaveData.exists(slot);                            // 真偽
// SaveData.info(slot);                              // { exists, savedAt, label, schemaVersion }
// SaveData.list();                                  // info の配列 (各エントリに slot 番号も含む)
// SaveData.latestSlot();                            // 直近に save した slot (delete で追随、無ければ -1)
// SaveData.loadLatest();                            // { slot, data } or null (Continue 用)
//
// SaveData.quickSave(data, opts);                   // slot とは独立した 1 枠
// SaveData.quickLoad();
// SaveData.quickInfo();
// SaveData.quickDelete();
//
// SaveData.wipeAll();                               // 全消去 (デバッグ用)
//
// 内部キー: {namespace}:slot:{n} / {namespace}:quick / {namespace}:meta
// envelope: { version, savedAt, label, data }
// schemaVersion 不一致時に migrate が無ければ load は null を返す。
//
// --- I18n (文字列辞書 + ロケール切替) ---
// I18n.init({
//     defaultLocale: "en",
//     fallbackLocale: "en",          // 現在 locale でキーが見つからなければここを見る
//     locales: { en: {...}, ja: {...}, "zh-CN": {...} },
//     persistKey: "mygame_locale",   // 任意。localStorage キー
//     autoRestore: true,             // 起動時に persistKey から locale 復元
// });
//
// I18n.addLocale(locale, dict);                 // 辞書追加 (既存はマージ)
// I18n.setLocale(locale);                       // 切替 (onChange 発火、persistKey なら保存)
// I18n.getLocale();                             // "en"
// I18n.getAvailable();                          // ["en", "ja", "zh-CN"]
//
// I18n.t("menu.start");                         // "New Game"
// I18n.t("greet.hello", { name: "Alice" });     // "Hello, Alice!" (置換)
//
// I18n.onChange(callback);                      // locale 変更時に呼ばれる
// I18n.offChange(callback);
//
// 辞書はフラットなキー (例: "menu.start", "game.score_time") を推奨。
// 値内の {name} 形式は params.name で置換。見つからないキーは fallback → key そのまま。
//
// --- PerfHud (FPS / フレーム時間 / draw call の常駐 HUD) ---
// PerfHud.init({
//     instrumentGL: true,        // gl.drawArrays/Elements 系を monkey-patch して計測 (既定 true)
//     hotkey: "F3",              // false で無効化、別キー指定可 ("F2" 等)
// });
// PerfHud.attachPixi(pixiApp.stage, {
//     x: 8, y: 8,                 // 表示位置 (既定 8,8)
//     fontFamily: "Arial",        // 既定 "Arial" (jsengine では OpenSans に alias 済み)
//     fontSize: 14,               // 既定 14
//     fill: 0x00ff66,             // 文字色 (既定 緑)
// });
//
// // 毎フレーム:
// PerfHud.update(deltaMs);       // FPS / ms を集計、draw call をフレーム境界で確定
// /* ゲームの処理 */
// PerfHud.refresh();             // オーバーレイのテキスト/可視性を反映 (毎フレーム最上位に setChildIndex)
//
// PerfHud.setDetail(2);          // 0=off / 1=FPS のみ / 2=full
// PerfHud.toggle();              // 0→1→2→0 を循環 (F3 と同じ)
// PerfHud.getDetail() / PerfHud.isVisible();
// PerfHud.text();                // 現在の HUD 文字列 (改行入り、PIXI を使わない demo 向け)
// PerfHud.stats();               // { fps, ms, msMax1s, drawCalls } 生値
// PerfHud.set("Sources", 8);     // カスタム行 (Full 表示時のみ)
// PerfHud.unset("Sources");
// PerfHud.detach();              // pixiOverlay を親から外す (Demo 切替時等)
//
// --- UIEffects (tweedle + PIXI ベースの UI 演出ヘルパー) ---
// 前提: pixi-ui-deps-shim.js (tweedle 実装) と PIXI が先にロード済、
//       ホスト側が毎フレーム tweedle_js.Group.shared.update() を呼ぶこと。
//
// UIEffects.flash(container, { color, alpha, duration, easing, bounds });
//   container 全体を半透明色で覆い、フェードアウトで消す。タップフラッシュ等に。
//
// UIEffects.ripple(container, x, y, { color, startAlpha, maxRadius, duration, easing });
//   (x, y) から円を広げつつフェードアウト (Material Design 風)。
//
// UIEffects.bounce(target, { downScale, upScale, downDur, upDur, easing });
//   target.scale を down → up にバウンドさせる。FancyButton 無しの SimpleButton にも使える。
//
// UIEffects.toast(parent, "message", { duration, bgColor, textColor, fontSize, bottom });
//   下からスライドイン + 自動フェードアウトする通知ラベル。戻り値は生成 Container。
//
// 全ヘルパーは完了時に PIXI オブジェクトを自動 destroy する。
//
// --- tweedle_js (Tween 実装、pixi-ui-deps-shim.js が提供) ---
// 任意のオブジェクトの数値プロパティを時間補間する。pixi.ui FancyButton が内部で使う。
// new tweedle_js.Tween(target)
//     .to({ alpha: 0, x: 100 }, durationMs)
//     .delay(100)
//     .easing(tweedle_js.Easing.Cubic.Out)   // Linear/Quadratic/Cubic/Quartic/Sinusoidal/Exponential/Back/Elastic
//     .repeat(2)                              // n 回繰り返し
//     .yoyo(true)                             // 反転再生
//     .onStart(fn).onUpdate(fn).onComplete(fn).onStop(fn)
//     .chain(anotherTween)                    // 完了後に anotherTween.start()
//     .start();
// tweedle_js.Group.shared.update();           // 毎フレーム呼ぶ (これ呼ばないとアニメが進まない)
// tweedle_js.Group.shared.getAll();           // アクティブ Tween 一覧 (PerfHud で件数表示等)

// ************************************************************
// 内蔵 rpgmv_main.js (RPG Maker MV ブートストラップ)
// ************************************************************
//
// jsengine は src/rpgmv_main.js も内蔵しており、 `-rpgmv <project-path>`
// オプション指定時に main.js の代わりに ES Module として評価する。
// dataPath も同時に <project-path> に書き換わるので、 RPG MV プロジェクト
// フォルダ (data/System.json, js/, audio/, img/ などを含む) を渡すだけで
// そのまま起動できる (アプリ毎に main.js を用意しなくて良い)。
//
// 内容:
//   - System.json の gameTitle を読み、 localStorage.setPath("jsengine_rpgmv", title)
//     で SDL_GetPrefPath ベースの保存先を切り替え (ゲーム毎にセーブ分離)
//   - GameFont (fonts/mplus-1m-regular.ttf) を Canvas2D.loadFont で登録
//   - プロジェクト直下の index.html を読み、 <script src="..."> の列挙を
//     順に loadScript する (pixi-tilemap / pixi-picture の有無、 ファイル名
//     の差分等に追従)。 main.js / iphone-inline-video / plugins.js は bootstrap
//     側で扱うのでスキップ。 index.html が無いときは標準構成にフォールバック。
//   - WindowLayer / Graphics の jsengine 向けパッチを適用
//   - PluginManager.setup → SceneManager.run(Scene_Boot) で起動
//
// 使用例:
//   jsengine -rpgmv path/to/rpgmv-project
//   cd path/to/rpgmv-project && jsengine -rpgmv .

// ************************************************************
// REPL (Read-Eval-Print Loop)
// ************************************************************
//
// CMake オプション `JSENGINE_USE_REPL` (default ON) でビルド時に有効化。 二系統のチャネル:
//
// console REPL (`-repl`):
//   stdin から行を読み、 グローバルスコープで JS を評価して stdout に結果を返す。
//   メタコマンド:
//     .help            // ヘルプ
//     .clear           // multi-line 入力中のバッファ破棄
//     .quit / .exit    // jsengine 本体を終了
//   カッコ釣り合いの簡易判定で multi-line 入力に対応。
//
// file channel REPL (`-replfile <dir>`):
//   AI / 外部エージェントが console 経由でなく駆動するための ファイルチャネル。
//   プロトコル (lockstep, 1 件ずつ):
//     1. エージェント: UTF-8 の JS を <dir>/cmd.tmp に書き、 <dir>/cmd に rename。
//     2. jsengine:    <dir>/cmd を読取 → 削除 → メイン実行 → 結果 JSON を
//                     <dir>/resp.tmp に書いて <dir>/resp に rename。
//     3. エージェント: <dir>/resp を読取 → 削除 → 次コマンド。
//   結果 JSON: { "ok": bool, "result": "<text>", "error": "<msg>" }
//     result はオブジェクト/配列なら JSON.stringify(indent=2) で整形済、 プリミティブはそのまま。
//     例外時は error にメッセージ + stack。
//
// 併用される便利 API:
//   captureScreen(path)               // 現在の framebuffer を PNG に保存。 引数は basePath 相対 or 絶対パス
//   fs.writeBinary(path, ArrayBuffer) // 任意バイト列をファイル書き出し
//   fs.readBinary / readText / writeText
//
// AI 駆動の典型ループ (擬似):
//   1. cmd に JS 投入 (例: "_.canvasState = {...}")
//   2. resp で評価結果を確認
//   3. captureScreen("frame.png") で現状画面を取得 → AI が解析
//   4. 入力イベント発火等を JS で実行 (例: "dispatchEvent(new KeyboardEvent('keydown',{code:'Enter'}))")
//   5. ループ
//
// 使用例:
//   jsengine -repl                 // 対話 REPL
//   jsengine -replfile C:/tmp/ch   // AI 用 file channel
//   jsengine -repl -replfile C:/tmp/ch  // 両方
//
// 付属デモの確認用フック: globalThis.__demo (GPU 版) / PocketMenu.app / PocketApp の extraButtons
//   例: PocketMenu.open(); PocketMenu.app.extraButtons.add("BUTTON_DOWN")  // メニューを開いて ↓ を押したことに
//       PocketMenu.select(14)   // メニューで選んだのと同じ (デモの切り替え)
//   samples/pocket_showcase は globalThis.__showcase (app / log)
//   samples/pocket_adv は globalThis.__adv (app / game / settings / slots / log / screen)

// ************************************************************
// GLES 版と GPU 版の違い
// ************************************************************
//
//                     GLES 版 (既定)                     GPU 版 (JSENGINE_RENDER=GPU)
//   __RENDER__        "gles"                             "gpu"
//   描画 API          gl (WebGL 2.0 互換)                gpu (2D: 矩形・テクスチャ・メッシュ・行列・切り抜き)
//   描画の下回り      OpenGL ES 3.0                      SDL_GPU (Vulkan / Direct3D 12 / Metal) + kzgpu
//   Canvas2D          ctx.texture を WebGL で貼る        gpu.drawTexture(ctx, ...) で描く (ctx.texture は null)
//   pixi / three.js   動く                               動かない (WebGL 前提)
//   PocketUI          ui.draw (GL の状態は戻す)          ui.draw (gpu の行列・切り抜きが効く)
//                     ui.texture (CPU 画像の GL テクスチャ) ui.texture は null (ui.data は使える)
//   動画              texImage2D(..., mp)                gpu.createTexture + tex.update(mp.data)
//   RPG Maker MV      -rpgmv で起動                      なし
//   共通              Canvas2D / Web Audio / 入力 / Storage / fs / MoviePlayer / REPL / フォント登録 / PocketUI
