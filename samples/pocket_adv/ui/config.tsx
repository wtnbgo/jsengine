// 設定: テキスト / サウンド / システム の 3 ページ (L / R か見出しのクリックで切り替え)
//
// 値はホストが持つ (localStorage に残す)。 UI は変えた値を { type: "setting", key, value } で送り、
// 返ってきた state の settings を表示する。 テキストのページには今の速さ・濃さで字を送る見本を出す
import { createSignal, For, Match, Show, Switch } from "solid-js";
import { Text, View, FocusGrid, ActionHandler, type NodeMirror } from "@pocketjs/framework/solid/components";
import { BTN, focusNode } from "@pocketjs/framework/input";
import { onFrame } from "@pocketjs/framework/lifecycle";
import { animate } from "@pocketjs/framework/animation";
import { createGesture } from "@pocketjs/framework/gesture";
import { after } from "@pocketjs/framework/clock";
import { Header, HelpBand, Button, SliderRow, ToggleRow, ChoiceRow } from "./parts";
import { settings, setSetting, se, back, first, inGame, ask, send, resetTo, DEFAULT_SETTINGS, type Settings } from "./state";

const TABS = ["テキスト", "サウンド", "システム"];
const TAB_W = 180;
const [tab, setTab] = createSignal(0);
const firstOfTab: NodeMirror[] = [];

const num = (k: keyof Settings) => () => settings()[k] as number;
const bool = (k: keyof Settings) => () => settings()[k] as boolean;

// 今の速さで字を送る見本 (出しきったら少し待って最初から)
const SAMPLE = "夜の校舎は、昼とはまるで別の生きもののように見えた。窓の外で雲が動くたび、廊下の光の帯がゆっくりと形を変える。";
function Preview() {
  const chars = [...SAMPLE];
  const [n, setN] = createSignal(0);
  let acc = 0, wait = 0;
  onFrame(() => {
    if (n() >= chars.length) {
      wait += 1 / 60;
      if (wait > 0.4 + (settings().autoWait / 100) * 2.6) { wait = 0; setN(0); }
      return;
    }
    const sp = settings().textSpeed;
    if (sp >= 100) { setN(chars.length); return; }
    acc += (6 + sp * 0.9) / 60;
    const k = Math.floor(acc);
    if (k > 0) { acc -= k; setN(Math.min(chars.length, n() + k)); }
  });
  return (
    <View class="h-[120] rounded-xl bg-gradient-to-b from-[#16223e] to-[#2e3a5c]">
      <View class="absolute inset-0 rounded-xl bg-[#0e0c14] border-2 border-[#5c566a]" style={{ opacity: settings().winAlpha / 100 }} />
      <View class="absolute left-[28] right-[28] top-[22]">
        <Text class="text-xl text-[#f0ece4] text-wrap leading-8">{chars.slice(0, n()).join("")}</Text>
      </View>
      <View class="absolute right-[16] top-[8]">
        <Text class="text-xs text-[#98949f]">見本 (文字の速さ・オート待ち・ウィンドウの濃さ)</Text>
      </View>
    </View>
  );
}

function TextPage() {
  return (
    <View class="flex-col gap-3">
      <FocusGrid columns={1}>
        <View class="flex-col gap-3">
          <SliderRow first={(n) => { firstOfTab[0] = n; first(n); }} label="文字の速さ" help="本文が 1 文字ずつ出る速さです (100 で一度に出します)。" value={num("textSpeed")} set={(v) => setSetting("textSpeed", v)} />
          <SliderRow label="オートの待ち" help="オートで次へ進むまでの待ち時間です。" value={num("autoWait")} set={(v) => setSetting("autoWait", v)} />
          <SliderRow label="ウィンドウの濃さ" help="本文ウィンドウの地の濃さです。" value={num("winAlpha")} set={(v) => setSetting("winAlpha", v)} />
          <ToggleRow label="未読もスキップ" help="まだ読んでいない本文もスキップで飛ばします。" value={bool("skipUnread")} set={(v) => setSetting("skipUnread", v)} />
        </View>
      </FocusGrid>
      <Preview />
    </View>
  );
}

function SoundPage() {
  return (
    <FocusGrid columns={1}>
      <View class="flex-col gap-3">
        <SliderRow first={(n) => { firstOfTab[1] = n; first(n); }} label="全体の音量" help="すべての音の大きさです。" value={num("master")} set={(v) => setSetting("master", v)} />
        <SliderRow label="BGM" help="音楽の大きさです。" value={num("bgm")} set={(v) => setSetting("bgm", v)} />
        <SliderRow label="効果音" help="効果音の大きさです (変えると鳴らして聞かせます)。" value={num("se")} set={(v) => setSetting("se", v)} />
        <SliderRow label="ボイス" help="声の大きさです。" value={num("voice")} set={(v) => setSetting("voice", v)} />
        <ToggleRow label="消音" help="すべての音を止めます。" value={bool("mute")} set={(v) => setSetting("mute", v)} />
      </View>
    </FocusGrid>
  );
}

function resetAll() {
  for (const k of Object.keys(DEFAULT_SETTINGS) as (keyof Settings)[]) setSetting(k, DEFAULT_SETTINGS[k]);
}

function SystemPage() {
  return (
    <FocusGrid columns={1}>
      <View class="flex-col gap-3">
        <ChoiceRow first={(n) => { firstOfTab[2] = n; first(n); }} label="画面モード" help="ウィンドウか全画面かを選びます。" options={["ウィンドウ", "全画面"]} value={num("screenMode")} set={(v) => setSetting("screenMode", v)} />
        <View class="flex-row gap-4 mt-4">
          <Button label="初期値に戻す" help="すべての設定を最初の値に戻します。" w={220} h={48} onPress={() => ask({ title: "初期値に戻す", body: "すべての設定を最初の値に戻しますか?", onYes: resetAll })} />
          <Show when={inGame()}>
            <Button label="タイトルへ戻る" help="タイトル画面に戻ります。" w={220} h={48} onPress={() => ask({ title: "タイトルへ戻る", body: "タイトル画面に戻りますか?\nセーブしていない進み具合は失われます。", onYes: () => { send({ type: "title" }); resetTo("title"); } })} />
          </Show>
          <Button label="ゲーム終了" help="ゲームを終了します。" w={220} h={48} onPress={() => ask({ title: "終了の確認", body: "ゲームを終了しますか?", onYes: () => send({ type: "quit" }) })} />
        </View>
      </View>
    </FocusGrid>
  );
}

export function Config() {
  const tabNodes: NodeMirror[] = [];
  let underline: NodeMirror | undefined;
  const switchTab = (i: number) => {
    const n = (i + TABS.length) % TABS.length;
    if (n === tab()) return;
    setTab(n);
    se("move");
    if (underline) animate(underline, "translateX", n * TAB_W, { dur: 220, easing: "out-back" });
    after(0, () => { const f = firstOfTab[n]; if (f) focusNode(f); });
  };
  // 見出しはフォーカスに入れない (十字キーは行の間だけを動く) ので、 クリックはジェスチャーで受ける
  TABS.forEach((_, i) => createGesture({ region: { node: () => tabNodes[i] }, onTap: () => switchTab(i) }));

  return (
    <View class="w-full h-full bg-[#14121a]">
      <Header title="設定" note="変えた値はすぐ反映され、 次の起動にも残ります">
        <Button label="もどる" help="ひとつ前の画面に戻ります。" w={140} h={44} onPress={back} />
      </Header>
      <View class="absolute left-[100] top-[90] h-[52]">
        <View class="flex-row">
          <For each={TABS}>
            {(name, i) => (
              <View ref={(n: NodeMirror) => (tabNodes[i()] = n)} class="w-[180] h-[44] items-center justify-center">
                <Text class={tab() === i() ? "text-xl text-[#e8c46c] font-bold" : "text-xl text-[#6c6878]"}>{name}</Text>
              </View>
            )}
          </For>
          <View class="ml-6 h-[44] flex-row items-center">
            <Text class="text-sm text-[#6c6878]">L / R で切り替え</Text>
          </View>
        </View>
        <View ref={(n: NodeMirror) => { underline = n; animate(n, "translateX", tab() * TAB_W, { dur: 1 }); }} class="absolute left-[30] top-[44] w-[120] h-[4] rounded-[2] bg-[#e8c46c]" />
      </View>
      <View class="absolute left-[100] right-[100] top-[160]">
        <Switch>
          <Match when={tab() === 0}><TextPage /></Match>
          <Match when={tab() === 1}><SoundPage /></Match>
          <Match when={tab() === 2}><SystemPage /></Match>
        </Switch>
      </View>
      <ActionHandler button={BTN.LTRIGGER} onPress={() => switchTab(tab() - 1)} />
      <ActionHandler button={BTN.RTRIGGER} onPress={() => switchTab(tab() + 1)} />
      <HelpBand pad="↑↓ 選ぶ   ← → 値を変える   L / R ページ   × 戻る" />
    </View>
  );
}
