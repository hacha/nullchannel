#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 hacha
"""NULL CHANNEL's Japanese on the screen: each line it shows, drawn once here from Noto Sans JP (SIL OFL 1.1) into a
4-bit alpha bitmap, and written as app/jp_text.h. The firmware's fonts have no Japanese; these lines are the only
Japanese it draws. A line may carry an English gloss (a fifth field): drawn small under it or beside it when GLO's
K4 asks for English (GL_PX, GL_WT), in its own table, GL; JP_GL maps a line to its gloss (0: none, else its index
and 1). GL_TEXT holds each gloss as text too, for a screen reader (7-bit only: a gloss is ASCII). Run it again after
changing LINES:

    python3 tools/gen_jp.py [path to NotoSansJP-VariableFont_wght.ttf]

(default: ~/Library/Fonts/NotoSansJP-VariableFont_wght.ttf, or $NOTO_JP). Needs Pillow."""
import os
import sys
from PIL import Image, ImageDraw, ImageFont

# (name, text, px, weight[, gloss]): the lines; DIGITS makes ０..９ at a size as name0..name9
GL_PX, GL_WT, GL_SS = 9, 600, 4                        # the glosses' size and weight; drawn that many times larger
                                                       # and made small (at 9 px the letters' gaps go uneven)
COL_W = 56                                             # (a knob's column: a gloss wider is told)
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
    ("G_AUTO", "ひとりでに", 11, 400, "by itself"),
    ("G_LIGHT", "明かり", 11, 400, "lights"),
    ("G_ON", "する", 11, 700, "on"),
    ("G_OFF", "しない", 11, 700, "never"),
    ("G_LOAD", "負荷", 9, 400, "load"),
    ("P_FX", "ＦＸ　質感", 13, 700, "texture"),
    ("P_LFO", "ＬＦＯ　ゆれ", 13, 700, "sway"),
    ("P_ENV", "ＥＮＶ　部屋", 13, 700, "room"),
    ("P_SEQ", "ＳＥＱ　流れ", 13, 700, "flow"),
    ("K_GRIT", "ざらつき", 11, 400, "grit"),
    ("K_DRIVE", "歪み", 11, 400, "heat"),
    ("K_NARROW", "狭さ", 11, 400, "narrow"),
    ("K_DUST", "ちり", 11, 400, "dust"),
    ("K_WOW", "深さ", 11, 400, "depth"),
    ("K_FLUTTER", "細かさ", 11, 400, "fine"),
    ("K_SWELL", "うねり", 11, 400, "swell"),
    ("K_DRAG", "引っかかり", 11, 400, "snag"),
    ("K_ROOM", "響き", 11, 400, "echo"),
    ("K_FAR", "遠さ", 11, 400, "distance"),
    ("K_WIDE", "広がり", 11, 400, "width"),
    ("K_HAZE", "霞", 11, 400, "haze"),
    ("K_LOOP", "ループ", 11, 400, "loop"),
    ("K_FORM", "筋書き", 11, 400, "plot"),
    ("K_FRAG", "断片", 11, 400, "fragments"),
    ("K_SLOW", "遅さ", 11, 400, "slowness"),
    ("SAVED", "保存しました", 11, 700, "saved"),
    # the kinds' names, in the engine's order (nc.c ST_*): SEL shows the programme's
    ("KIND_0", "ずっといる歌", 11, 700, "the song that stays"),
    ("KIND_1", "水面とイルカ", 11, 700, "the surface and the dolphins"),
    ("KIND_2", "回る円盤", 11, 700, "the turning disc"),
    ("KIND_3", "もやの中の層", 11, 700, "layers in the haze"),
    ("KIND_4", "連なるダイアログ", 11, 700, "dialog boxes, one after another"),
    ("KIND_5", "雲のデスクトップ", 11, 700, "a desktop of clouds"),
    ("KIND_6", "たどり着けない店", 11, 700, "the shop you never reach"),
    ("KIND_7", "誰も乗らないエスカレーター", 11, 700, "the escalator no one rides"),
    ("KIND_8", "開かないエレベ", 11, 700, "the lift that won't open"),
    ("KIND_9", "ありもしない会社", 11, 700, "a company that isn't there"),
    ("KIND_10", "上がり続けるグラフ", 11, 700, "the graph that keeps rising"),
    ("KIND_11", "中身のないスライド", 11, 700, "slides with nothing on them"),
    ("KIND_12", "合わせ鏡の画面", 11, 700, "screens in facing mirrors"),
    ("KIND_13", "ゴーストの出る夜景", 11, 700, "a night view with ghosts"),
    ("KIND_14", "アーチの奥の夕方", 11, 700, "evening beyond the arch"),
    ("KIND_15", "終わらない最後の和音", 11, 700, "the last chord, never ending"),
    ("KIND_16", "水の底の合唱", 11, 700, "a choir under the water"),
    ("KIND_17", "眠りかけのラジオ", 11, 700, "a radio falling asleep"),
    ("KIND_18", "夜の高速道路", 11, 700, "the motorway at night"),
    ("KIND_19", "誰も見ていないスクリーンセーバー", 11, 700, "a screensaver no one watches"),
    ("KIND_20", "閉店後の駐車場の屋上", 11, 700, "the car park roof after closing"),
    ("KIND_21", "いつまでも続く電話の保留音", 11, 700, "hold music that goes on and on"),
    ("KIND_22", "逆回しのこだま", 11, 700, "an echo played backwards"),
    ("KIND_23", "止まりかけのオルゴール", 11, 700, "a music box running down"),
    ("KIND_24", "夢の中で思い出せない歌", 11, 700, "the song you can't recall in a dream"),
    ("KIND_25", "終わらない読み込み", 11, 700, "loading, never done"),
    ("KIND_26", "噴水だけが動いている吹き抜け", 11, 700, "an atrium where only the fountain moves"),
    ("KIND_27", "誰も来ない受付の午後", 11, 700, "afternoon at a reception no one visits"),
    ("KIND_28", "隣りの部屋の番組", 11, 700, "the programme in the next room"),
    ("KIND_29", "エンドロールのあとの客席", 11, 700, "the seats after the credits"),
    ("KIND_30", "歌詞だけが進むカラオケ", 11, 700, "karaoke where only the words go on"),
    ("KIND_31", "閉店まぎわのワルツ", 11, 700, "a waltz just before closing"),
    ("KIND_32", "夜明けまえのプラネタリウム", 11, 700, "the planetarium before dawn"),
    ("KIND_33", "防犯カメラに映る夜", 11, 700, "the night on the security camera"),
    ("KIND_34", "天窓の下のプール", 11, 700, "the pool under the skylight"),
    ("KIND_35", "CD-ROMの中の島", 11, 700, "the island inside the CD-ROM"),
    ("KIND_36", "終電のあとのホーム", 11, 700, "the platform after the last train"),
    ("KIND_37", "高層階のラウンジ", 11, 700, "the lounge on a high floor"),
    ("KIND_38", "雨のタクシー", 11, 700, "a taxi in the rain"),
    ("KIND_39", "名前の出ない香水のコマーシャル", 11, 700, "a perfume ad that never says its name"),
    ("KIND_40", "深夜のコインランドリー", 11, 700, "a launderette late at night"),
    ("KIND_41", "古い伝言の残る留守番電話", 11, 700, "an answering machine with old messages on it"),
    ("CLEARED", "保存を消しました", 11, 700, "save cleared"),
    ("P_ARP", "ＡＲＰ　こぼれ", 13, 700, "spill"),
    ("P_EDIT", "ＥＤＩＴ　画面", 13, 700, "picture"),
    ("K_SPILL", "こぼれ", 11, 400, "spill"),
    ("K_SPEED", "速さ", 11, 400, "pace"),
    ("K_HIGH", "高さ", 11, 400, "height"),
    ("K_TAIL", "余韻", 11, 400, "linger"),
    ("K_BRIGHT", "明るさ", 11, 400, "light"),
    ("K_COLOUR", "色", 11, 400, "colour"),
    ("K_SKEW", "よれ", 11, 400, "skew"),
    ("K_LINES", "すじ", 11, 400, "lines"),
    ("P_SEL", "ＳＥＬ　指あと", 13, 700, "fingerprints"),
    ("K_DEPTH", "濃さ", 11, 400, "ink"),
    ("K_EAR", "音にも", 11, 400, "in the sound"),
    ("G_WHIM", "気まぐれ", 11, 400, "whim"),
    ("G_LANG", "英語", 11, 400, "english"),
    ("EC_WAIT", "しばらくお待ちください", 12, 700),
    ("PLAY", "再生", 14, 700),
    ("REC", "REC", 14, 700),
    ("VOL", "音量", 14, 700, "volume"),
    ("RERUN", "（再）", 11, 700),
    ("LY_0", "あの日の　まま", 14, 700),
    ("LY_1", "ことばだけ　ひかる", 14, 700),
    ("LY_2", "とおくで　まわる", 14, 700),
    ("LY_3", "もういちど　きかせて", 14, 700),
    ("LY_4", "しろい　ひかりの　なか", 14, 700),
    ("LY_5", "だれかが　てを　ふった", 14, 700),
    ("CREDIT", "作詞　――　　作曲　――", 14, 700),
    ("HUNG", "（応答なし）", 11, 700),
    ("BOARD", "本日の運転は終了しました", 11, 400),
    ("HIRED", "賃走", 11, 700),
    ("PF_0", "夜が　覚えている", 14, 500),
    ("PF_1", "その名は", 14, 500),
    ("NEON", "コインランドリー", 14, 700),
    ("MSGS", "用件", 9, 400),
    ("SIGN", "本日も　ご来店いただき　まことに　ありがとう　ございました", 14, 700),
]
DIGITS = [("N14_", 14, 700), ("N11_", 11, 700), ("N15_", 15, 700), ("N10_", 10, 400)]


def render(font_path, text, px, weight, ss=1):
    f = ImageFont.truetype(font_path, px * ss)
    try:
        f.set_variation_by_axes([weight])
    except (OSError, AttributeError):
        pass                                           # (a font without the axis: its own weight)
    asc, desc = f.getmetrics()
    w = int(f.getlength(text)) + 2 * ss
    h = asc + desc
    im = Image.new("L", (w, h), 0)
    ImageDraw.Draw(im).text((0, 0), text, font=f, fill=255)
    if ss > 1:                                         # (larger, then small)
        w, h, asc = -(-w // ss), -(-h // ss), (asc + ss // 2) // ss
        im = im.resize((w, h), Image.LANCZOS)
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
    gdata, gtable, gmap = bytearray(), [], []

    def pack(im, buf):
        w, h = im.size
        px_ = list(im.tobytes())
        for y in range(h):
            for x in range(0, w, 2):
                a = px_[y * w + x] >> 4
                b = px_[y * w + x + 1] >> 4 if x + 1 < w else 0
                buf.append(a << 4 | b)
    for name, text, px, wt, *gloss in lines:
        im, asc = render(font, text, px, wt)
        w, h = im.size
        off = len(data)
        pack(im, data)
        table.append((off, w, h, asc))
        names.append((name, text))
        if gloss:
            assert all(32 <= ord(c) < 127 and c not in '"\\' for c in gloss[0]), f"{name}: a gloss is plain ASCII"
            gm, gasc = render(font, gloss[0], GL_PX, GL_WT, GL_SS)
            gtable.append((len(gdata), gm.size[0], gm.size[1], gasc, gloss[0]))
            pack(gm, gdata)
            gmap.append(len(gtable))
            if (name.startswith("K_") or name.startswith("G_")) and gm.size[0] > COL_W:
                print(f"  wide: {name} '{gloss[0]}' {gm.size[0]} px (a column: {COL_W})")
        else:
            gmap.append(0)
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
        o.write(f"/* the English glosses ({GL_PX} px): each line's (JP_GL: 0 none, else its index and 1) */\n")
        o.write(f"#define GL_N {len(gtable)}\n")
        o.write("static const struct {\n    uint32_t off;\n    uint16_t w;\n    uint8_t h, asc;\n} GL[GL_N] = {\n")
        for off, w, h, asc, text in gtable:
            o.write(f"    {{{off}u, {w}u, {h}u, {asc}u}},   /* {text} */\n")
        o.write("};\n")
        o.write("static const char *const GL_TEXT[GL_N] = {   /* (each as text: a screen reader's) */\n")
        for i in range(0, len(gtable), 4):
            o.write("    " + " ".join(f'"{g[4]}",' for g in gtable[i:i + 4]) + "\n")
        o.write("};\n")
        o.write("static const uint8_t JP_GL[JP_N] = {\n")
        for i in range(0, len(gmap), 24):
            o.write("    " + ", ".join(str(b) for b in gmap[i:i + 24]) + ",\n")
        o.write("};\n")
        o.write(f"static const uint8_t GL_DATA[{len(gdata)}] = {{\n")
        for i in range(0, len(gdata), 24):
            o.write("    " + ", ".join(str(b) for b in gdata[i:i + 24]) + ",\n")
        o.write("};\n")
    assert len(gtable) < 255
    print(f"jp_text.h: {len(names)} lines, {len(data)} bytes; {len(gtable)} glosses, {len(gdata)} bytes")


if __name__ == "__main__":
    main()
