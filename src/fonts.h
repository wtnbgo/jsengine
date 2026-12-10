// jsengine のフォント登録 (全ビルド共通)
//
// フォントはここに一本化する。 実体は glyphware (吉里吉里Z と同じフォントエンジン) の Registry。
//   - Canvas2D (ThorVG) の文字: ThorVG の gw ローダーが、 ここの橋渡し (TvgGwBridge) から
//     シェイピング・アウトラインを受ける。 ThorVG は自前でフォントファイルを開かない
//   - PocketUI の文字: kzpocket の GlyphwareTextSource に、 ここで開いた Face を渡す
// どちらも同じフォントのバイト列 (読み込みは 1 回) を使い、 Face は使う側ごとに別に開く
// (Face はサイズなどの状態を持つので、 別スレッドで描く ThorVG と共有しない)。
#pragma once

#include <memory>
#include <string>
#include <vector>

namespace glyphware { class Face; }

namespace fonts {

// フォントを登録する。 path はデータパスからの相対でよい (resolvePath を通す)。
// 名前 (alias) を省くとファイル名の拡張子なしを名前にする。 ほかに、 フォント内の family 名、
// "family style"、 フルネームでも引ける。 同じファイルを 2 度登録すると別名を足すだけ。
// 戻り値は登録の番号 (失敗は -1)。 outName に引くための名前 (alias か拡張子なしのファイル名) を返す
int load(const std::string &path, const std::string &alias = "", std::string *outName = nullptr);

// 名前 (alias / ファイル名 / family / "family style") で引く。 見つからず、 token がフォント
// ファイルのパスなら読み込んで登録する。 無ければ -1
int find(const std::string &token);

// 登録順の番号の一覧 (フォールバックの順)
std::vector<int> all();

// 番号のフォントの Face を新しく開く (使う側ごとに別の Face)
std::shared_ptr<glyphware::Face> openFace(int id);

// 番号のフォントの名前 { 引く名前, family, style }
struct Info { std::string name, family, style; };
bool info(int id, Info &out);

// ThorVG の gw ローダーへ橋渡しを登録する (ThorVG で文字を使う前に 1 回)
void installTvgBridge();

} // namespace fonts
