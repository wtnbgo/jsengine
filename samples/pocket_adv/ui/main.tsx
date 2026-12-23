// PocketJS で組んだ ADV (ノベルゲーム) の画面一式 (jsengine の PocketUI、 1280x720)
//
// 画面: タイトル / 本編 (本文ウィンドウ・クイックメニュー・選択肢) / 履歴 / セーブ・ロード / 設定 / 確認ダイアログ
// 1 つの .pkb の中で画面スタックを持ち、 押したものはホスト (samples/pocket_adv/main.js) へ送る。
// 物語の進行・セーブの中身・設定の保存はホストが持ち、 state で丸ごと届く (state.ts の HostState)。
//
//   ファイル: state.ts   ホストとの取り決め・画面スタック・ヘルプ・確認ダイアログ
//             nav.ts     十字キー・ホバー・つまみの共通の動き
//             parts.tsx  ボタン・見出し・ヘルプ帯・設定の行
//             title.tsx / game.tsx / backlog.tsx / file.tsx / config.tsx  各画面
//
// どの操作もパッド・キーボード・マウス・タッチのどれでもできるようにする。
// 操作: ○ (Enter・Space・クリック・タップ) 決定 / 本文送り、 × (Esc・Backspace・右クリック) 戻る、 十字・矢印で選ぶ、
//       L・R (Q・E) でページ、 本編では □ (Z) 履歴・△ (X) 設定・ホイール上で履歴
import { Match, Show, Switch } from "solid-js";
import { mount } from "@pocketjs/framework/solid";
import { Text, View, ActionHandler, Modal, type NodeMirror } from "@pocketjs/framework/solid/components";
import { BTN, focusNode, getFocused } from "@pocketjs/framework/input";
import { onFrame } from "@pocketjs/framework/lifecycle";
import { animate } from "@pocketjs/framework/animation";
import { after } from "@pocketjs/framework/clock";
import { Button } from "./parts";
import { setupFocusNav, setupHover } from "./nav";
import { Title } from "./title";
import { Game } from "./game";
import { Backlog } from "./backlog";
import { FileScreen } from "./file";
import { Config } from "./config";
import {
  connectHost, setEventHandler, send, top, back, ask, resetTo, setFocused,
  confirm, closeConfirm, toastText, setToastText, setToastFn, toast, focusFirst, host,
} from "./state";

// 画面が切り替わったとき、 中身を少し下からフェードインさせる。
// 不透明度は 0 でなく 0.01 から: 0 の間はフォーカスの対象から外れ、 入った直後の focusNode が効かないため
function Enter(props: { children: any }) {
  return (
    <View
      ref={(n: NodeMirror) => after(0, () => { animate(n, "opacity", 1, { dur: 220, easing: "out" }); animate(n, "translateY", 0, { dur: 260, easing: "out" }); })}
      class="w-full h-full"
      style={{ opacity: 0.01, translateY: 12 }}
    >
      {props.children}
    </View>
  );
}

function App() {
  connectHost();

  // トースト
  let toastNode: NodeMirror | undefined;
  let toastCancel: (() => void) | undefined;
  setToastFn((text) => {
    setToastText(text);
    if (!toastNode) return;
    toastCancel?.();
    animate(toastNode, "opacity", 1, { dur: 160, easing: "out" });
    animate(toastNode, "translateY", 0, { dur: 240, easing: "out-back" });
    toastCancel = after(1.8, () => {
      if (!toastNode) return;
      animate(toastNode, "opacity", 0, { dur: 220 });
      animate(toastNode, "translateY", 20, { dur: 220 });
    });
  });
  // ホストからの一回きりの知らせ
  setEventHandler((e) => {
    if (e.kind === "toast" && e.text) toast(e.text);
    if (e.kind === "title") resetTo("title");
  });

  focusFirst();

  // 十字キーの移動 (確認ダイアログの中は本家の Modal に任せる) と、 ホバー。
  // 本編では押せるものの上から外れたらフォーカスを外す (外れていれば ○ が本文送りになる)。 選択肢が出ている間は残す
  let rootNode: NodeMirror | undefined;
  setupFocusNav(() => rootNode, () => confirm() !== null);
  setupHover(() => { if (confirm() === null && top() === "game" && !host().choices && getFocused() !== null) focusNode(null); });
  onFrame(() => setFocused(getFocused()));   // ヘルプ帯が読む

  return (
    <View ref={(n: NodeMirror) => (rootNode = n)} class="w-full h-full">
      <Switch>
        <Match when={top() === "title"}><Enter><Title /></Enter></Match>
        <Match when={top() === "game"}><Enter><Game /></Enter></Match>
        <Match when={top() === "backlog"}><Enter><Backlog /></Enter></Match>
        <Match when={top() === "file"}><Enter><FileScreen /></Enter></Match>
        <Match when={top() === "config"}><Enter><Config /></Enter></Match>
      </Switch>

      {/* × : タイトルでは終了の確認、 本編は game.tsx が受ける、 ほかは一つ戻る */}
      <ActionHandler
        button={BTN.CROSS}
        active={() => top() !== "game"}
        onPress={() => {
          if (top() === "title") ask({ title: "終了の確認", body: "ゲームを終了しますか?", onYes: () => send({ type: "quit" }) });
          else back();
        }}
      />

      {/* トースト */}
      <View ref={(n: NodeMirror) => (toastNode = n)} class="absolute left-[440] right-[440] bottom-[60] h-[44] rounded-[22] bg-[#14121af0] border-2 border-[#e8c46c] items-center justify-center" style={{ opacity: 0, translateY: 20 }}>
        <Text class="text-lg text-[#f5e2b0] font-bold">{toastText()}</Text>
      </View>

      {/* 確認ダイアログ (「はい」へのフォーカスは Modal のフェードインが済んでから。 不透明度 0 の間は効かない)。 閉じている間は外す: PocketJS の Modal は閉じていても画面いっぱいの外枠が残り、
          タッチ・クリックの当たり判定 (レイアウトの箱で取る) を全部取ってしまうため */}
      <Show when={confirm() !== null}>
        <Modal open={() => confirm() !== null} panelClass="flex-col items-center gap-4 w-[560] px-10 py-8 rounded-xl bg-[#1a1820] border-2 border-[#e8c46c]">
          <Text class="text-2xl text-[#e8c46c] font-bold">{confirm()?.title ?? ""}</Text>
          <Text class="text-lg text-[#e8e4dc] text-center">{confirm()?.body ?? ""}</Text>
          <View class="flex-row gap-6 mt-3">
            <Button ref={(n) => after(0.2, () => focusNode(n))} label={confirm()?.yes ?? "はい"} help="" w={160} h={48} onPress={() => closeConfirm(true)} />
            <Button label={confirm()?.no ?? "いいえ"} help="" w={160} h={48} onPress={() => closeConfirm(false)} />
          </View>
          <ActionHandler button={BTN.CROSS} allowWhenBlocked active={() => confirm() !== null} onPress={() => closeConfirm(false)} />
        </Modal>
      </Show>
    </View>
  );
}

mount(() => <App />);
