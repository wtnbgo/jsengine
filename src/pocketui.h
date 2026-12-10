// PocketJS の UI (kzpocket) を動かす JS クラス PocketUI (GPU 版 + JSENGINE_USE_POCKET のときだけ)
#pragma once

#include <quickjs.h>

void pocketui_bind(JSContext *ctx);   // global `PocketUI` を登録
