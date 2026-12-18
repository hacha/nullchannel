# Licensing

NULL CHANNEL as a whole is distributed under **GPL-3.0-only** (LICENSE). Its parts keep their own notices:

| Part | From | Licence |
| --- | --- | --- |
| `app/app.c`, `app/app.h`, `app/scenes.c`, `app/touch.c`, `app/jp_text.h` (its code; the glyphs: below), `tools/gen_jp.py`, `app/bust.h`, `tools/gen_bust.py`, `app/dsp/nc.c`, `app/dsp/nc.h`, `app/words.tsv`, `app/fm1.toml`, `app/tests/`, `app/docs/` (the manuals and their screenshots), `app/site/` (the front pages, the site's colours, `pages.py`), `firmware.json`, `README.md`, `install.sh`, `mirror.sh`, `serve.sh`, `site.sh`, `test.sh` | NULL CHANNEL, by hacha | GPL-3.0-only |
| `.github/workflows/release.yml` | [fm1-base](https://github.com/charlesvestal/fm1-base)'s template by Charles Vestal (after X0X's and Melodee's), filled in | MPL-2.0 |
| `app/dsp/plate.c` (Dattorro's plate) | [AMB-1](https://github.com/charlesvestal/fm1-amb) by Charles Vestal, its plate after FoMni, with PaperLagoon's changes | MPL-2.0 |
| `build.sh` | [AMB-1](https://github.com/charlesvestal/fm1-amb)'s by Charles Vestal, its name changed | MPL-2.0 |
| `base/` (submodule) | [fm1-base](https://github.com/charlesvestal/fm1-base) by Charles Vestal, on felucca-bsp from [Felucca](https://github.com/hugelton/Felucca) by Leo Kuroshita | MPL-2.0 |

MPL-2.0 is file-level: the MPL files stay MPL-2.0 (changes to them too) and may be combined with GPL code
(MPL-2.0 section 3.3).

## Third-party material

| What | Licence | Where |
| --- | --- | --- |
| Fonts: Barlow Semi Condensed (The Barlow Project Authors), Terminus (Dimitar Toshkov Zhekov), built into the firmware | SIL OFL 1.1 | `base/assets/fonts/`, with their licences |
| Noto Sans JP (Adobe, with Reserved Font Name 'Source'): the Japanese lines on the screen and their English, drawn from it once by `tools/gen_jp.py` into bitmaps in `app/jp_text.h`; the font itself is not in this tree | SIL OFL 1.1 | `assets/NotoSansJP-OFL.txt` |
| JieLi AC79 SDK: `uboot.boot`, `cfg_tool.bin`, `eq_cfg_hw.bin` are read from your SDK checkout at build time and placed in the package; no SDK files are in this tree | Apache-2.0 | <https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK> |

## Trademarks

"M-VAVE" and "FM-1" are trademarks of their respective owners, used here only to say what hardware NULL CHANNEL
runs on. NULL CHANNEL is independent firmware; it is not affiliated with, endorsed by or supported by any of them.

## Radio

NULL CHANNEL never enables the Bluetooth / Wi-Fi radio of the hardware.
