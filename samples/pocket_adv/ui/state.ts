// 画面をまたいで使う状態: ホスト (jsengine) とのやり取り・画面スタック・設定・ヘルプの文言・確認ダイアログ
import { createSignal } from "solid-js";
import { connectOverlay } from "@pocketjs/framework/overlay-host";
import { focusNode, getFocused } from "@pocketjs/framework/input";
import type { NodeMirror } from "@pocketjs/framework/solid/components";
import { after } from "@pocketjs/framework/clock";

// ------------------------------------------------------------
// ホストとの取り決め
// ------------------------------------------------------------
export type Slot = { date: string; scene: string; bg: string; text: string } | null;
export interface Settings {
  textSpeed: number;   // 0..100 (100 = 一度に出す)
  autoWait: number;    // 0..100 (オートで次へ進むまでの待ち)
  winAlpha: number;    // 0..100 (本文ウィンドウの地の濃さ)
  skipUnread: boolean;
  master: number; bgm: number; se: number; voice: number;   // 0..100
  mute: boolean;
  screenMode: number;  // 0 = ウィンドウ, 1 = 全画面
}
export const DEFAULT_SETTINGS: Settings = {
  textSpeed: 60, autoWait: 40, winAlpha: 80, skipUnread: false,
  master: 80, bgm: 70, se: 80, voice: 90, mute: false, screenMode: 0,
};
// jsengine → UI ({"type":"state","value":...} の value)。 毎回まるごと届く
export interface HostState {
  hasSave?: boolean;                                    // 「つづきから」を出せるか
  line?: { seq: number; name: string; text: string };   // 今の行 (seq が変わったら新しい行)
  choices?: string[] | null;                            // 選択肢を出している間だけ
  bg?: string;                                          // 今の場面 (セーブの見本の絵に使う)
  log?: { name: string; text: string }[];               // 既読の履歴 (古い順)
  slots?: Slot[];                                       // セーブ枠 (SLOT_COUNT 個)
  settings?: Settings;
  event?: { seq: number; kind: "toast" | "title"; text?: string };   // 一回きりの知らせ
}
// UI → jsengine
export type Command =
  | { type: "se"; kind: "move" | "ok" | "cancel" }
  | { type: "screen"; name: string }
  | { type: "start" } | { type: "continue" } | { type: "advance" } | { type: "choose"; index: number }
  | { type: "save"; slot: number } | { type: "load"; slot: number }
  | { type: "qsave" } | { type: "qload" }
  | { type: "setting"; key: keyof Settings; value: number | boolean }
  | { type: "title" } | { type: "quit" };

export const SLOT_COUNT = 18;          // 6 枠 x 3 ページ
export const QSLOT = SLOT_COUNT;       // クイックセーブはこの番号 (枠の一覧には出さない)

const [host, setHost] = createSignal<HostState>({});
export { host };
let overlay: { send: (c: Command) => void } | undefined;
let lastEvent = 0;
let onEvent: ((e: NonNullable<HostState["event"]>) => void) | undefined;
export function setEventHandler(f: typeof onEvent) { onEvent = f; }
// アプリで 1 回だけ (根のコンポーネントで) 呼ぶ
export function connectHost() {
  overlay = connectOverlay<HostState, Command>((s) => {
    setHost(s);
    const e = s.event;
    if (e && e.seq !== lastEvent) { lastEvent = e.seq; onEvent?.(e); }
  });
}
export function send(c: Command) { overlay?.send(c); }
export const se = (kind: "move" | "ok" | "cancel" = "ok") => send({ type: "se", kind });
export const settings = () => host().settings ?? DEFAULT_SETTINGS;
export function setSetting<K extends keyof Settings>(key: K, value: Settings[K]) {
  send({ type: "setting", key, value: value as number | boolean });
}

// ------------------------------------------------------------
// 画面スタック (本家にはルーターが無いので signal で持つ)
// ------------------------------------------------------------
export type Page = "title" | "game" | "backlog" | "file" | "config";
const [stack, setStack] = createSignal<Page[]>(["title"]);
export const top = () => stack()[stack().length - 1];
export const inGame = () => stack().includes("game");
export const [fileMode, setFileMode] = createSignal<"save" | "load">("load");

// 画面を変える。 次の画面の部品は ref で first() を呼ぶので、 その前に前の画面の分を消しておく
function go(next: Page[]) {
  firstFocus = undefined;
  setStack(next);
  send({ type: "screen", name: top() });
  // 次の画面の部品ができてから、 その画面の最初の項目へ (本文を読む画面はフォーカスを置かない)
  after(0, () => focusNode(firstFocus ?? null));
}
export function push(p: Page) { se("ok"); go([...stack(), p]); }
export function replace(p: Page) { se("ok"); go([...stack().slice(0, -1), p]); }
export function back() {
  if (stack().length <= 1) return;
  se("cancel");
  go(stack().slice(0, -1));
}
export function resetTo(p: Page) { go([p]); }
export function openFile(mode: "save" | "load") { setFileMode(mode); push("file"); }

// 画面ごとの最初のフォーカス先。 部品の ref で first(n) を呼ぶ
let firstFocus: NodeMirror | undefined;
export const first = (n: NodeMirror) => { firstFocus = n; };
// 起動直後 (スタックを変えずに最初の画面を出したとき) 用
export function focusFirst() { after(0, () => focusNode(firstFocus ?? null)); }

// ------------------------------------------------------------
// ヘルプ帯: フォーカスしている項目の説明を画面下に出す
// ------------------------------------------------------------
const helps = new WeakMap<NodeMirror, string | (() => string)>();
export function setHelp(n: NodeMirror, text: string | (() => string)) { helps.set(n, text); }
export function helpOf(n: NodeMirror | null): string {
  const h = n ? helps.get(n) : undefined;
  return typeof h === "function" ? h() : h ?? "";
}
export const [focused, setFocused] = createSignal<NodeMirror | null>(null);   // main.tsx が毎フレーム写す

// ------------------------------------------------------------
// 確認ダイアログ (はい / いいえ)
// ------------------------------------------------------------
export interface Confirm { title: string; body: string; yes?: string; no?: string; onYes: () => void }
export const [confirm, setConfirm] = createSignal<Confirm | null>(null);
let returnFocus: NodeMirror | null = null;
export function ask(c: Confirm) {
  returnFocus = getFocused();
  setConfirm(c);
  se("ok");
}
export function closeConfirm(yes: boolean) {
  const c = confirm();
  setConfirm(null);
  se(yes ? "ok" : "cancel");
  if (returnFocus) focusNode(returnFocus);
  if (yes && c) c.onYes();
}

// ------------------------------------------------------------
// トースト (画面下から出て消える知らせ)
// ------------------------------------------------------------
export const [toastText, setToastText] = createSignal("");
let toastFn: ((t: string) => void) | undefined;
export function setToastFn(f: (t: string) => void) { toastFn = f; }
export function toast(t: string) { toastFn?.(t); }
