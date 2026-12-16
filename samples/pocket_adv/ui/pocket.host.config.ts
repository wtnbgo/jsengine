import { defineHostConfig } from "@pocketjs/framework/host-config";

// 1280x720 のホスト契約 (pocket/host_hd)。 jsengine の PocketUI は .pkb に合う契約を自分で選ぶ
export default defineHostConfig({
  host: "../../../pocket/host_hd/pocket.host.json",
  app: {
    id: "jsengine.pocket.adv",
    title: "PocketJS ADV UI",
    version: "0.1.0",
    entry: "main.tsx",
    output: "adv",
    framework: "solid",
    viewport: { fixed: { logical: [1280, 720], presentation: "native" } },
    features: ["text.glyphs.baked", "input.buttons", "input.pointer", "input.scroll"],
  },
});
