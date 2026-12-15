import { defineHostConfig } from "@pocketjs/framework/host-config";

export default defineHostConfig({
  host: "../../../pocket/host/pocket.host.json",
  app: {
    id: "jsengine.pocket.showcase",
    title: "PocketJS showcase",
    version: "0.1.0",
    entry: "main.tsx",
    output: "showcase",
    framework: "solid",
    viewport: { fixed: { logical: [640, 360], presentation: "native" } },
    features: ["text.glyphs.baked", "input.buttons", "input.pointer", "input.scroll"],
  },
});
