// タイトル: ロゴ + 下段のメニュー 6 つ。 「つづきから」はセーブがあるときだけ押せる
import { For } from "solid-js";
import { Text, View, FocusGrid } from "@pocketjs/framework/solid/components";
import { HelpBand, Button } from "./parts";
import { host, send, push, openFile, ask, first, resetTo } from "./state";

const ITEMS = [
  { id: "start", label: "はじめから", help: "最初から物語を始めます。" },
  { id: "continue", label: "つづきから", help: "いちばん新しいセーブから再開します。" },
  { id: "load", label: "ロード", help: "セーブを選んで再開します。" },
  { id: "config", label: "設定", help: "文字の速さや音量などを変えます。" },
  { id: "extra", label: "おまけ", help: "このサンプルにはまだありません。" },
  { id: "quit", label: "終了", help: "ゲームを終了します。" },
] as const;

function press(id: (typeof ITEMS)[number]["id"]) {
  switch (id) {
    case "start": send({ type: "start" }); resetTo("game"); break;
    case "continue": send({ type: "continue" }); resetTo("game"); break;
    case "load": openFile("load"); break;
    case "config": push("config"); break;
    case "quit": ask({ title: "終了の確認", body: "ゲームを終了しますか?", onYes: () => send({ type: "quit" }) }); break;
  }
}

export function Title() {
  return (
    <View class="w-full h-full bg-gradient-to-b from-[#1b1b33] to-[#0d0c14]">
      {/* 夜空と地平線 (絵は使わず箱だけで) */}
      <View class="absolute left-[1000] top-[70] w-[150] h-[150] rounded-full bg-[#2a2a48]" />
      <View class="absolute left-[1015] top-[85] w-[120] h-[120] rounded-full bg-[#ece8ce]" />
      <View class="absolute left-[150] top-[120] w-[3] h-[3] bg-white" />
      <View class="absolute left-[420] top-[60] w-[2] h-[2] bg-white" />
      <View class="absolute left-[760] top-[170] w-[3] h-[3] bg-white" />
      <View class="absolute left-[1210] top-[260] w-[2] h-[2] bg-white" />
      <View class="absolute left-0 right-0 top-[440] h-[4] bg-[#46466e]" />
      <View class="absolute left-0 right-0 top-[444] bottom-0 bg-[#15131e]" />

      <View class="absolute left-0 right-0 top-[150] flex-col items-center gap-3">
        <Text class="text-5xl text-[#e8c46c] font-bold tracking-wide">月灯りの放課後</Text>
        <Text class="text-xl text-[#98949f]">― PocketJS で組んだ ADV の画面一式 ―</Text>
      </View>
      <View class="absolute left-[440] right-[440] top-[470] h-[1] bg-[#5c566a]" />
      <View class="absolute left-0 right-0 top-[490] flex-row justify-center">
        <Text class="text-base text-[#98949f]">マウス・キーボード・パッドのどれでも操作できます</Text>
      </View>

      <View class="absolute left-0 right-0 top-[560] flex-row justify-center">
        <FocusGrid columns={ITEMS.length}>
          <View class="flex-row gap-4">
            <For each={ITEMS}>
              {(it, i) => (
                <Button
                  ref={(n) => { if (i() === 0) first(n); }}
                  label={it.label}
                  help={it.help}
                  size="lg"
                  w={170}
                  h={60}
                  disabled={() => (it.id === "continue" && !host().hasSave) || it.id === "extra"}
                  onPress={() => press(it.id)}
                />
              )}
            </For>
          </View>
        </FocusGrid>
      </View>
      <View class="absolute left-[40] top-[628] flex-row">
        <Text class="text-sm text-[#6c6878]">Ver 0.1.0   jsengine + PocketJS sample</Text>
      </View>
      <HelpBand pad="← → 選ぶ   ○ 決定   × 終了" />
    </View>
  );
}
