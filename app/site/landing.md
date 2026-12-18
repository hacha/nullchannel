# NULL CHANNEL

![The start-up screen: snow, with NULL CHANNEL in pink letters and うつろみ専門放送 in pale blue over it](manual/img/screen-start.png "NULL CHANNEL")

NULL CHANNEL turns the M-VAVE FM-1 into a television left on late at night. Slow, washed-out music you seem to have heard somewhere plays without end, with pictures on the small screen: a late-night vaporwave station. There are six channels, each with its own world, and thirty programmes on each, from the usual to night, morning, the broadcast's end and the rerun after it. The channels and programmes change by themselves if you leave it alone. Everything you hear is made on the device; no recordings are used.

![The picture of CH 03, programme 1: a bust in profile, a banded setting sun, a glowing grid floor; in green, 番組01 at the top left with ずっといる歌 under it, and CH03 at the top right](manual/img/screen-channel.png "CH 03, programme 1")

You never need to play the keys; a key only leaves a mark on the picture. Press REC to catch a moment of the music and repeat it, or OCT to jump somewhere by chance. SAVE keeps the state.

The screen is in Japanese. To add a small line of English under the words, open GLO and turn K4 (英語) to する. A screen reader can also read the screen out in English: connect the FM-1 by USB and open the [FM-1 Screen Reader](https://charlesvestal.github.io/fm1-reader/).

This is version {{VERSION}}. It keeps only its own settings and one saved state, and reads nothing another firmware saved, so back that up first. You install it at your own risk, and the installer can put M-VAVE's own firmware back.

- [Try it in the browser](emu/). Play it right here, with sound. It runs the same code as the FM-1, so you don't need one.
- [Install](install/) it from Chrome or Edge, with the FM-1 connected by USB.
- The [Manual](manual/) explains the channels and programmes, what the set does by itself, the pages, catching with REC, OCT and the eye-catch, and SAVE.
- [Download {{PKG}}](firmware/{{PKG}}) to use the command-line installer: `python3 base/tools/fm1_install.py {{PKG}}` (in the source).
- The [Source](https://github.com/hacha/nullchannel) is under GPL-3.0-only. It's built on fm1-base (MPL-2.0) and felucca-bsp, which come from Felucca by Leo Kuroshita, Hügelton Instruments. The plate reverb comes from AMB-1 by Charles Vestal (MPL-2.0). The fonts are Barlow Semi Condensed and Terminus, and the Japanese lines and their English are drawn from Noto Sans JP (all SIL Open Font License 1.1).

M-VAVE and FM-1 are trademarks of their owners. NULL CHANNEL is not affiliated with M-VAVE.
