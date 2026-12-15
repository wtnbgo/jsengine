// jsengine のデモメニュー (data/utils/pocket_menu.js が PocketUI で読む。 GLES 版・GPU 版の両方で使う)
//
// main.js から受けるもの ({"type":"state","value":...}):
//   { open, title, subtitle, items: [{ id, key, label, desc }], current, serial }
// マウス: カードの上でフォーカス、 クリックで決定、 パネルの外をクリックで閉じる
// main.js へ送るもの:
//   { type: "select", id }   デモを選んだ
//   { type: "close" }        閉じる (× / Esc)
import { createSignal, For, Show, createEffect } from "solid-js";
import { mount } from "@pocketjs/framework/solid";
import { Text, View, FocusGrid, ActionHandler, type NodeMirror } from "@pocketjs/framework/solid/components";
import { connectOverlay } from "@pocketjs/framework/overlay-host";
import { BTN, focusNode, getFocused, pointer, hitFocusable } from "@pocketjs/framework/input";
import { onFrame } from "@pocketjs/framework/lifecycle";
import { animate } from "@pocketjs/framework/animation";
import { createGesture } from "@pocketjs/framework/gesture";

type Item = { id: number; key: string; label: string; desc: string };
type State = { open: boolean; title: string; subtitle: string; items: Item[]; current: number | null; serial: number };
type Command = { type: "select"; id: number } | { type: "close" };

function App() {
  const [state, setState] = createSignal<State>({ open: false, title: "", subtitle: "", items: [], current: null, serial: 0 });
  const [focusedId, setFocusedId] = createSignal<number | null>(null);
  const cards = new Map<number, NodeMirror>();
  let panel: NodeMirror | undefined;
  let scrim: NodeMirror | undefined;
  let lastSerial = -1;

  const overlay = connectOverlay<State, Command>((s) => setState(s));

  // 開くたびに: 今のデモにフォーカスを戻し、 パネルを下からふわっと出す
  createEffect(() => {
    const s = state();
    if (!s.open || s.serial === lastSerial) return;
    lastSerial = s.serial;
    const target = (s.current != null && cards.get(s.current)) || cards.get(s.items[0]?.id);
    if (target) focusNode(target);
    if (panel) {
      animate(panel, "opacity", 0, { dur: 0 });
      animate(panel, "translateY", 24, { dur: 0 });
      animate(panel, "opacity", 1, { dur: 180, easing: "out" });
      animate(panel, "translateY", 0, { dur: 260, easing: "out-back" });
    }
  });

  // フォーカスのあるカードの説明を下に出す
  onFrame(() => {
    const f = getFocused();
    let id: number | null = null;
    for (const [k, node] of cards) if (node === f) id = k;
    if (id !== focusedId()) setFocusedId(id);
  });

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

  // パネルの外 (暗い背景) をクリック・タップしたら閉じる
  createGesture({ region: { node: () => scrim }, onTap: () => { if (state().open) overlay.send({ type: "close" }); } });

  const focusedItem = () => state().items.find((it) => it.id === focusedId());

  return (
    <View class="w-full h-full">
      <Show when={state().open}>
        <View ref={(n: NodeMirror) => (scrim = n)} class="absolute inset-0 bg-[#05070dcc]" />
        <View ref={(n: NodeMirror) => (panel = n)} class="absolute left-[24] right-[24] top-[16] bottom-[16] flex-col rounded-[16] bg-[#111827f0] border border-[#334155] px-4 py-3 gap-2">
          <View class="flex-row items-end justify-between">
            <View class="flex-col">
              <Text class="text-lg text-white font-bold">{state().title}</Text>
              <Text class="text-xs text-sky-300">{state().subtitle}</Text>
            </View>
            <Text class="text-xs text-slate-400">Tab / × で閉じる</Text>
          </View>
          <FocusGrid columns={3}>
            <View class="flex-row flex-wrap gap-2">
              <For each={state().items}>
                {(it) => (
                  <View
                    ref={(n: NodeMirror) => cards.set(it.id, n)}
                    focusable
                    onPress={() => overlay.send({ type: "select", id: it.id })}
                    class={
                      state().current === it.id
                        ? "w-[178] h-[32] flex-row items-center gap-2 px-2 rounded-lg border bg-[#1e3a8a] border-sky-400 transition duration-150 focus:bg-orange-500 focus:border-orange-300"
                        : "w-[178] h-[32] flex-row items-center gap-2 px-2 rounded-lg border bg-[#1f2937] border-[#374151] transition duration-150 focus:bg-orange-500 focus:border-orange-300"
                    }
                  >
                    <View class="w-[22] h-[22] rounded-md bg-[#0b1220] items-center justify-center">
                      <Text class="text-xs text-sky-300 font-bold">{it.key}</Text>
                    </View>
                    <Text class="text-sm text-white font-bold">{it.label}</Text>
                  </View>
                )}
              </For>
            </View>
          </FocusGrid>
          <View class="flex-1" />
          <View class="h-[40] rounded-lg bg-[#0b1220] px-3 flex-col justify-center">
            <Text class="text-sm text-amber-300 font-bold">{focusedItem()?.label ?? ""}</Text>
            <Text class="text-xs text-slate-300">{focusedItem()?.desc ?? ""}</Text>
          </View>
          <Text class="text-xs text-slate-500">十字キー / 矢印: 選ぶ   ○ / Enter: 決定   × / Esc: 閉じる   — このメニューは PocketJS で描いています</Text>
        </View>
        <ActionHandler button={BTN.CROSS} onPress={() => overlay.send({ type: "close" })} />
      </Show>
    </View>
  );
}

mount(() => <App />);
