// 画面に共通の部品: ボタン・設定の行 (スライダー / オンオフ / 選択) ・見出し・ヘルプ帯
//
// class はビルド時に解決されるので、 切り替えは「リテラル同士の三項演算子」で書く。 幅や高さのように
// 部品ごとに違う値は style ({ width, height }) で渡す
import { createEffect, For, Show, type JSX } from "solid-js";
import { Text, View, ActionHandler, type NodeMirror } from "@pocketjs/framework/solid/components";
import { BTN, getFocused } from "@pocketjs/framework/input";
import { createGesture } from "@pocketjs/framework/gesture";
import { animate } from "@pocketjs/framework/animation";
import { setHelp, helpOf, focused, se } from "./state";
import { keepHorizontal, setupTrack } from "./nav";

// 色 (class に書く値と同じもの。 ここは説明用)
//   地 #14121a / パネル #1e1c24 / 罫線 #5c566a / 金 #e8c46c / 水色 #78bedc / 文字 #e8e4dc / 控えめ #98949f

export interface ButtonProps {
  label: string;
  help?: string;
  onPress: () => void;
  ref?: (n: NodeMirror) => void;
  w?: number;
  h?: number;
  size?: "lg" | "md" | "sm";
  on?: () => boolean;          // 点いている (オート中・選んでいるタブなど)
  disabled?: () => boolean;    // 押せない (フォーカスにも入らない)
}

export function Button(props: ButtonProps) {
  const off = () => props.disabled?.() ?? false;
  const lit = () => props.on?.() ?? false;
  return (
    <View
      ref={(n: NodeMirror) => { if (props.help) setHelp(n, props.help); props.ref?.(n); }}
      focusable={!off()}
      onPress={() => { if (!off()) props.onPress(); }}
      style={{ width: props.w ?? 160, height: props.h ?? 44, opacity: off() ? 0.35 : 1 }}
      class={
        lit()
          ? "flex-row items-center justify-center rounded-md border-2 border-[#78bedc] bg-[#2a3a5a] transition duration-150 focus:bg-[#a8832c] focus:border-[#f5e2b0]"
          : "flex-row items-center justify-center rounded-md border-2 border-[#4a4556] bg-[#1e1c24] transition duration-150 focus:bg-[#a8832c] focus:border-[#f5e2b0]"
      }
    >
      <Text class={props.size === "lg" ? "text-xl text-[#e8e4dc] font-bold" : props.size === "sm" ? "text-sm text-[#e8e4dc]" : "text-base text-[#e8e4dc]"}>
        {props.label}
      </Text>
    </View>
  );
}

// 画面の見出し帯 (左に題、 右に添え書き)
export function Header(props: { title: string; note?: string; children?: JSX.Element }) {
  return (
    <View class="w-full h-[72] px-10 flex-row items-center justify-between bg-[#1a1820]">
      <View class="absolute left-0 right-0 bottom-0 h-[2] bg-[#5c566a]" />
      <View class="flex-row items-center gap-6">
        <View class="w-[6] h-[36] bg-[#e8c46c]" />
        <Text class="text-4xl text-[#e8c46c] font-bold">{props.title}</Text>
        <Show when={props.note}><Text class="text-base text-[#98949f]">{props.note}</Text></Show>
      </View>
      <View class="flex-row items-center gap-3">{props.children}</View>
    </View>
  );
}

// 画面下のヘルプ帯 (フォーカスしている項目の説明) と操作の手引き
export function HelpBand(props: { pad?: string }) {
  return (
    <View class="absolute left-0 right-0 bottom-0 h-[44] px-10 flex-row items-center justify-between bg-[#0c0b10]">
      <View class="absolute left-0 right-0 top-0 h-[1] bg-[#3a3644]" />
      <View class="flex-1"><Text class="text-base text-[#e8e4dc]">{helpOf(focused())}</Text></View>
      <Text class="text-sm text-[#98949f]">{props.pad ?? "↑↓←→ 選ぶ   ○ 決定   × 戻る"}</Text>
    </View>
  );
}

// ------------------------------------------------------------
// 設定の行。 どれも、 パッドは行にフォーカスを置いて ← →、 マウスとタッチは中のものを直接さわる
// ------------------------------------------------------------
function Row(props: { label: string; help: string; first?: (n: NodeMirror) => void; onPress?: () => void; children: (row: () => NodeMirror | undefined) => JSX.Element }) {
  let row: NodeMirror | undefined;
  return (
    <View
      ref={(n: NodeMirror) => { row = n; keepHorizontal(n); setHelp(n, props.help); props.first?.(n); }}
      focusable
      onPress={() => props.onPress?.()}
      class="h-[52] px-6 flex-row items-center gap-6 rounded-md border-2 border-[#2c2a33] bg-[#1a1820] focus:border-[#e8c46c] focus:bg-[#25222d]"
    >
      <Text class="w-[240] text-lg text-[#e8e4dc]">{props.label}</Text>
      {props.children(() => row)}
    </View>
  );
}

const SLIDER_W = 420;
// 0..100 のスライダー (5 刻み)。 ← → は押しっぱなしで動き続ける。 マウスとタッチは帯を押すか、 つまみを引っぱる
// (さわれる所は帯より縦に広い h-[48] の箱)
export function SliderRow(props: { label: string; help: string; value: () => number; set: (v: number) => void; step?: number; first?: (n: NodeMirror) => void }) {
  let fill: NodeMirror | undefined;
  let knob: NodeMirror | undefined;
  let track: NodeMirror | undefined;
  createEffect(() => {
    const x = (SLIDER_W * props.value()) / 100;
    if (fill) animate(fill, "width", x, { dur: 100, easing: "out" });
    if (knob) animate(knob, "translateX", x - 9, { dur: 100, easing: "out" });
  });
  // 引っぱっている間、 ホストから返ってくる前に同じ値を送らない
  let sent: number | undefined;
  createEffect(() => { props.value(); sent = undefined; });
  const change = (to: number) => {
    const v = Math.max(0, Math.min(100, to));
    if (v === (sent ?? props.value())) return;
    sent = v;
    props.set(v);
    se("move");
  };
  const unit = props.step ?? 5;
  const step = (d: number) => change(props.value() + d);
  setupTrack(() => track, (r) => change(Math.round((r * 100) / unit) * unit));
  return (
    <Row label={props.label} help={props.help} first={props.first}>
      {(row) => (
        <>
          <View ref={(n: NodeMirror) => (track = n)} class="w-[420] h-[48] shrink-0">
            <View class="absolute left-0 top-[19] w-[420] h-[10] rounded-[5] bg-[#3a3644]" />
            <View ref={(n: NodeMirror) => (fill = n)} class="absolute left-0 top-[19] h-[10] w-[0] rounded-[5] bg-[#e8c46c]" />
            <View ref={(n: NodeMirror) => (knob = n)} class="absolute left-0 top-[15] w-[18] h-[18] rounded-full bg-white" />
          </View>
          <Text class="w-[56] text-lg text-[#e8c46c] font-bold text-right">{props.value()}</Text>
          <Text class="text-sm text-[#6c6878]">← →</Text>
          <ActionHandler button={BTN.LEFT} holdMs={400} repeatMs={80} active={() => getFocused() === row()} onPress={() => step(-unit)} onHold={() => step(-unit)} />
          <ActionHandler button={BTN.RIGHT} holdMs={400} repeatMs={80} active={() => getFocused() === row()} onPress={() => step(unit)} onHold={() => step(unit)} />
        </>
      )}
    </Row>
  );
}

// オン / オフ。 決定かクリックで切り替え、 ← → でも
export function ToggleRow(props: { label: string; help: string; value: () => boolean; set: (v: boolean) => void; first?: (n: NodeMirror) => void }) {
  let knob: NodeMirror | undefined;
  createEffect(() => { const on = props.value(); if (knob) animate(knob, "translateX", on ? 26 : 0, { dur: 140, easing: "out" }); });
  const flip = () => { props.set(!props.value()); se("move"); };
  return (
    <Row label={props.label} help={props.help} first={props.first} onPress={flip}>
      {(row) => (
        <>
          <View class={props.value() ? "w-[56] h-[28] rounded-full bg-[#4aa37a] transition duration-150" : "w-[56] h-[28] rounded-full bg-[#4a4556] transition duration-150"}>
            <View ref={(n: NodeMirror) => (knob = n)} class="absolute left-[4] top-[4] w-[20] h-[20] rounded-full bg-white" />
          </View>
          <Text class="text-lg text-[#e8e4dc]">{props.value() ? "オン" : "オフ"}</Text>
          <ActionHandler button={BTN.LEFT} active={() => getFocused() === row()} onPress={() => { if (props.value()) flip(); }} />
          <ActionHandler button={BTN.RIGHT} active={() => getFocused() === row()} onPress={() => { if (!props.value()) flip(); }} />
        </>
      )}
    </Row>
  );
}

// いくつかから 1 つ (← → で選ぶ。 クリック・タップは押した項目に決まる)
export function ChoiceRow(props: { label: string; help: string; options: string[]; value: () => number; set: (v: number) => void; first?: (n: NodeMirror) => void }) {
  const nodes: NodeMirror[] = [];
  const pick = (v: number) => {
    if (v < 0 || v >= props.options.length || v === props.value()) return;
    props.set(v);
    se("move");
  };
  const step = (d: number) => pick(props.value() + d);
  props.options.forEach((_, i) => createGesture({ region: { node: () => nodes[i] }, onTap: () => pick(i) }));
  return (
    <Row label={props.label} help={props.help} first={props.first} onPress={() => props.set((props.value() + 1) % props.options.length)}>
      {(row) => (
        <>
          <For each={props.options}>
            {(name, i) => (
              <View ref={(n: NodeMirror) => (nodes[i()] = n)} class={props.value() === i() ? "w-[150] h-[34] rounded-md bg-[#a8832c] items-center justify-center transition duration-150" : "w-[150] h-[34] rounded-md bg-[#2c2a33] items-center justify-center transition duration-150"}>
                <Text class="text-base text-white">{name}</Text>
              </View>
            )}
          </For>
          <Text class="text-sm text-[#6c6878]">← →</Text>
          <ActionHandler button={BTN.LEFT} active={() => getFocused() === row()} onPress={() => step(-1)} />
          <ActionHandler button={BTN.RIGHT} active={() => getFocused() === row()} onPress={() => step(1)} />
        </>
      )}
    </Row>
  );
}
