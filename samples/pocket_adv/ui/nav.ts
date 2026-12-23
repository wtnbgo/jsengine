// パッド・マウス・タッチの共通の土台 (どの画面にも依らない)
//
//   setupFocusNav(root, ...)  十字キーで「見た目の向き」にフォーカスを動かす。 押しっぱなしで動き続ける
//   setupHover(...)           ポインタの下の押せるものへフォーカスを移す (ホバー = フォーカス)
//   setupTrack(node, set)     横のつまみ (スライダー) を押す・引っぱる
//
// 本家の FocusGrid は格子の外へ出られず、 押しっぱなしでも動かないので、 フォーカスの移動を引き受ける
// (pushFocusController)。 フォーカスを閉じ込めるもの (Modal) が開いている間は本家の動きに任せる
import { onCleanup } from "solid-js";
import type { NodeMirror } from "@pocketjs/framework/solid/components";
import { BTN, focusNode, getFocused, hitFocusable, nodeLayout, pointer, pushFocusController } from "@pocketjs/framework/input";
import { onFrame } from "@pocketjs/framework/lifecycle";
import { createGesture } from "@pocketjs/framework/gesture";

type Dir = "up" | "down" | "left" | "right";
type Box = { x: number; y: number; w: number; h: number };

// 画面の中での場所 (translate などの変形は含まない)
export function windowBox(node: NodeMirror): Box | null {
  const own = nodeLayout(node);
  if (!own) return null;
  let x = 0, y = 0;
  for (let n: NodeMirror | null | undefined = node; n; n = n.parent) {
    const r = nodeLayout(n);
    if (r) { x += r.x; y += r.y; }
  }
  return { x, y, w: own.w, h: own.h };
}

// ← → を自分で使う行 (スライダーなど)。 ここにいる間は横へ動かさない
const ownsHorizontal = new WeakSet<NodeMirror>();
export function keepHorizontal(n: NodeMirror) { ownsHorizontal.add(n); }

function collect(n: NodeMirror, out: NodeMirror[]) {
  if (n.focusable) out.push(n);
  for (const c of n.children ?? []) collect(c, out);
}

// 今のものから dir の向きにある、 いちばん近いもの。 軸からずれている分は重く数え、 同じなら左端か中央がそろう方
function move(root: NodeMirror, dir: Dir) {
  const cur = getFocused();
  const from = cur && windowBox(cur);
  if (!cur || !from) return;
  const horizontal = dir === "left" || dir === "right";
  if (horizontal && ownsHorizontal.has(cur)) return;
  const list: NodeMirror[] = [];
  collect(root, list);
  let best: NodeMirror | null = null, bestScore = Infinity;
  for (const n of list) {
    const to = n === cur ? null : windowBox(n);
    if (!to) continue;
    const gap = dir === "right" ? to.x - (from.x + from.w) : dir === "left" ? from.x - (to.x + to.w)
      : dir === "down" ? to.y - (from.y + from.h) : from.y - (to.y + to.h);
    if (gap < -1) continue;
    const [a, aw, b, bw] = horizontal ? [from.y, from.h, to.y, to.h] : [from.x, from.w, to.x, to.w];
    const off = Math.max(0, b - (a + aw), a - (b + bw));
    const align = Math.min(Math.abs(a - b), Math.abs(a + aw / 2 - b - bw / 2));
    const score = gap + off * 2 + align * 0.1;
    if (score < bestScore) { bestScore = score; best = n; }
  }
  if (best) focusNode(best);
}

const DIRS: [number, Dir][] = [[BTN.UP, "up"], [BTN.DOWN, "down"], [BTN.LEFT, "left"], [BTN.RIGHT, "right"]];
const HOLD_FRAMES = 24;      // 押し続けて動き出すまで (60Hz で 0.4 秒)
const REPEAT_FRAMES = 6;     // そのあとの間隔 (0.1 秒)

// root: 根の箱。 blocked: 本家の動きに任せる間 (Modal が開いているなど)
export function setupFocusNav(root: () => NodeMirror | undefined, blocked: () => boolean) {
  let release: (() => void) | undefined;
  let held = 0, frames = 0;
  onFrame((buttons) => {
    const r = root();
    if (r && !release) release = pushFocusController(r, (dir) => { if (blocked()) return false; move(r, dir); return true; });
    // 押しっぱなし。 1 つの向きだけを押している間 (最初の 1 回は本家が上の口を呼ぶ)
    const now = DIRS.find(([bit]) => buttons & bit)?.[0] ?? 0;
    if (now !== held) { held = now; frames = 0; return; }
    if (!held || !r || blocked()) return;
    if (++frames >= HOLD_FRAMES && (frames - HOLD_FRAMES) % REPEAT_FRAMES === 0) move(r, DIRS.find(([bit]) => bit === held)![1]);
  });
  onCleanup(() => release?.());
}

// マウスを動かしたとき・指で触れたときに、 その下の押せるものへフォーカスを移す。 止まっているマウスは何もしないので、
// パッドで動かしたフォーカスを奪わない。 引っぱっている間は動かさない。
// Modal が開いていれば、 当たるのはその中のものだけ (hitFocusable が見る)
// leave: 押せるものの上から外れたとき・指が離れたとき
export function setupHover(leave?: () => void) {
  let lastX = NaN, lastY = NaN, wasDown = false;
  onFrame(() => {
    const p = pointer();
    if (!p) return;
    const down = (p.buttons & 1) !== 0;
    const dragging = down && wasDown;
    const changed = p.x !== lastX || p.y !== lastY;
    wasDown = down;
    if (!changed || dragging) return;
    lastX = p.x; lastY = p.y;
    const f = hitFocusable(p.x, p.y);
    if (f) { if (f !== getFocused()) focusNode(f); }
    else leave?.();
  });
}

// 横のつまみ。 node の幅を 0..1 として、 押した所・引っぱった所を set に渡す
export function setupTrack(node: () => NodeMirror | undefined, set: (ratio: number) => void) {
  const at = (c: { x: number }) => {
    const n = node(), b = n && windowBox(n);
    if (b && b.w > 0) set(Math.max(0, Math.min(1, (c.x - b.x) / b.w)));
  };
  createGesture({ region: { node }, onDown: at, onMove: at });
}
