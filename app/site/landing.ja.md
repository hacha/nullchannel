# NULL CHANNEL

![起動直後の画面。砂嵐の上に、ピンクの文字で NULL CHANNEL、水色の文字で うつろみ専門放送](../manual/img/screen-start.png "NULL CHANNEL")

NULL CHANNEL は、M-VAVE FM-1 を深夜につけっぱなしのテレビにします。どこかで聴いたような、ゆっくりで色の褪せた音楽が、小さな画面の絵といっしょに、終わりなく流れ続けます。vaporwave の、深夜の放送局です。

6つのチャンネルがあり、それぞれに世界があって、どれにも30の番組があります。いつもの番組から、夜、朝、放送の終わり、そのあとの再放送まで。放っておくと、チャンネルも番組もひとりでに変わります。音はすべて本体で作っていて、録音した音は使っていません。

![CH 03 の番組 1 の絵。横顔の胸像、帯の入った夕日、光る格子の床。緑の文字で、左上に番組01 とその下に ずっといる歌、右上に CH03](../manual/img/screen-channel.png "CH 03 番組 1")

鍵盤を弾く必要はありません。押すと、絵に跡がつくだけです。REC を押すと音楽の一瞬をつかまえて繰り返し、OCT を押すとどこかへ偶然に飛びます。SAVE で状態を残せます。

画面に出ていることは、スクリーンリーダーで英語で読み上げられます。FM-1 を USB でつなぎ、[FM-1 Screen Reader](https://charlesvestal.github.io/fm1-reader/) を開きます。

これはバージョン {{VERSION}} です。保存するのは自分の設定とひとつの保存状態だけで、ほかのファームウェアが保存したものは読まないので、先にバックアップしてください。インストールは自己責任です。インストーラーで M-VAVE 純正のファームウェアに戻せます。

- [ブラウザで試す](../emu/)。音つきで、ここで鳴らせます。FM-1 と同じコードが動くので、FM-1 がなくてもかまいません。
- FM-1 を USB でつなぎ、Chrome か Edge から[インストール](../install/)します。
- [マニュアル](../manual/ja/)では、チャンネルと番組、ひとりでに起きること、ページ、REC でつかまえること、OCT とアイキャッチ、SAVE を説明しています。
- コマンドラインのインストーラーを使うなら、[{{PKG}} をダウンロード](../firmware/{{PKG}})して、ソースの中で `python3 base/tools/fm1_install.py {{PKG}}` を実行します。
- [ソース](https://github.com/hacha/nullchannel)は GPL-3.0-only です。fm1-base（MPL-2.0）と felucca-bsp の上に作られていて、どちらも Hügelton Instruments の Leo Kuroshita による Felucca に由来します。プレートリバーブは Charles Vestal による AMB-1（MPL-2.0）に由来します。書体は Barlow Semi Condensed と Terminus、日本語の文字と英語の添え書きは Noto Sans JP から描いたものです（いずれも SIL Open Font License 1.1）。

M-VAVE と FM-1 はそれぞれの所有者の商標です。NULL CHANNEL は M-VAVE とは関係ありません。
