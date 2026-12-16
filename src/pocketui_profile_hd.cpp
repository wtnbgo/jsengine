// PocketUI のホスト契約 (host_hd/pocket.host.json から `pocket host export` で作った pocket_profile.h)。
// 契約ごとに中身が全部 static で名前も同じなので、 1 つずつ別の翻訳単位に入れる
#include <kzpocket/PocketView.h>
#include "../pocket/host_hd/export/pocket_profile.h"

kzpocket::Profile pocketui_profile_hd() { return KZPOCKET_PROFILE(pocket_profile); }
