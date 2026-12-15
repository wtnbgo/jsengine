// PocketJS ショーケース (jsengine の PocketUI で動かす。 GLES 版・GPU 版とも)
//
// 4 つのタブ (ホーム / ステータス / 設定 / 図鑑) を L・R (Q・E / LB・RB) かクリックで切り替える。
//   ホーム     : グラデーションのヒーロー、 回るスピナー (円弧)、 通知トースト、 確認ダイアログ
//   ステータス : 円弧のレベルゲージ、 伸び縮みするステータスバー、 レベルアップ演出
//   設定       : スライダー (← →)、 切り替えスイッチ、 3 択、 初期化の確認ダイアログ
//   図鑑       : 4x2 のタイル、 選ぶと詳細のダイアログ
//
// jsengine から受けるもの ({"type":"state","value":...}): { host, backend }
// jsengine へ送るもの:
//   { type: "se" }                         効果音を鳴らしてほしい
//   { type: "volume", value: 0..1 }        マスター音量
//   { type: "setting", key, value }        そのほかの設定が変わった
//   { type: "action", id }                 ホームのボタンなど
import { createSignal, createEffect, For, Show, Switch, Match } from "solid-js";
import { mount } from "@pocketjs/framework/solid";
import { Text, View, FocusGrid, ActionHandler, Modal, type NodeMirror } from "@pocketjs/framework/solid/components";
import { connectOverlay } from "@pocketjs/framework/overlay-host";
import { BTN, focusNode, getFocused, pointer, hitFocusable } from "@pocketjs/framework/input";
import { onFrame } from "@pocketjs/framework/lifecycle";
import { animate } from "@pocketjs/framework/animation";
import { after } from "@pocketjs/framework/clock";
import { createGesture } from "@pocketjs/framework/gesture";

type HostState = { host?: string; backend?: string };
type Command =
  | { type: "se" }
  | { type: "volume"; value: number }
  | { type: "setting"; key: string; value: number | boolean | string }
  | { type: "action"; id: string };

const TABS = ["ホーム", "ステータス", "設定", "図鑑"];

// ------------------------------------------------------------
// 共有の状態
// ------------------------------------------------------------
const [tab, setTab] = createSignal(0);
const [host, setHost] = createSignal<HostState>({});
const [dialog, setDialog] = createSignal<null | { title: string; body: string; icon?: string; ok: string; cancel?: string; onOk?: () => void }>(null);
const [toastText, setToastText] = createSignal("");
let overlay: { send: (c: Command) => void };
let toastNode: NodeMirror | undefined;
let toastCancel: (() => void) | undefined;
let returnFocus: NodeMirror | null = null;
let dialogOk: NodeMirror | undefined;
const firstOfTab: NodeMirror[] = [];

function se() { overlay.send({ type: "se" }); }

function toast(text: string) {
  setToastText(text);
  if (!toastNode) return;
  toastCancel?.();
  animate(toastNode, "opacity", 1, { dur: 160, easing: "out" });
  animate(toastNode, "translateY", 0, { dur: 260, easing: "out-back" });
  toastCancel = after(1.8, () => {
    if (!toastNode) return;
    animate(toastNode, "opacity", 0, { dur: 220 });
    animate(toastNode, "translateY", 16, { dur: 220 });
  });
}

function openDialog(d: NonNullable<ReturnType<typeof dialog>>) {
  returnFocus = getFocused();
  setDialog(d);
  se();
  after(0, () => { if (dialogOk) focusNode(dialogOk); });
}
function closeDialog(ok: boolean) {
  const d = dialog();
  setDialog(null);
  if (ok && d?.onOk) d.onOk();
  if (returnFocus) focusNode(returnFocus);
}

function switchTab(i: number) {
  const n = (i + TABS.length) % TABS.length;
  if (n === tab()) return;
  setTab(n);
  se();
  after(0, () => { const f = firstOfTab[n]; if (f) focusNode(f); });
}

// フォーカスで少し大きく・明るくなるボタン (class はリテラル同士の三項演算子で切り替える)
function Button(props: { label: string; icon?: string; tone?: "primary" | "danger" | "plain"; onPress: () => void; ref?: (n: NodeMirror) => void }) {
  return (
    <View
      ref={props.ref}
      focusable
      onPress={() => props.onPress()}
      class={
        props.tone === "danger"
          ? "h-[30] px-3 flex-row items-center justify-center gap-1 rounded-lg bg-rose-700 border border-rose-500 transition duration-150 focus:bg-rose-500 focus:border-white"
          : props.tone === "plain"
            ? "h-[30] px-3 flex-row items-center justify-center gap-1 rounded-lg bg-[#1f2937] border border-[#374151] transition duration-150 focus:bg-[#334155] focus:border-white"
            : "h-[30] px-3 flex-row items-center justify-center gap-1 rounded-lg bg-indigo-600 border border-indigo-400 transition duration-150 focus:bg-orange-500 focus:border-white"
      }
    >
      <Show when={props.icon}><Text class="text-sm text-white">{props.icon}</Text></Show>
      <Text class="text-sm text-white font-bold">{props.label}</Text>
    </View>
  );
}

// ------------------------------------------------------------
// ホーム
// ------------------------------------------------------------
function Home() {
  let spinner: NodeMirror | undefined;
  let hero: NodeMirror | undefined;
  createEffect(() => {
    if (hero) {
      animate(hero, "opacity", 0, { dur: 0 });
      animate(hero, "translateX", -24, { dur: 0 });
      animate(hero, "opacity", 1, { dur: 240, easing: "out" });
      animate(hero, "translateX", 0, { dur: 360, easing: "out-back" });
    }
  });
  return (
    <View class="flex-1 flex-col gap-3">
      <View ref={(n: NodeMirror) => (hero = n)} class="h-[118] rounded-xl bg-gradient-to-r from-indigo-600 via-fuchsia-600 to-orange-500 px-4 flex-row items-center gap-4">
        <View class="w-[64] h-[64] items-center justify-center">
          <View class="absolute left-0 top-0 w-[64] h-[64] rounded-full bg-[#ffffff30]" />
          <View ref={(n: NodeMirror) => (spinner = n)} class="absolute left-0 top-0 w-[64] h-[64] bg-white arc-start-[0] arc-sweep-[270] arc-width-[6] animate-spin" />
          <Text class="text-xl text-white">🚀</Text>
        </View>
        <View class="flex-1 flex-col gap-1">
          <Text class="text-xl text-white font-bold">PocketJS で作った画面</Text>
          <Text class="text-sm text-[#ffffffd0]">TSX と Solid で書き、 jsengine の PocketUI で描いています</Text>
          <Text class="text-xs text-[#ffffffb0]">{(host().host ?? "jsengine") + " / " + (host().backend ?? "")}</Text>
        </View>
      </View>
      <FocusGrid columns={3}>
        <View class="flex-row gap-3">
          <Button ref={(n) => (firstOfTab[0] = n)} icon="🔔" label="通知を出す" onPress={() => { se(); toast("🔔 通知: PocketJS からこんにちは"); overlay.send({ type: "action", id: "toast" }); }} />
          <Button icon="💬" label="ダイアログ" tone="plain" onPress={() => openDialog({ icon: "💬", title: "確認", body: "これは PocketJS の Modal です。\n背後の操作は止まり、 フォーカスは中に閉じ込められます。", ok: "わかった", cancel: "閉じる", onOk: () => toast("✅ OK を選びました") })} />
          <Button icon="⭐" label="ステータスへ" tone="plain" onPress={() => switchTab(1)} />
        </View>
      </FocusGrid>
      <View class="flex-1 rounded-xl bg-[#0f172a] border border-[#1e293b] px-3 py-2 flex-col gap-1">
        <Text class="text-sm text-amber-300 font-bold">このサンプルで使っている機能</Text>
        <Text class="text-xs text-slate-300">FocusGrid / ActionHandler / Modal / animate (opacity・移動・幅・円弧) / after / connectOverlay</Text>
        <Text class="text-xs text-slate-300">グラデーション・角丸・枠線・transition・focus: ・animate-spin・絵文字のフォールバック</Text>
      </View>
    </View>
  );
}

// ------------------------------------------------------------
// ステータス
// ------------------------------------------------------------
const STAT_NAMES = ["HP", "MP", "攻撃", "防御", "素早さ"];
// class は組み立てられないので、 色ごとに完全な class 文字列を用意する
const STAT_BAR_CLASS = [
  "absolute left-0 top-0 h-[12] w-[0] rounded-[6] bg-emerald-500",
  "absolute left-0 top-0 h-[12] w-[0] rounded-[6] bg-sky-500",
  "absolute left-0 top-0 h-[12] w-[0] rounded-[6] bg-rose-500",
  "absolute left-0 top-0 h-[12] w-[0] rounded-[6] bg-amber-500",
  "absolute left-0 top-0 h-[12] w-[0] rounded-[6] bg-violet-500",
];
const [level, setLevel] = createSignal(12);
const [stats, setStats] = createSignal([72, 45, 60, 38, 81]);
const BAR_W = 250;

function Status() {
  const bars: NodeMirror[] = [];
  let ring: NodeMirror | undefined;
  // 値が変わるたび (と表示したとき) にバーとゲージを伸ばす
  createEffect(() => {
    const v = stats();
    v.forEach((x, i) => { if (bars[i]) animate(bars[i], "width", (BAR_W * x) / 100, { dur: 500, easing: "out" }); });
    if (ring) animate(ring, "arcSweep", ((level() % 10) + 1) * 36, { dur: 600, easing: "out" });
  });
  const levelUp = () => {
    setLevel(level() + 1);
    setStats(stats().map((x) => Math.min(100, x + 3 + Math.floor(Math.random() * 10))));
    se();
    toast("🎉 レベル " + level() + " になった!");
  };
  return (
    <View class="flex-1 flex-row gap-4">
      <View class="w-[170] h-[200] rounded-xl bg-[#0f172a] border border-[#1e293b] flex-col items-center justify-center gap-2">
        <View class="w-[96] h-[96] items-center justify-center">
          <View class="absolute left-0 top-0 w-[96] h-[96] bg-[#1e293b] arc-start-[0] arc-sweep-[360] arc-width-[10]" />
          <View ref={(n: NodeMirror) => (ring = n)} class="absolute left-0 top-0 w-[96] h-[96] bg-amber-400 arc-start-[0] arc-sweep-[0] arc-width-[10]" />
          <Text class="text-xs text-slate-400">LV</Text>
          <Text class="text-xl text-white font-bold">{level()}</Text>
        </View>
        <Text class="text-base text-white font-bold">ポケット勇者</Text>
        <Text class="text-xs text-slate-400">ゲージ = 次のレベルまで</Text>
      </View>
      <View class="flex-1 flex-col gap-2">
        <For each={STAT_NAMES}>
          {(name, i) => (
            <View class="h-[22] flex-row items-center gap-2">
              <Text class="w-[52] text-sm text-slate-200">{name}</Text>
              <View class="w-[250] h-[12] rounded-[6] bg-[#1e293b]">
                <View ref={(n: NodeMirror) => (bars[i()] = n)} class={STAT_BAR_CLASS[i()]} />
              </View>
              <Text class="w-[32] text-sm text-white font-bold">{stats()[i()]}</Text>
            </View>
          )}
        </For>
        <FocusGrid columns={2}>
          <View class="flex-row gap-3 mt-2">
            <Button ref={(n) => (firstOfTab[1] = n)} icon="🎉" label="レベルアップ" onPress={levelUp} />
            <Button icon="🔄" label="元に戻す" tone="plain" onPress={() => { setLevel(12); setStats([72, 45, 60, 38, 81]); se(); toast("🔄 元に戻しました"); }} />
          </View>
        </FocusGrid>
      </View>
    </View>
  );
}

// ------------------------------------------------------------
// 設定
// ------------------------------------------------------------
const [master, setMaster] = createSignal(80);
const [bgm, setBgm] = createSignal(60);
const [speed, setSpeed] = createSignal(1);
const [vibrate, setVibrate] = createSignal(true);
const [subtitle, setSubtitle] = createSignal(false);
const SPEEDS = ["遅い", "普通", "速い"];

function SliderRow(props: { label: string; value: () => number; set: (v: number) => void; onChange?: (v: number) => void; ref?: (n: NodeMirror) => void }) {
  let row: NodeMirror | undefined;
  let fill: NodeMirror | undefined;
  createEffect(() => { const v = props.value(); if (fill) animate(fill, "width", (180 * v) / 100, { dur: 120, easing: "out" }); });
  const step = (d: number) => {
    const v = Math.max(0, Math.min(100, props.value() + d));
    if (v === props.value()) return;
    props.set(v);
    props.onChange?.(v);
  };
  return (
    <View
      ref={(n: NodeMirror) => { row = n; props.ref?.(n); }}
      focusable
      class="h-[30] px-3 flex-row items-center gap-3 rounded-lg bg-[#111827] border border-[#1f2937] focus:border-orange-400 focus:bg-[#1f2937]"
    >
      <Text class="w-[110] text-sm text-white">{props.label}</Text>
      <View class="w-[180] h-[8] rounded-[4] bg-[#374151]">
        <View ref={(n: NodeMirror) => (fill = n)} class="absolute left-0 top-0 h-[8] w-[0] rounded-[4] bg-orange-400" />
      </View>
      <Text class="w-[40] text-sm text-orange-300 font-bold">{props.value()}</Text>
      <Text class="text-xs text-slate-500">← →</Text>
      <ActionHandler button={BTN.LEFT} active={() => getFocused() === row} onPress={() => step(-10)} />
      <ActionHandler button={BTN.RIGHT} active={() => getFocused() === row} onPress={() => step(10)} />
    </View>
  );
}

function ToggleRow(props: { label: string; value: () => boolean; set: (v: boolean) => void }) {
  let knob: NodeMirror | undefined;
  createEffect(() => { const on = props.value(); if (knob) animate(knob, "translateX", on ? 20 : 0, { dur: 160, easing: "out" }); });
  return (
    <View
      focusable
      onPress={() => { props.set(!props.value()); se(); overlay.send({ type: "setting", key: props.label, value: props.value() }); }}
      class="h-[30] px-3 flex-row items-center gap-3 rounded-lg bg-[#111827] border border-[#1f2937] focus:border-orange-400 focus:bg-[#1f2937]"
    >
      <Text class="w-[110] text-sm text-white">{props.label}</Text>
      <View class={props.value() ? "w-[44] h-[22] rounded-full bg-emerald-500 transition duration-150" : "w-[44] h-[22] rounded-full bg-[#4b5563] transition duration-150"}>
        <View ref={(n: NodeMirror) => (knob = n)} class="absolute left-[3] top-[3] w-[16] h-[16] rounded-full bg-white" />
      </View>
      <Text class="text-sm text-slate-300">{props.value() ? "オン" : "オフ"}</Text>
    </View>
  );
}

function Settings() {
  let speedRow: NodeMirror | undefined;
  const setSpeedBy = (d: number) => {
    const v = Math.max(0, Math.min(2, speed() + d));
    if (v === speed()) return;
    setSpeed(v);
    se();
    overlay.send({ type: "setting", key: "speed", value: SPEEDS[v] });
  };
  return (
    <FocusGrid columns={1}>
      <View class="flex-col gap-2">
        <SliderRow ref={(n) => (firstOfTab[2] = n)} label="マスター音量" value={master} set={setMaster} onChange={(v) => { overlay.send({ type: "volume", value: v / 100 }); se(); }} />
        <SliderRow label="BGM 音量" value={bgm} set={setBgm} onChange={(v) => overlay.send({ type: "setting", key: "bgm", value: v / 100 })} />
        <View
          ref={(n: NodeMirror) => (speedRow = n)}
          focusable
          class="h-[30] px-3 flex-row items-center gap-3 rounded-lg bg-[#111827] border border-[#1f2937] focus:border-orange-400 focus:bg-[#1f2937]"
        >
          <Text class="w-[110] text-sm text-white">文字の速さ</Text>
          <For each={SPEEDS}>
            {(name, i) => (
              <View class={speed() === i() ? "w-[60] h-[22] rounded-md bg-orange-500 items-center justify-center transition duration-150" : "w-[60] h-[22] rounded-md bg-[#374151] items-center justify-center transition duration-150"}>
                <Text class="text-xs text-white font-bold">{name}</Text>
              </View>
            )}
          </For>
          <Text class="text-xs text-slate-500">← →</Text>
          <ActionHandler button={BTN.LEFT} active={() => getFocused() === speedRow} onPress={() => setSpeedBy(-1)} />
          <ActionHandler button={BTN.RIGHT} active={() => getFocused() === speedRow} onPress={() => setSpeedBy(1)} />
        </View>
        <ToggleRow label="振動" value={vibrate} set={setVibrate} />
        <ToggleRow label="字幕" value={subtitle} set={setSubtitle} />
        <View class="flex-row">
          <Button icon="🗑" label="設定を初期化" tone="danger" onPress={() => openDialog({
            icon: "⚠️", title: "設定を初期化しますか?", body: "音量・文字の速さ・スイッチを最初の状態に戻します。", ok: "初期化する", cancel: "やめる",
            onOk: () => { setMaster(80); setBgm(60); setSpeed(1); setVibrate(true); setSubtitle(false); overlay.send({ type: "volume", value: 0.8 }); toast("🗑 設定を初期化しました"); },
          })} />
        </View>
      </View>
    </FocusGrid>
  );
}

// ------------------------------------------------------------
// 図鑑
// ------------------------------------------------------------
const ENTRIES = [
  { icon: "🐉", name: "ドラゴン", body: "空を舞う伝説の生き物。 炎のブレスに注意。" },
  { icon: "🦊", name: "キツネ", body: "森の案内人。 道に迷ったら頼るとよい。" },
  { icon: "🐙", name: "タコ", body: "八本の腕で器用に宝箱を開ける。" },
  { icon: "🦉", name: "フクロウ", body: "夜の図書館の番人。 物知り。" },
  { icon: "🐢", name: "カメ", body: "遅いが確実。 甲羅は最強の盾。" },
  { icon: "🦄", name: "ユニコーン", body: "虹の向こうに住むという。" },
  { icon: "🐝", name: "ハチ", body: "花畑の働き者。 怒らせないこと。" },
  { icon: "🐧", name: "ペンギン", body: "氷の国の滑り名人。" },
];

function Gallery() {
  return (
    <View class="flex-1 flex-col gap-2">
      <FocusGrid columns={4}>
        <View class="flex-row flex-wrap gap-3">
          <For each={ENTRIES}>
            {(e, i) => (
              <View
                ref={(n: NodeMirror) => { if (i() === 0) firstOfTab[3] = n; }}
                focusable
                onPress={() => openDialog({ icon: e.icon, title: e.name, body: e.body, ok: "閉じる" })}
                class="w-[136] h-[96] rounded-xl bg-[#111827] border border-[#1f2937] flex-col items-center justify-center gap-1 transition duration-150 focus:bg-indigo-700 focus:border-indigo-300"
              >
                <Text class="text-xl text-white">{e.icon}</Text>
                <Text class="text-sm text-white font-bold">{e.name}</Text>
                <Text class="text-xs text-slate-400">No.{i() + 1}</Text>
              </View>
            )}
          </For>
        </View>
      </FocusGrid>
    </View>
  );
}

// ------------------------------------------------------------
// 全体
// ------------------------------------------------------------
function App() {
  overlay = connectOverlay<HostState, Command>((s) => setHost(s));
  const tabNodes: NodeMirror[] = [];
  let underline: NodeMirror | undefined;
  createEffect(() => {
    const i = tab();
    if (underline) animate(underline, "translateX", i * 120, { dur: 260, easing: "out-back" });
  });
  after(0, () => { const f = firstOfTab[0]; if (f) focusNode(f); });
  // タブの見出しはフォーカスを持たない (十字キーの移動に入れない) ので、 タップ・クリックはジェスチャーで受ける
  // (後から作ったジェスチャーが「フォーカスできるものをタップで押す」既定の処理より優先される)
  TABS.forEach((_, i) => createGesture({ region: { node: () => tabNodes[i] }, onTap: () => switchTab(i) }));
  // マウスを動かしたら、 その下のフォーカスできるものにフォーカスを移す (ホバー = フォーカス。 キー操作とは
  // 動いたときだけ取り合う)
  let lastPx = NaN, lastPy = NaN;
  onFrame(() => {
    const p = pointer();
    if (!p || (p.x === lastPx && p.y === lastPy)) return;
    lastPx = p.x; lastPy = p.y;
    const f = hitFocusable(p.x, p.y);
    if (f && f !== getFocused()) focusNode(f);
  });

  return (
    <View class="w-full h-full flex-col bg-[#0b1020] px-4 py-3 gap-2">
      {/* ヘッダーとタブ */}
      <View class="flex-row items-center justify-between">
        <Text class="text-lg text-white font-bold">PocketJS ショーケース</Text>
        <Text class="text-xs text-slate-400">L / R (Q・E) でタブ   ○ 決定   × 戻る</Text>
      </View>
      <View class="h-[30]">
        <View class="flex-row">
          <For each={TABS}>
            {(name, i) => (
              <View ref={(n: NodeMirror) => (tabNodes[i()] = n)} onPress={() => switchTab(i())} class="w-[120] h-[26] items-center justify-center">
                <Text class={tab() === i() ? "text-base text-white font-bold" : "text-base text-slate-500"}>{name}</Text>
              </View>
            )}
          </For>
        </View>
        <View ref={(n: NodeMirror) => (underline = n)} class="absolute left-[20] top-[26] w-[80] h-[3] rounded-[1] bg-orange-400" />
      </View>

      {/* 中身 */}
      <View class="flex-1">
        <Switch>
          <Match when={tab() === 0}><Home /></Match>
          <Match when={tab() === 1}><Status /></Match>
          <Match when={tab() === 2}><Settings /></Match>
          <Match when={tab() === 3}><Gallery /></Match>
        </Switch>
      </View>

      {/* トースト */}
      <View ref={(n: NodeMirror) => (toastNode = n)} class="absolute left-[170] right-[170] bottom-[14] h-[30] rounded-[15] bg-[#111827f0] border border-amber-400 items-center justify-center" style={{ opacity: 0, translateY: 16 }}>
        <Text class="text-sm text-amber-200 font-bold">{toastText()}</Text>
      </View>

      <ActionHandler button={BTN.LTRIGGER} onPress={() => switchTab(tab() - 1)} />
      <ActionHandler button={BTN.RTRIGGER} onPress={() => switchTab(tab() + 1)} />

      {/* ダイアログ。 閉じている間は外す: PocketJS の Modal は閉じていても画面いっぱいの外枠が残り、
          タッチ・クリックの当たり判定 (レイアウトの箱で取る) を全部取ってしまうため */}
      <Show when={dialog() !== null}>
      <Modal open={() => dialog() !== null} panelClass="flex-col items-center gap-2 w-[340] p-4 rounded-xl bg-[#111827] border border-[#334155]">
        <Text class="text-xl text-white">{dialog()?.icon ?? ""}</Text>
        <Text class="text-lg text-white font-bold">{dialog()?.title ?? ""}</Text>
        <Text class="text-sm text-slate-300">{dialog()?.body ?? ""}</Text>
        <View class="flex-row gap-3 mt-2">
          <Button ref={(n) => (dialogOk = n)} label={dialog()?.ok ?? "OK"} onPress={() => { se(); closeDialog(true); }} />
          <Show when={dialog()?.cancel}>
            <Button label={dialog()?.cancel ?? ""} tone="plain" onPress={() => { se(); closeDialog(false); }} />
          </Show>
        </View>
        <ActionHandler button={BTN.CROSS} allowWhenBlocked active={() => dialog() !== null} onPress={() => closeDialog(false)} />
      </Modal>
      </Show>
    </View>
  );
}

mount(() => <App />);
