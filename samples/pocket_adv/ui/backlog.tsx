// 履歴: 読んだ本文を名前つきで並べる。 開いたときは一番新しい行が見えるように下端から
//
// スクロールは createScroller (kinetics): 中身の箱を translateY で動かし、 毎フレーム step() を呼ぶ。
// ↑↓ (押しっぱなし可)・ホイール・つまんで引っぱる、 で動く
import { For, onCleanup } from "solid-js";
import { Text, View, type NodeMirror } from "@pocketjs/framework/solid/components";
import { onScroll } from "@pocketjs/framework/input";
import { onFrame } from "@pocketjs/framework/lifecycle";
import { createGesture } from "@pocketjs/framework/gesture";
import { createScroller, bindDpadScroll } from "@pocketjs/framework/kinetics";
import { Header, HelpBand, Button } from "./parts";
import { host, back, first } from "./state";

const ROW_H = 104;
const VIEW_H = 520;

export function Backlog() {
  const rows = () => host().log ?? [];
  const max = () => Math.max(0, rows().length * ROW_H - VIEW_H);
  const s = createScroller({ max, extent: () => VIEW_H, initial: max(), overscroll: 40 });
  onFrame(() => s.step());
  bindDpadScroll(s, { stepPx: 10 });
  onCleanup(onScroll((e) => { s.scrollBy(e.dy * 1.5); return true; }));
  let area: NodeMirror | undefined;
  createGesture({
    region: { node: () => area },
    axis: "y",
    onPanStart: () => s.beginDrag(),
    onPanMove: (c) => s.drag(-c.fdy),
    onPanEnd: (c) => s.endDrag(-c.vy),
  });
  // つまみの位置 (0..1)
  const ratio = () => (max() > 0 ? Math.max(0, Math.min(1, s.offset() / max())) : 1);
  const thumbH = () => Math.max(40, (VIEW_H * VIEW_H) / Math.max(VIEW_H, rows().length * ROW_H));

  return (
    <View class="w-full h-full bg-[#14121a]">
      <Header title="履歴" note={`${rows().length} 行`}>
        <Button ref={first} label="もどる" help="本文に戻ります。" w={140} h={44} onPress={back} />
      </Header>
      <View ref={(n: NodeMirror) => (area = n)} class="absolute left-[60] right-[80] top-[100] h-[520] overflow-hidden rounded-lg bg-[#1a1820]">
        <View class="flex-col" style={{ translateY: -s.offset() }}>
          <For each={rows()}>
            {(r) => (
              <View class="h-[104] shrink-0 px-8 flex-row items-start gap-8">
                <View class="w-[180] pt-5">
                  <Text class="text-xl text-[#e8c46c] font-bold">{r.name}</Text>
                </View>
                <View class="w-[860] pt-5">
                  <Text class="text-xl text-[#e8e4dc] text-wrap leading-8">{r.text}</Text>
                </View>
                <View class="absolute left-[20] right-[20] bottom-0 h-[1] bg-[#2c2a33]" />
              </View>
            )}
          </For>
        </View>
      </View>
      {/* スクロールバー */}
      <View class="absolute right-[48] top-[100] w-[8] h-[520] rounded-[4] bg-[#2c2a33]">
        <View class="absolute left-0 top-0 w-[8] rounded-[4] bg-[#78bedc]" style={{ height: thumbH(), translateY: ratio() * (VIEW_H - thumbH()) }} />
      </View>
      <HelpBand pad="↑↓ / ホイール / ドラッグ: スクロール   × 戻る" />
    </View>
  );
}
