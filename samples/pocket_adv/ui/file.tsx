// セーブ / ロード: 3 列 x 2 段の枠を 3 ページ。 上の見出しで セーブ ⇄ ロード を切り替える
// (セーブはゲーム中だけ。 タイトルから来たときはロードだけ)
//
// 枠の中身 (日時・場面・本文の頭) はホストが持ち、 state の slots で届く。 埋まった枠へのセーブと
// ロードは確認してから送る
import { createSignal, For, Show } from "solid-js";
import { Text, View, FocusGrid, ActionHandler, type NodeMirror } from "@pocketjs/framework/solid/components";
import { BTN } from "@pocketjs/framework/input";
import { Header, HelpBand, Button } from "./parts";
import { host, send, se, back, first, fileMode, setFileMode, inGame, ask, resetTo, setHelp, type Slot } from "./state";

const PER_PAGE = 6;
const PAGES = 3;
const [page, setPage] = createSignal(0);

function SlotCard(props: { index: number; slot: Slot; ref?: (n: NodeMirror) => void }) {
  const save = () => fileMode() === "save";
  const press = () => {
    const s = props.slot;
    const no = props.index + 1;
    if (save()) {
      if (!s) { send({ type: "save", slot: props.index }); se("ok"); return; }
      ask({ title: "上書きの確認", body: `No.${no} に上書きしますか?`, onYes: () => send({ type: "save", slot: props.index }) });
    } else {
      if (!s) { se("cancel"); return; }
      ask({ title: "ロードの確認", body: `No.${no} をロードしますか?\n${s.scene}  ${s.date}`, onYes: () => { send({ type: "load", slot: props.index }); resetTo("game"); } });
    }
  };
  return (
    <View
      ref={(n: NodeMirror) => { setHelp(n, () => (save() ? "この枠にセーブします。" : props.slot ? "この枠から再開します。" : "空きの枠です。")); props.ref?.(n); }}
      focusable
      onPress={press}
      class="w-[360] h-[236] flex-col rounded-lg border-2 border-[#3a3644] bg-[#1a1820] transition duration-150 focus:border-[#e8c46c] focus:bg-[#25222d]"
    >
      {/* 見本の絵 (場面ごとの色の帯。 実際のゲームなら縮小した画面写真) */}
      <View class={props.slot?.bg === "roof" ? "h-[124] mx-2 mt-2 rounded-md bg-gradient-to-b from-[#3b2c55] to-[#7a4d6a]" : props.slot ? "h-[124] mx-2 mt-2 rounded-md bg-gradient-to-b from-[#16223e] to-[#2e3a5c]" : "h-[124] mx-2 mt-2 rounded-md bg-[#121016]"}>
        <View class="absolute left-[12] top-[8] px-2 h-[26] rounded-md bg-[#000000a0] items-center justify-center">
          <Text class="text-base text-[#e8c46c] font-bold">No.{String(props.index + 1).padStart(2, "0")}</Text>
        </View>
        <Show when={!props.slot}>
          <View class="absolute inset-0 items-center justify-center">
            <Text class="text-lg text-[#4a4556]">NO DATA</Text>
          </View>
        </Show>
      </View>
      <View class="flex-col px-4 pt-2 gap-1">
        <Show when={props.slot} fallback={<Text class="text-base text-[#6c6878]">── 空き ──</Text>}>
          <View class="flex-row justify-between">
            <Text class="text-base text-[#e8e4dc] font-bold">{props.slot?.scene ?? ""}</Text>
            <Text class="text-sm text-[#98949f]">{props.slot?.date ?? ""}</Text>
          </View>
          <Text class="text-sm text-[#b8b4ac]">{props.slot?.text ?? ""}</Text>
        </Show>
      </View>
    </View>
  );
}

export function FileScreen() {
  const slots = () => host().slots ?? [];
  const turn = (d: number) => { setPage((page() + d + PAGES) % PAGES); se("move"); };
  return (
    <View class="w-full h-full bg-[#14121a]">
      <Header title={fileMode() === "save" ? "セーブ" : "ロード"} note={fileMode() === "save" ? "枠を選んでセーブ" : "枠を選んで再開"}>
        <Show when={inGame()}>
          <Button label="セーブ" help="セーブに切り替えます。" w={120} h={40} on={() => fileMode() === "save"} onPress={() => { setFileMode("save"); se("move"); }} />
          <Button label="ロード" help="ロードに切り替えます。" w={120} h={40} on={() => fileMode() === "load"} onPress={() => { setFileMode("load"); se("move"); }} />
        </Show>
        <Button label="もどる" help="ひとつ前の画面に戻ります。" w={140} h={40} onPress={back} />
      </Header>

      {/* ページ */}
      <View class="absolute left-[60] top-[92] flex-row items-center gap-3">
        <Text class="text-sm text-[#98949f]">L / R でページ</Text>
        <For each={[0, 1, 2]}>
          {(p) => (
            <Button label={`${p + 1}`} help={`${p + 1} ページ目 (No.${p * PER_PAGE + 1}〜${p * PER_PAGE + PER_PAGE})`} w={56} h={34} size="sm" on={() => page() === p} onPress={() => { setPage(p); se("move"); }} />
          )}
        </For>
      </View>

      <View class="absolute left-0 right-0 top-[148] flex-row justify-center">
        <FocusGrid columns={3}>
          <View class="w-[1124] flex-row flex-wrap gap-[22]">
            <For each={[0, 1, 2, 3, 4, 5]}>
              {(i) => <SlotCard ref={(n) => { if (i === 0) first(n); }} index={page() * PER_PAGE + i} slot={slots()[page() * PER_PAGE + i] ?? null} />}
            </For>
          </View>
        </FocusGrid>
      </View>

      <ActionHandler button={BTN.LTRIGGER} onPress={() => turn(-1)} />
      <ActionHandler button={BTN.RTRIGGER} onPress={() => turn(1)} />
      <HelpBand pad="↑↓←→ 選ぶ   L / R ページ   ○ 決定   × 戻る" />
    </View>
  );
}
