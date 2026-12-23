// 本編: 本文ウィンドウ (名前・字送り・クリック待ち) + 下のクイックメニュー + 選択肢
//
// この画面は地を塗らない。 下には jsengine が描いた場面 (背景) が見える (PocketUI の transparent)。
// 本文を読んでいる間はフォーカスを置かない: ○ / クリック / タップ / Enter で本文を送る。 十字キーを押すと
// クイックメニューに入り、 × で本文に戻る。 マウスはクイックメニューに載せるとそこにフォーカスが移る
import { createEffect, createSignal, For, onCleanup, Show } from "solid-js";
import { Text, View, ActionHandler, type NodeMirror } from "@pocketjs/framework/solid/components";
import { BTN, focusNode, getFocused, hitFocusable, pressNode, onScroll } from "@pocketjs/framework/input";
import { onFrame } from "@pocketjs/framework/lifecycle";
import { createGesture } from "@pocketjs/framework/gesture";
import { after } from "@pocketjs/framework/clock";
import { Button } from "./parts";
import { host, send, settings, se, push, openFile, ask, resetTo, top, helpOf, focused, first } from "./state";

// 字送りの位置は画面の外に持つ (履歴や設定から戻ったとき、 同じ行を頭から出し直さないように)
const [shown, setShown] = createSignal(0);     // 出した文字数
let seq = -1;                                  // いま出している行の番号

export function Game() {
  const [auto, setAuto] = createSignal(false);
  const [skip, setSkip] = createSignal(false);
  const [hidden, setHidden] = createSignal(false);
  const [blink, setBlink] = createSignal(1);
  const qmNodes = new Set<NodeMirror>();
  const chars = () => [...(host().line?.text ?? "")];
  const done = () => shown() >= chars().length;
  const choices = () => host().choices ?? null;

  // 本文を送る: 出しかけなら全部出す、 出しきっていれば次の行をホストに頼む
  function advance() {
    if (hidden()) { show(); return; }
    if (!done()) { setShown(chars().length); return; }
    if (choices()) return;
    send({ type: "advance" });
  }
  // 消したウィンドウを出す。 選択肢の途中だったなら、 そこへフォーカスを戻す
  function show() {
    setHidden(false);
    if (choices()) after(0, focusChoice);
  }
  const stopModes = () => { setAuto(false); setSkip(false); };

  // 字送り・オート・スキップ (60Hz の 1 フレームごと)
  let acc = 0, wait = 0, skipT = 0, t = 0;
  // 入った直後の数フレームはボタンを受けない (前の画面を閉じた × や ○ を、 この画面がもう一度受けないように)
  const [ready, setReady] = createSignal(false);
  onFrame(() => {
    t += 1 / 60;
    if (!ready() && t > 0.15) setReady(true);
    setBlink(0.55 + 0.45 * Math.cos(t * 5));
    if (top() !== "game") return;
    const l = host().line;
    if (!l) return;
    if (l.seq !== seq) { seq = l.seq; setShown(0); acc = 0; wait = 0; }
    const total = chars().length;
    if (shown() < total) {
      const sp = settings().textSpeed;
      if (sp >= 100 || skip()) setShown(total);
      else {
        acc += (6 + sp * 0.9) / 60;   // 1 秒に 6〜96 文字
        const n = Math.floor(acc);
        if (n > 0) { acc -= n; setShown(Math.min(total, shown() + n)); }
      }
      return;
    }
    if (choices()) { if (skip()) setSkip(false); return; }
    if (skip()) { if (++skipT >= 4) { skipT = 0; send({ type: "advance" }); } return; }
    if (auto()) {
      wait += 1 / 60;
      if (wait >= 0.4 + (settings().autoWait / 100) * 2.6) { wait = 0; send({ type: "advance" }); }
    }
  });

  // 選択肢が出たら最初のものへフォーカス、 消えたら本文へ戻す
  let firstChoice: NodeMirror | undefined;
  function focusChoice() { if (firstChoice) focusNode(firstChoice); }
  createEffect(() => {
    if (choices()) after(0, focusChoice);
    else focusNode(null);
  });

  // クリック・タップ: 押せるものの上ならそれを押し、 それ以外は本文送り
  // (画面全体のジェスチャーは既定の「タップで押す」より先に取るので、 押す処理もここでする)
  createGesture({
    onTap: (c) => {
      const f = hitFocusable(c.x, c.y);
      if (f) { focusNode(f); pressNode(f); return; }
      advance();
    },
  });
  // ホイールを上へ回すと履歴を開く (ADV の慣習)
  onCleanup(onScroll((e) => { if (top() === "game" && e.dy < 0 && !choices()) { push("backlog"); return true; } }));

  const qm = (n: NodeMirror) => { qmNodes.add(n); };
  const inQm = () => { const f = focused(); return f !== null && qmNodes.has(f); };

  const QM = [
    { id: "auto", label: "オート", help: "本文を自動で送ります。", on: auto, press: () => { setSkip(false); setAuto(!auto()); } },
    { id: "skip", label: "スキップ", help: "本文を速く送ります (選択肢で止まります)。", on: skip, press: () => { setAuto(false); setSkip(!skip()); } },
    { id: "qsave", label: "Qセーブ", help: "今の場所をクイックセーブします。", press: () => send({ type: "qsave" }) },
    { id: "qload", label: "Qロード", help: "クイックセーブから再開します。", press: () => ask({ title: "クイックロード", body: "クイックセーブした場所へ戻りますか?", onYes: () => send({ type: "qload" }) }) },
    { id: "save", label: "セーブ", help: "セーブ画面を開きます。", press: () => { stopModes(); openFile("save"); } },
    { id: "load", label: "ロード", help: "ロード画面を開きます。", press: () => { stopModes(); openFile("load"); } },
    { id: "log", label: "履歴", help: "これまでの本文を読み返します (ホイールを上でも)。", press: () => { stopModes(); push("backlog"); } },
    { id: "config", label: "設定", help: "設定画面を開きます。", press: () => { stopModes(); push("config"); } },
    { id: "hide", label: "消去", help: "ウィンドウを消して場面を見ます。", press: () => { setHidden(true); focusNode(null); se("move"); } },
    { id: "title", label: "タイトル", help: "タイトル画面に戻ります。", press: () => ask({ title: "タイトルへ戻る", body: "タイトル画面に戻りますか?\nセーブしていない進み具合は失われます。", onYes: () => { stopModes(); send({ type: "title" }); resetTo("title"); } }) },
  ];

  return (
    <View class="w-full h-full">
      {/* 選択肢 */}
      <Show when={choices() && !hidden()}>
        <View class="absolute left-0 right-0 top-[110] flex-col items-center">
          <View class="flex-col gap-4">
            <For each={choices() ?? []}>
              {(c, i) => (
                <View
                  ref={(n: NodeMirror) => { if (i() === 0) { firstChoice = n; first(n); } }}
                  focusable
                  onPress={() => { se("ok"); send({ type: "choose", index: i() }); }}
                  class="w-[680] h-[62] items-center justify-center rounded-lg border-2 border-[#5c566a] bg-[#14121ae8] transition duration-150 focus:bg-[#a8832c] focus:border-[#f5e2b0] focus:scale-105"
                >
                  <Text class="text-2xl text-[#e8e4dc]">{c}</Text>
                </View>
              )}
            </For>
          </View>
        </View>
      </Show>

      <Show when={!hidden()}>
        {/* 本文ウィンドウ */}
        <View class="absolute left-[60] right-[60] top-[456] h-[196]">
          <View class="absolute inset-0 rounded-xl bg-[#0e0c14] border-2 border-[#5c566a]" style={{ opacity: settings().winAlpha / 100 }} />
          <View class="absolute left-[40] right-[40] top-[34] bottom-[20]">
            <Text class="text-2xl text-[#f0ece4] text-wrap leading-9">{chars().slice(0, shown()).join("")}</Text>
          </View>
          <Show when={done() && !choices()}>
            <View class="absolute right-[28] bottom-[16]" style={{ opacity: blink() }}>
              <Text class="text-xl text-[#e8c46c]">▼</Text>
            </View>
          </Show>
          <Show when={auto() || skip()}>
            <View class="absolute right-[24] top-[12] px-3 h-[24] rounded-md bg-[#2a3a5a] items-center justify-center">
              <Text class="text-xs text-[#9fd4ea] font-bold">{skip() ? "SKIP" : "AUTO"}</Text>
            </View>
          </Show>
        </View>
        {/* 名前プレート (話者がいるときだけ) */}
        <Show when={host().line?.name}>
          <View class="absolute left-[90] top-[426] w-[260] h-[46] rounded-lg bg-[#2a2733] border-2 border-[#e8c46c] items-center justify-center">
            <Text class="text-xl text-[#e8c46c] font-bold">{host().line?.name ?? ""}</Text>
          </View>
        </Show>

        {/* クイックメニュー */}
        <View class="absolute left-[60] right-[60] top-[664] h-[44] flex-row items-center justify-between">
          <Text class="text-sm text-[#c8c4bc]">{inQm() ? helpOf(focused()) : "○・クリック・タップ: 次へ"}</Text>
          <View class="flex-row gap-2">
            <For each={QM}>
              {(q) => (
                <Button ref={qm} label={q.label} help={q.help} size="sm" w={76} h={44} on={q.on} onPress={() => { if (q.id !== "qload" && q.id !== "title") se("ok"); q.press(); }} />
              )}
            </For>
          </View>
        </View>
      </Show>

      <ActionHandler button={BTN.CIRCLE} active={() => ready() && top() === "game" && getFocused() === null} onPress={advance} />
      <ActionHandler
        button={BTN.CROSS}
        active={() => ready() && top() === "game"}
        onPress={() => {
          if (hidden()) { show(); return; }
          if (choices()) { focusChoice(); return; }   // クイックメニューから選択肢へ戻る
          if (getFocused() !== null) focusNode(null);
          else { setHidden(true); se("move"); }
        }}
      />
      <ActionHandler button={BTN.TRIANGLE} active={() => ready() && top() === "game"} onPress={() => { stopModes(); push("config"); }} />
      <ActionHandler button={BTN.SQUARE} active={() => ready() && top() === "game" && !choices()} onPress={() => { stopModes(); push("backlog"); }} />
    </View>
  );
}
