import { defineHostConfig } from "@pocketjs/framework/host-config";

export default defineHostConfig({
  host: "../../host/pocket.host.json",
  app: {
    id: "jsengine.demo.menu",
    title: "jsengine demo menu",
    version: "0.1.0",
    entry: "main.tsx",
    output: "demo-menu",
    framework: "solid",
    viewport: { fixed: { logical: [640, 360], presentation: "native" } },
    features: ["text.glyphs.baked", "input.buttons", "input.pointer", "input.scroll"],
  },
});
