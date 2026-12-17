#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 hacha
"""NULL CHANNEL's Japanese on the screen: each line it shows, drawn once here from Noto Sans JP (SIL OFL 1.1) into a
4-bit alpha bitmap, and written as app/jp_text.h. The firmware's fonts have no Japanese; these lines are the only
Japanese it draws. Run it again after changing LINES:

    python3 tools/gen_jp.py [path to NotoSansJP-VariableFont_wght.ttf]

(default: ~/Library/Fonts/NotoSansJP-VariableFont_wght.ttf, or $NOTO_JP). Needs Pillow."""
import os
import sys
from PIL import Image, ImageDraw, ImageFont

# (name, text, px, weight): the lines; DIGITS makes ０..９ at a size as name0..name9
LINES = [
    ("TITLE", "ＮＵＬＬ　ＣＨＡＮＮＥＬ", 16, 700),
    ("SUB", "うつろみ専門放送", 12, 700),
    ("CH", "ＣＨ　", 14, 700),
    ("PROG", "番組　", 11, 700),
    ("W_UNTITLED", "ＵＮＴＩＴＬＥＤ", 9, 400),
    ("W_LOOP", "ＬＯＯＰ＿０２", 9, 400),
    ("W_SKY", "空．ＢＭＰ", 9, 400),
    ("W_MEMO", "ｍｅｍｏ", 9, 400),
    ("D_OK", "ＯＫ", 8, 400),
    ("D_DONE", "完了しました", 8, 400),
    ("I_DREAM", "夢", 8, 400),
    ("I_GHOST", "ｇｈｏｓｔ", 8, 400),
    ("I_TRASH", "ｔｒａｓｈ", 8, 400),
    ("I_SKY", "空", 8, 400),
    ("COMPANY", "ＴＨＥ　ＣＯＭＰＡＮＹ", 13, 700),
    ("TICKER", "本日も快適な一日を　　すべては順調です　　ご覧いただいているのはあなたです　　", 10, 400),
    ("TICKER_END", "本日の業務は終了しました　　またのご利用を　お待ちしております　　", 10, 400),
    ("SIDE_A", "ＳＩＤＥ　Ａ", 10, 700),
    ("SIDE_B", "ＳＩＤＥ　Ｂ", 10, 700),
    ("END", "本日の放送は終了しました", 11, 400),
    ("CM_NEW", "新発売", 30, 900),
    ("CM_LINE", "ほしかったのは　これでした", 11, 500),
    ("CM_BADGE", "ＮＥＷ", 10, 900),
    ("CM_SMOOTH", "さらに　なめらかに", 20, 900),
    ("CM_SAME", "いつまでも　かわらない", 11, 500),
    ("CM_LIMIT", "期間限定", 10, 900),
    ("CM_DAYS", "あたらしい　まいにち", 18, 900),
    ("CM_NOTHING", "なにも　しなくていい", 11, 500),
    ("CM_SALE", "好評発売中", 10, 900),
    ("FC_TITLE", "きょうの天気", 16, 900),
    ("FC_AM", "朝", 11, 700),
    ("FC_NOON", "昼", 11, 700),
    ("FC_EVE", "夜", 11, 700),
    ("FC_W0", "晴れ", 11, 500),
    ("FC_W1", "くもり", 11, 500),
    ("FC_W2", "雨", 11, 500),
    ("FC_W3", "しずか", 11, 500),
    ("FC_W4", "なつかしい", 11, 500),
    ("FC_W5", "とおい", 11, 500),
    ("FC_DEG", "℃", 11, 500),
    ("FC_TICK", "ところにより　なつかしい　　あしたも　きょうと　おなじでしょう　　", 10, 400),
    ("F", "Ｆ", 15, 700),
    ("UP", "▲", 15, 700),
    ("DOWN", "▼", 15, 700),
    ("INDEX", "四半期　快適指数", 11, 700),
    ("RISE", "▲　＋", 10, 400),
    ("PCT", "％", 10, 400),
    ("AGENDA", "本日の議題", 15, 700),
    ("A_1", "・快適について", 12, 400),
    ("A_2", "・快適の今後", 12, 400),
    ("A_3", "・快適", 12, 400),
    ("PAGE", "１／１", 9, 400),
    ("THANKS", "ご清聴ありがとうございました", 13, 700),
    ("GLO", "ＧＬＯ", 13, 700),
    ("G_AUTO", "ひとりでに", 11, 400),
    ("G_LIGHT", "明かり", 11, 400),
    ("G_ON", "する", 11, 700),
    ("G_OFF", "しない", 11, 700),
    ("G_RARE", "まれに", 11, 700),
    ("G_SOME", "ときどき", 11, 700),
    ("G_OFTEN", "よく", 11, 700),
    ("G_LOAD", "負荷", 9, 400),
    ("P_FX", "ＦＸ　質感", 13, 700),
    ("P_LFO", "ＬＦＯ　ゆれ", 13, 700),
    ("P_ENV", "ＥＮＶ　部屋", 13, 700),
    ("P_SEQ", "ＳＥＱ　流れ", 13, 700),
    ("K_GRIT", "ざらつき", 11, 400),
    ("K_DRIVE", "歪み", 11, 400),
    ("K_NARROW", "狭さ", 11, 400),
    ("K_DUST", "ちり", 11, 400),
    ("K_WOW", "深さ", 11, 400),
    ("K_FLUTTER", "細かさ", 11, 400),
    ("K_DRIFT", "漂い", 11, 400),
    ("K_DRAG", "引っかかり", 11, 400),
    ("K_ROOM", "響き", 11, 400),
    ("K_FAR", "遠さ", 11, 400),
    ("K_WIDE", "広がり", 11, 400),
    ("K_HAZE", "霞", 11, 400),
    ("K_LOOP", "ループ", 11, 400),
    ("K_CHOP", "刻み", 11, 400),
    ("K_FRAG", "断片", 11, 400),
    ("K_SLOW", "遅さ", 11, 400),
    ("SAVED", "保存しました", 11, 700),
    # the kinds' names, in the engine's order (nc.c ST_*): SEL shows the programme's
    ("KIND_0", "ずっといる歌", 11, 700),
    ("KIND_1", "水面とイルカ", 11, 700),
    ("KIND_2", "回る円盤", 11, 700),
    ("KIND_3", "もやの中の層", 11, 700),
    ("KIND_4", "連なるダイアログ", 11, 700),
    ("KIND_5", "雲のデスクトップ", 11, 700),
    ("KIND_6", "たどり着けない店", 11, 700),
    ("KIND_7", "誰も乗らないエスカレーター", 11, 700),
    ("KIND_8", "開かないエレベ", 11, 700),
    ("KIND_9", "ありもしない会社", 11, 700),
    ("KIND_10", "上がり続けるグラフ", 11, 700),
    ("KIND_11", "中身のないスライド", 11, 700),
    ("KIND_12", "合わせ鏡の画面", 11, 700),
    ("KIND_13", "ゴーストの出る夜景", 11, 700),
    ("KIND_14", "アーチの奥の夕方", 11, 700),
    ("KIND_15", "終わらない最後の和音", 11, 700),
    ("KIND_16", "水の底の合唱", 11, 700),
    ("KIND_17", "眠りかけのラジオ", 11, 700),
    ("KIND_18", "夜の高速道路", 11, 700),
    ("KIND_19", "誰も見ていないスクリーンセーバー", 11, 700),
    ("KIND_20", "閉店後の駐車場の屋上", 11, 700),
    ("KIND_21", "いつまでも続く電話の保留音", 11, 700),
    ("KIND_22", "逆回しのこだま", 11, 700),
    ("KIND_23", "止まりかけのオルゴール", 11, 700),
    ("KIND_24", "夢の中で思い出せない歌", 11, 700),
    ("KIND_25", "終わらない読み込み", 11, 700),
    ("KIND_26", "噴水だけが動いている吹き抜け", 11, 700),
    ("KIND_27", "誰も来ない受付の午後", 11, 700),
    ("KIND_28", "隣りの部屋の番組", 11, 700),
    ("KIND_29", "エンドロールのあとの客席", 11, 700),
    ("KIND_30", "歌詞だけが進むカラオケ", 11, 700),
    ("KIND_31", "閉店まぎわのワルツ", 11, 700),
    ("KIND_32", "夜明けまえのプラネタリウム", 11, 700),
    ("KIND_33", "防犯カメラに映る夜", 11, 700),
    ("KIND_34", "天窓の下のプール", 11, 700),
    ("KIND_35", "CD-ROMの中の島", 11, 700),
    ("CLEARED", "保存を消しました", 11, 700),
    ("P_ARP", "ＡＲＰ　こぼれ", 13, 700),
    ("P_EDIT", "ＥＤＩＴ　画面", 13, 700),
    ("K_SPILL", "こぼれ", 11, 400),
    ("K_SPEED", "速さ", 11, 400),
    ("K_HIGH", "高さ", 11, 400),
    ("K_TAIL", "余韻", 11, 400),
    ("K_BRIGHT", "明るさ", 11, 400),
    ("K_COLOUR", "色", 11, 400),
    ("K_SMEAR", "にじみ", 11, 400),
    ("K_SCAN", "走査線", 11, 400),
    ("P_SEL", "ＳＥＬ　指あと", 13, 700),
    ("K_DEPTH", "濃さ", 11, 400),
    ("K_EAR", "音にも", 11, 400),
    ("G_WHIM", "気まぐれ", 11, 400),
    ("G_FORM", "筋書き", 11, 400),
    ("EC_WAIT", "しばらくお待ちください", 12, 700),
    ("PLAY", "再生", 14, 700),
    ("REC", "REC", 14, 700),
    ("RERUN", "（再）", 11, 700),
    ("LY_0", "あの日の　まま", 14, 700),
    ("LY_1", "ことばだけ　ひかる", 14, 700),
    ("LY_2", "とおくで　まわる", 14, 700),
    ("LY_3", "もういちど　きかせて", 14, 700),
    ("LY_4", "しろい　ひかりの　なか", 14, 700),
    ("LY_5", "だれかが　てを　ふった", 14, 700),
    ("CREDIT", "作詞　――　　作曲　――", 14, 700),
    ("HUNG", "（応答なし）", 11, 700),
    ("SIGN", "本日も　ご来店いただき　まことに　ありがとう　ございました", 14, 700),
]
DIGITS = [("N14_", 14, 700), ("N11_", 11, 700), ("N15_", 15, 700), ("N10_", 10, 400)]


def render(font_path, text, px, weight):
    f = ImageFont.truetype(font_path, px)
    try:
        f.set_variation_by_axes([weight])
    except (OSError, AttributeError):
        pass                                           # (a font without the axis: its own weight)
    asc, desc = f.getmetrics()
    w = int(f.getlength(text)) + 2
    h = asc + desc
    im = Image.new("L", (w, h), 0)
    ImageDraw.Draw(im).text((0, 0), text, font=f, fill=255)
    box = im.getbbox()
    if box:                                            # keep the top (the line's place), trim the right
        im = im.crop((0, 0, box[2], h))
    return im, asc


def main():
    font = sys.argv[1] if len(sys.argv) > 1 else os.environ.get(
        "NOTO_JP", os.path.expanduser("~/Library/Fonts/NotoSansJP-VariableFont_wght.ttf"))
    lines = list(LINES)
    for pre, px, wt in DIGITS:
        for d in range(10):
            lines.append((f"{pre}{d}", chr(0xFF10 + d), px, wt))
    data, table, names = bytearray(), [], []
    for name, text, px, wt in lines:
        im, asc = render(font, text, px, wt)
        w, h = im.size
        off = len(data)
        px_ = list(im.tobytes())
        for y in range(h):
            for x in range(0, w, 2):
                a = px_[y * w + x] >> 4
                b = px_[y * w + x + 1] >> 4 if x + 1 < w else 0
                data.append(a << 4 | b)
        table.append((off, w, h, asc))
        names.append((name, text))
    out = os.path.join(os.path.dirname(__file__), "..", "app", "jp_text.h")
    with open(out, "w", encoding="utf-8") as o:
        o.write("/* SPDX-License-Identifier: GPL-3.0-only\n * Copyright (C) 2026 hacha\n"
                " * Glyphs drawn from Noto Sans JP, (c) 2014-2021 Adobe, with Reserved Font Name 'Source', SIL OFL 1.1\n"
                " * (assets/NotoSansJP-OFL.txt). */\n")
        o.write("/* Made by tools/gen_jp.py: NULL CHANNEL's Japanese lines, each a 4-bit alpha bitmap (two pixels a "
                "byte, the\n * left one high), its width, height and baseline. Do not edit: change LINES there. */\n")
        o.write("#pragma once\n#include <stdint.h>\n\nenum {\n")
        for name, text in names:
            o.write(f"    JP_{name},   /* {text} */\n")
        o.write("    JP_N\n};\n")
        o.write("static const struct {\n    uint32_t off;\n    uint16_t w;\n    uint8_t h, asc;\n} JP[JP_N] = {\n")
        for off, w, h, asc in table:
            o.write(f"    {{{off}u, {w}u, {h}u, {asc}u}},\n")
        o.write("};\n")
        o.write(f"static const uint8_t JP_DATA[{len(data)}] = {{\n")
        for i in range(0, len(data), 24):
            o.write("    " + ", ".join(str(b) for b in data[i:i + 24]) + ",\n")
        o.write("};\n")
    print(f"jp_text.h: {len(names)} lines, {len(data)} bytes")


if __name__ == "__main__":
    main()
