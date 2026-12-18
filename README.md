# NULL CHANNEL

![NULL CHANNEL](app/docs/img/screen-start.png)

A late-night channel for the M-VAVE FM-1.

NULL CHANNEL turns the FM-1 into a television left on late at night. Slow, washed-out music you seem to have heard
somewhere plays without end, with pictures on the small screen. There are six channels (CH 02, 03, 06, 09, 12 and 62),
each with its own world, and thirty programmes on each, at five hours: the usual, night, morning, the broadcast's end
and the rerun after it. The channels and programmes change by themselves if you leave it alone. Everything you hear is
made on the device; no recordings are used. You never need to play the keys (pressing one leaves a mark on the
picture). REC catches a moment of the music and repeats it, OCT jumps somewhere by chance with an eye-catch, eight
pages along the bottom shape the sound and the picture, and SAVE keeps the state. The screen is in Japanese; GLO's K4
(英語) adds a small line of English under the words, and the
[FM-1 Screen Reader](https://github.com/charlesvestal/fm1-reader) reads it out in English. The manual:
[app/docs/MANUAL.md](app/docs/MANUAL.md) (日本語: [app/docs/MANUAL.ja.md](app/docs/MANUAL.ja.md)); as a web page:
`./site.sh --preview`.

**Version 1.0.** It keeps only its own settings and one saved state. It reads nothing another firmware saved, and
that may not be there when you go back to it: back it up first.

## Get it

- Download: the package (`nullchannel-X.Y.fwsc`) is on [GitHub Releases](https://github.com/hacha/nullchannel/releases).
  It is built there from this source, and signed so that you can check it.
- The web page, with the manual and an emulator to try it in the browser: https://hacha.github.io/nullchannel/
- Install: connect the FM-1 by USB and open the install page, https://hacha.github.io/nullchannel/install/, in Chrome
  or Edge. It writes the package for you. From a clone, `./install.sh` does the same (it builds first).
- Back up what the stock firmware saved before you install, if you need it.

## Build

```sh
./build.sh --host                     # host simulator (a C compiler is enough)
./test.sh                             # the host tests: the scripts in app/tests (or name some: ./test.sh basic)
./build.sh --web && ./serve.sh        # the emulator in the browser: http://localhost:8000/ (needs Emscripten)
./build.sh                            # device firmware: app/build/nullchannel.fwsc
./install.sh                          # build, then write it to an FM-1 connected by USB (--info: only its identity)
./mirror.sh [port]                    # the FM-1's screen live in Chrome or Edge over USB (port 8123 if none)
```

The tests write their output into `app/build/host`. `tools/gen_jp.py` draws the Japanese lines the screen shows into
`app/jp_text.h` from Noto Sans JP (it needs Pillow and the font), and `tools/gen_bust.py` models the marble bust of
CH 03 and writes it as `app/bust.h` (it needs numpy, scipy and Pillow). The host's own commands and checks are
in the host section at the end of `app/app.c`.

## Licence

GPL-3.0-only (see LICENSE; LICENSING.md says what is under which licence). Built on
[fm1-base](https://github.com/charlesvestal/fm1-base) by Charles Vestal (MPL-2.0) and felucca-bsp, from
[Felucca](https://github.com/hugelton/Felucca) by Leo Kuroshita, Hügelton Instruments. The plate reverb and `build.sh`
come from [AMB-1](https://github.com/charlesvestal/fm1-amb) by Charles Vestal (MPL-2.0). See LICENSING.md. "M-VAVE"
and "FM-1" are trademarks of their owners; NULL CHANNEL is independent firmware, not affiliated with or endorsed by
them. It never enables Bluetooth or Wi-Fi.
