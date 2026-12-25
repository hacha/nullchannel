# NULL CHANNEL

[日本語](MANUAL.ja.md)

NULL CHANNEL is firmware that turns the M-VAVE FM-1 into a television that is always on. Slow, washed-out music you seem to have heard somewhere plays without end, with pictures on the small screen. A late-night vaporwave station.

You never need to play the keys. Everything you hear is made on the device itself; no recordings are used.

This manual calls the FM-1 running it 'the set', as you would a television.

## Contents

1. Installation
2. Power-on
3. The screen
4. Controls
5. Channels and programmes
6. What the set does by itself
7. Pages
8. Catching (REC)
9. OCT and the eye-catch
10. SAVE
11. The screen on a computer
12. Licence

---

## 1. Installation

Connect the FM-1 by USB and use one of these.

- The install page, https://hacha.github.io/nullchannel/install/, in Chrome or Edge. It writes the package for you.
- The package `nullchannel-X.Y.fwsc` from [GitHub Releases](https://github.com/hacha/nullchannel/releases), with the command-line installer of fm1-base (the base these firmwares are built on): `python3 base/tools/fm1_install.py nullchannel-X.Y.fwsc` (in the source).
- From the source, `./install.sh`. It builds, then writes.

The source is at https://github.com/hacha/nullchannel. `./install.sh --info` shows the identity of the connected FM-1.

NULL CHANNEL keeps only its own settings and one saved state. It doesn't read what the stock firmware saved (its sounds and so on), and that may not be there when you go back, so if you need it, back it up with the stock firmware before you install.

You install it at your own risk. To go back to the stock firmware, use M-VAVE's own firmware file through fm1-base's installer.

---

## 2. Power-on

Switch the FM-1 on. For about 3 seconds the screen shows snow with NULL CHANNEL and うつろみ専門放送 (a station for drifting minds). Then the channel appears and the sound starts by itself. You don't need to press PLAY.

![The start-up screen: snow, with NULL CHANNEL in pink letters and うつろみ専門放送 in pale blue over it](img/screen-start.png "Power-on")

It starts where you last kept it with [SAVE](#10-save). If nothing is kept, it starts at CH 03, programme 1.

### A few things to know

The controls keep the same habits everywhere.

- **The buttons FX, LFO, ENV, SEQ, ARP, EDIT, SEL and GLO open the page of that name.** SAVE, REC and HOME do what they say, too. OCT has a job of its own here (see [Controls](#4-controls)).
- **When a page is open, K1 to K4 turn four plain values.** Their names and values show along the bottom of the screen. With no page open, K1 to K4 move something you can't see (see [Controls](#4-controls)).
- **SELECT (the knob) turns through the pages.**
- **HOME clears whatever is drawn over the picture. If nothing is drawn over it, HOME shows the programme and the channel.**
- **No button needs to be held with another.**
- **MASTER is the volume.** There is no volume in the settings.
- **The screen is in Japanese.** To add small English to the words, open GLO and turn K4 (英語) to the right (see [GLO](#glo)).

### Your first five minutes

1. Switch it on and listen. Press nothing for a while, and watch the picture.
2. Turn ALGORITHM. After a moment of snow, you are on another channel (see [Channels and programmes](#5-channels-and-programmes)).
3. Turn PRESETS. You are on another programme of the same channel, and its name shows.
4. Press HOME. The programme's number and name and the channel show. Press it again and they are gone.
5. Press FX to open the page and turn K1. You hear the sound change (see [Pages](#7-pages)). Press HOME and the page is gone.
6. Press OCT+. After a short eye-catch, a programme on another channel begins (see [OCT and the eye-catch](#9-oct-and-the-eye-catch)).
7. Press SAVE where you like it. Next time you switch on, it starts there (see [SAVE](#10-save)).

---

## 3. The screen

The picture fills the screen. It moves with the music, and goes dark when a song ends.

![The picture of CH 03, programme 1: a bust in profile, a banded setting sun, a glowing grid floor; in green, 番組01 at the top left with ずっといる歌 under it, and CH03 at the top right](img/screen-channel.png "CH 03, programme 1")

- **The picture.** It is different for each programme (see [Channels and programmes](#5-channels-and-programmes)).
- **The green numbers, at the top.** The programme at the top left (番組01), the channel at the top right (CH03). The programme at the top left goes with the left knob, PRESETS; the channel at the top right goes with the right knob, ALGORITHM. They show for a few seconds each time the channel or the programme changes. After a change of channel, they wait for the static to end and the programme's picture to appear.
- **The page, along the bottom.** When you open a page such as FX, it appears at the bottom (see [Pages](#7-pages)).
- **Messages.** Words such as 保存しました (saved) show under the programme's number.

Each time the programme changes, its name shows under the programme's number. Press HOME when nothing is on the screen and the name shows too.

![The screen when the programme has changed: the programme's name under its number, at the top left](img/screen-name.png "The programme's name")

When you turn MASTER, 音量 (volume) and a green bar show along the bottom of the screen for a moment, like the volume display of an old TV. If a page is open, it shows just above the page.

HOME clears everything drawn over the picture (the page, the number, the volume bar, a message) at once. When nothing is drawn over it, the programme and the channel show.

---

## 4. Controls

| Control | What it does |
| --- | --- |
| MASTER | The volume, as on the stock firmware. Turning it shows the volume on the screen for a moment. There is no volume in the settings. |
| ALGORITHM | Turns the channel. Between channels there is a moment of snow (see [Channels and programmes](#5-channels-and-programmes)). |
| PRESETS | Turns the programme within the channel. No snow. |
| K1 to K4 | With no page open, something in the sound you can't see (see below). With a page open, that page's four values (see [Pages](#7-pages)). |
| The keys | Every press leaves a mark on the picture. It stays while the key is held and fades when you let go. The sound changes a little too (see [SEL](#sel)). They don't play notes. |
| PLAY | Switches the set off and on. Off, the picture shrinks to a line, then a dot, and goes dark, like an old CRT, and the sound stops. Press again to turn it back on. |
| FX, LFO, ENV, SEQ, ARP, EDIT, SEL, GLO | Open a page along the bottom of the screen. The same button again closes it (see [Pages](#7-pages)). |
| SELECT (the knob) | Turns through the pages. With none open, it opens the last one you used. |
| SEL (the button) | Opens the page that sets the keys' marks (see [SEL](#sel)). Not the same as SELECT. |
| HOME | Clears what is drawn over the picture at once: the open page, the number, the volume bar, a message. When nothing is drawn over the picture, it shows the programme and the channel. What belongs to the broadcast itself (a commercial, the station ident, the test card, the eye-catch; see [Channels and programmes](#5-channels-and-programmes) and [OCT and the eye-catch](#9-oct-and-the-eye-catch)) stays. |
| SAVE | A tap keeps the set as it is. Held for 0.7 seconds, it clears what was kept (see [SAVE](#10-save)). |
| REC | Catches a stretch of the music (how long is left to chance) and repeats it; held, forgets it (see [Catching (REC)](#8-catching-rec)). |
| OCT+ | Jumps to a random programme on another channel (see [OCT and the eye-catch](#9-oct-and-the-eye-catch)). |
| OCT- | Jumps to another programme on this channel. |

With no page open, K1 to K4 move something in the sound you can't see. Turning them may make the sound sink, linger, go far or wear, but a knob has no fixed meaning, and what it does drifts slowly over time. The picture changes faintly with it, and plainly for a moment while you turn.

No control is held together with another. The only hold is SAVE.

Now and then a key's light comes on. The way depends on the channel, and how much is set with 明かり on [GLO](#glo). A page's button is lit while its page is open. REC is lit while it catches a stretch and while one is kept, and SAVE for a moment after a save or a clear.

---

## 5. Channels and programmes

ALGORITHM is the dial. From low to high it goes CH 02, CH 03, CH 06, CH 09, CH 12, CH 24, CH 62, and after the last it wraps to the first.

When you change channel, a moment of snow shows, like an old TV, and then the programme. The programme number stays as it was (the same [hour](#the-five-hours) and the same place in the channel).

PRESETS turns the programme within a channel, without snow. Each channel has 30 programmes (programmes 1 to 30; the screen shows them as 番組01 and so on).

A channel's six kinds of programme come back at five [hours](#the-five-hours). Programmes 1 to 6 are the kinds as they are; 7 to 12, 13 to 18, 19 to 24 and 25 to 30 are the same kinds at other hours.

A programme plays one song for some minutes. The song ends by fading, by the tape stopping, or by melting, and then the next song of the same kind begins. The songs are made by the set; it isn't playing recordings.

### The five hours

- **Programmes 1 to 6.** Each kind as it is.
- **Programmes 7 to 12: night.** Slower, darker, with more echo. The drums go half-time, and the picture has a moon and stars.
- **Programmes 13 to 18: morning.** A little brighter. Warm light comes from the upper left, and a clock sits at the upper right, like a morning show (hidden while the channel's number shows).
- **Programmes 19 to 24: the broadcast's end.** Far and dull. Thin snow lies over the picture, and now and then the signal weakens for a moment. The shops are closed, and the office has finished for the day.
- **Programmes 25 to 30: the rerun.** Late at night, after the broadcast has ended, the songs of programmes 1 to 6 play again off a worn videotape. A little slow and muffled, the sound wavers and now and then drops out for a moment. The picture's colours are faded, its red and blue a little apart, and the tape's band drifts slowly over it. As each song starts, the tape deck's own ▶ 再生 (play) shows at the lower left. The programme's name has （再） (rerun) after it, as in a paper's TV listings.

At night, in the morning, at the broadcast's end and in the rerun, something comes on between songs, depending on the hour. It may also come on as you arrive at a programme. Then the programme's and the channel's numbers show when it is over and the song begins.

- **Night.** A station ident. Bells rise slowly, and a chord stays. The picture is an orbit around nothing, or a radio tower, with the station's name.
- **Morning.** A short commercial. The picture is an empty pedestal (with a NEW badge), a floating sphere or a morning window, and it ends with a little sung "la la la laa".

  Instead of a commercial, there may be a weather forecast: きょうの天気 (today's weather) for 朝・昼・夜 (morning, noon, night). Only the night's weather is one of しずか (quiet), なつかしい (nostalgic) or とおい (far).
- **The broadcast's end.** In the silence, a test card (colour bars or a circle pattern) with 本日の放送は終了しました (today's broadcast has ended).
- **The rerun.** When a song ends, the tape deck's blue screen: the blank stretch of tape between two recordings.

![CH 03, programme 7, at night: a thin moon instead of the sun, stars in the dark sky, the bust pale blue](img/screen-night.png "Night")

![CH 03, programme 13, in the morning: light slanting in from the upper left, the bust rose-coloured, a clock reading 6:52 at the upper right](img/screen-morning.png "Morning")

![CH 03, programme 19, at the broadcast's end: blue-green colours, the sun sunk to a trace on the horizon, thin snow over everything](img/screen-end.png "The broadcast's end")

![The rerun: CH 03 programme 25. The same sunset and bust as programme 1, faded, the red and blue a little apart](img/screen-rerun.png "The rerun")

### The channels

Each channel has six kinds. The numbers below are programmes 1 to 6. The same kind at night is +6, in the morning +12, at the broadcast's end +18, and in the rerun +24.

Some pictures answer the sound. Bells sparkle, and the elevator (CH 09, programme 3) rises floor by floor with its chime.

**CH 02.** A big room that echoes.

1. 合わせ鏡の画面 (screens in facing mirrors)
2. ゴーストの出る夜景 (a night view with ghosts)
3. アーチの奥の夕方 (evening beyond the arch)
4. 逆回しのこだま (an echo played backwards)
5. 隣りの部屋の番組 (the programme in the next room)
6. 天窓の下のプール (the pool under the skylight)

In the sixth, an old ballad echoes round a tiled indoor pool, and the water laps slowly. The water's light wavers on the walls, and at night only the lights under the water are on.

**CH 03.** NULL CHANNEL's face, mostly slowed songs.

1. ずっといる歌 (the song that stays)
2. 水面とイルカ (the surface and the dolphins)
3. 回る円盤 (the turning disc)
4. 夜の高速道路 (the motorway at night)
5. 夢の中で思い出せない歌 (the song you can't recall in a dream)
6. 歌詞だけが進むカラオケ (karaoke where only the words go on)

In the sixth, a guide melody plays where the singer would be, and the words on the screen are coloured in, though no one sings them. The credits at the start of each song have no names in them.

**CH 06.** Computer screens, and haze.

1. もやの中の層 (layers in the haze)
2. 連なるダイアログ (dialog boxes, one after another)
3. 雲のデスクトップ (a desktop of clouds)
4. 誰も見ていないスクリーンセーバー (a screensaver no one watches)
5. 終わらない読み込み (loading, never done)
6. CD-ROMの中の島 (the island inside the CD-ROM)

In the sixth, an old computer's window shows a tropical island, and the arrow pointer moves from place to place on it, though nothing opens. At the broadcast's end, the window stops responding.

**CH 09.** A shopping mall with no one in it.

1. たどり着けない店 (the shop you never reach)
2. 誰も乗らないエスカレーター (the escalator no one rides)
3. 開かないエレベ (the lift that won't open)
4. 閉店後の駐車場の屋上 (the car park roof after closing)
5. 噴水だけが動いている吹き抜け (an atrium where only the fountain moves)
6. 閉店まぎわのワルツ (a waltz just before closing)

In the sixth, a waltz telling the shoppers it is closing time plays from the ceiling's speakers, and over a shop with its shutter half down, a sign spells out its thanks for the day.

**CH 12.** A company, an office.

1. ありもしない会社 (a company that isn't there)
2. 上がり続けるグラフ (the graph that keeps rising)
3. 中身のないスライド (slides with nothing on them)
4. いつまでも続く電話の保留音 (hold music that goes on and on)
5. 誰も来ない受付の午後 (afternoon at a reception no one visits)
6. 防犯カメラに映る夜 (the night on the security camera)

In the sixth, music plays to an empty building, and the security cameras' screen, split in four, shows the corridor, the lifts and the rest. Now and then a lift's doors open, but no one comes out.

**CH 24.** The city, always seen from inside.

1. 終電のあとのホーム (the platform after the last train)
2. 高層階のラウンジ (the lounge on a high floor)
3. 雨のタクシー (a taxi in the rain)
4. 名前の出ない香水のコマーシャル (a perfume ad that never says its name)
5. 深夜のコインランドリー (a launderette late at night)
6. 古い伝言の残る留守番電話 (an answering machine with old messages on it)

Its songs are something like smooth jazz, on electric piano, fretless bass and saxophone, and short pieces of them are caught and repeated again and again. On the platform the departure bells ring now and then and a light catches the rails, but no train comes, and the board says today's service is over. The song on the taxi's radio catches just before its chorus and goes back to the verse, while the meter climbs and nobody is at the wheel. Every four bars the perfume ad builds to the name, goes black and starts over. The launderette's dryer always has one minute left, and the answering machine's four messages get lower and duller in turn, then the first comes round again.

**CH 62.** Endings that don't end.

1. 終わらない最後の和音 (the last chord, never ending)
2. 水の底の合唱 (a choir under the water)
3. 眠りかけのラジオ (a radio falling asleep)
4. 止まりかけのオルゴール (a music box running down)
5. エンドロールのあとの客席 (the seats after the credits)
6. 夜明けまえのプラネタリウム (the planetarium before dawn)

In the sixth, over the projector the stars turn slowly, and the light of dawn climbs the foot of the dome and falls back again. Morning never comes.

---

## 6. What the set does by itself

The music is slowed and worn like an old tape. It wavers, and sometimes it catches.

Without your touching anything, the set does the following. How often depends on the programme and on the [SEQ](#seq) page.

- **Loops.** A few bars are played again, several times.
- **Chops.** Two bars, cut and repeated over and over.
- **Fragments.** The tape stays on one piece: a stutter, silence, reversed, slower still, or stretched. Sometimes the piece is cut off the beat, so it stumbles, or joins in the middle of a note.
- **Muffling.** A loop begins muffled, as if through a wall, and opens up.
- **Songs ending.** After some minutes a song ends, and the next song of the same kind begins.

On CH 03, the loops come in an order set for each song. Each kind of programme has its own order. Only 夢の中で思い出せない歌 (the song you can't recall in a dream) has none.

- **ずっといる歌 (the song that stays).** Long loops come first, then a short loop and a stretch cut three beats at a time. Some songs end on a fine stutter.
- **水面とイルカ (the surface and the dolphins).** A short loop comes between the long ones.
- **回る円盤 (the turning disc).** It starts by repeating one bar over and over, like a skipping needle. It usually ends on a fine stutter.
- **夜の高速道路 (the motorway at night).** A long loop goes round many times. It never ends on a stutter.

On CH 12 and CH 09 the loops also come in a set order, but more quietly. On CH 12, long and short loops come in a tidy order, and the hold music goes round the same stretch many times. On CH 09, a long loop just comes now and then.

On CH 24 too the loops come in a set order, and there are more of them than on any other channel. Early on, 終電のあとのホーム (the platform after the last train) and 雨のタクシー (a taxi in the rain) catch a bar or two, and 名前の出ない香水のコマーシャル (a perfume ad that never says its name) its four bars whole, and repeat it many times. Then comes a stutter, a short loop again and a stretch cut three beats at a time. They usually end on a fine stutter. 高層階のラウンジ (the lounge on a high floor) is hardly slowed, and has only a long loop now and then. 深夜のコインランドリー (a launderette late at night) goes round whole bars, with no fine chopping.

On CH 06, CH 02 and CH 62, in 夢の中で思い出せない歌 and in 古い伝言の残る留守番電話 (an answering machine with old messages on it), the loops usually come by chance. Now and then a song has its long loops in a set order. How much of this there is can be changed with 筋書き on [SEQ](#seq).

The picture follows the music. It runs at the music's speed, and when a loop repeats bars, the picture goes back too (a line of noise runs up the screen). It darkens when a song ends, and slips sideways when the tape catches.

Left alone, the set also changes channel or programme now and then (ひとりでに on [GLO](#glo)). The pages' values also drift by themselves, a little at a time (気まぐれ on [GLO](#glo); SEL is left out; set it to しない to stop it).

---

## 7. Pages

Eight pages open along the bottom of the screen: FX, LFO, ENV, SEQ, ARP, EDIT, SEL and GLO.

![The FX page open along the bottom: four columns, each with a name and a bar](img/screen-fx.png "FX 質感")

A page opens with its button or with SELECT. Its title shows at the top (for example FX 質感 (texture)). Each of K1 to K4 has one column, with a name and a bar.

The small mark on a bar shows where that value starts (its default). Turn the value back to the mark and it stops there exactly.

A page closes when you press the same button again, press HOME, or leave it untouched for 8 seconds. While a page is open, the set doesn't change channel by itself.

A row of 8 small bars shows which page is open: its bar is bright and tall.

The pages' values (except GLO's) are kept only by SAVE. Otherwise each power-on starts with the defaults. The values apply to every channel.

Sound values act at once and smoothly. ループ (loop) and 断片 (fragments) act from the next loop, 筋書き (plot) from the next song, and 遅さ (slowness) from the next bar.

Most values also show in the picture, mostly as you raise them above the default. Each page below says how, after its table.

### FX

FX 質感 (texture) is the texture of the tape.

| Knob | Name | What it does |
| --- | --- | --- |
| K1 | ざらつき (grit) | Makes the sound coarser. It starts a little lo-fi. |
| K2 | 歪み (heat) | Saturation, as if from tape. |
| K3 | 狭さ (narrow) | Cuts the lows and highs, like a cassette. |
| K4 | ちり (dust) | Crackle and hiss. |

In the picture, ざらつき gives fewer colours and bigger pixels, 歪み stronger colour, 狭さ makes colour smear sideways, and ちり scatters white specks.

### LFO

LFO ゆれ (sway) is the sound's wavering.

| Knob | Name | What it does |
| --- | --- | --- |
| K1 | 深さ (depth) | The slow wow. |
| K2 | 細かさ (fine) | The fast flutter. |
| K3 | うねり (swell) | The chorus on the chords (the electric piano and pad). They sound doubled and waver. |
| K4 | 引っかかり (snag) | How often the tape catches (also at a loop's seam). |

At its default mark, うねり is each programme's own amount; some have chorus and some have none. Turned down, the chorus thins, and at 0 it is gone. Turned up, it gets louder and its wavering deeper, and it also comes on in programmes that had none.

In the picture, 深さ makes the rows wave, 細かさ gives a fine trembling, and うねり makes the whole picture sway slowly left and right. 引っかかり sets how far the picture tears when the tape catches.

### ENV

ENV 部屋 (room) is the room the sound is in.

| Knob | Name | What it does |
| --- | --- | --- |
| K1 | 響き (echo) | The reverb. |
| K2 | 遠さ (distance) | How far the sound is. The farther, the darker. |
| K3 | 広がり (width) | How wide the sound is. At 0 it is mono. |
| K4 | 霞 (haze) | The tape's hazy echo. |

In the picture, 響き leaves a trail to the right. Raise 遠さ for fog, lower it for a little sharper picture. Raise 広がり and red and blue part; lower it and the picture goes grey (at 0, black and white, and the sound mono). 霞 makes the dark parts float up in pale violet.

### SEQ

SEQ 流れ (flow) sets how often loops and fragments from [What the set does by itself](#6-what-the-set-does-by-itself) happen, 筋書き (how the loops are ordered), and the slowness.

| Knob | Name | What it does |
| --- | --- | --- |
| K1 | ループ (loop) | How often loops happen. Chops come more or less often along with it. |
| K2 | 筋書き (plot) | How much the loops come in an order set for each song. |
| K3 | 断片 (fragments) | How often fragments happen. |
| K4 | 遅さ (slowness) | The playing speed, within about ±20 %. |

At 筋書き's default mark, each channel and kind of programme has its own measure. Lower, fewer songs have their loops in a set order; at 0 the loops come by chance in every song. Higher, more songs do; at the top every song does.

### ARP

ARP こぼれ (spill) lets the bar's chord spill out as a broken chord.

| Knob | Name | What it does |
| --- | --- | --- |
| K1 | こぼれ (spill) | How often the chord spills. It starts at 0: never. |
| K2 | 速さ (pace) | How fast it spills, from one note a beat to very fast. |
| K3 | 高さ (height) | The register of the spilled notes. |
| K4 | 余韻 (linger) | How long the notes ring. |

The spilled notes use the programme's own instrument (electric piano, vibraphone, bells, marimba or music box, depending on the programme). They go up, down, or up and back.

The song itself isn't changed; the spilled notes are only added. It goes into a [REC](#8-catching-rec) loop too.

### EDIT

EDIT 画面 (picture) changes only the picture. The sound doesn't change.

| Knob | Name | What it does |
| --- | --- | --- |
| K1 | 明るさ (light) | The picture's brightness. |
| K2 | 色 (colour) | How strong the colour is. At 0 it is grey. |
| K3 | よれ (skew) | The top edge of the picture bends sideways, as on a worn tape. It starts at 0. |
| K4 | すじ (lines) | How deep the thin horizontal lines are. |

At the start marks the picture is as it always was.

### SEL

SEL 指あと (fingerprints) sets the marks a key leaves on the picture.

| Knob | Name | What it does |
| --- | --- | --- |
| K1 | 濃さ (ink) | How strong the marks are. Even at 0 they show faintly. It starts in the middle. |
| K2 | 速さ (pace) | How fast the moving marks move, from a quarter to four times. It starts in the middle. |
| K3 | 音にも (in the sound) | How much the marks touch the sound. At 0 the sound is not touched. It starts at about a third. |
| K4 | 余韻 (linger) | How long a mark lingers after the key is let go, from a moment to about 3 seconds. It starts a little under half a second. |

Every key you press puts one mark on the picture. There are many kinds, chosen by chance: a strip torn sideways, rows waving, red and blue apart, mosaic blocks, black and white, a coloured mist, the negative, and more. A mark is never the same kind as one of the last two, nor one already on screen.

While the key is held, the mark stays (moving ones keep moving). When you let go, it fades out over the 余韻 time. There are up to three marks at once; a fourth key takes the oldest one's place.

The key you pressed stays lit while its mark is on the picture (whatever 明かり on [GLO](#glo) is).

The sound changes too, but only a little. Each mark nudges one of the page settings slightly in a matching direction (a waving mark adds a little 深さ, a mist adds a little 遠さ), and it goes back as the mark fades.

With 音にも at 0, the sound is not touched at all. When no key is pressed, this page does nothing to the picture or the sound. 気まぐれ on [GLO](#glo) doesn't move these settings either.

### GLO

GLO is the page of settings.

![The GLO page open, with English](img/screen-glo-en.png "GLO")

| Knob | Name | Choices | Default |
| --- | --- | --- | --- |
| K1 | ひとりでに (by itself) | しない (never) / 1 to 8 | 4 |
| K2 | 気まぐれ (whim) | しない / 1 to 8 | 4 |
| K3 | 明かり (lights) | しない / 1 to 8 | 4 |
| K4 | 英語 (english) | しない (never) / する (on) | しない |

On screen, 0 shows as しない. Otherwise a row of 8 notches rising from left to right is lit up to the setting, with a small mark under the default.

Set to する, 英語 (K4) puts small English under or beside the Japanese words: the page titles, the knob names, the programme's name and a few notices. Set to しない, the screen is in Japanese only. The eye-catch, the karaoke words, commercials, the weather and the words inside the pictures always stay in Japanese.

These settings are kept when the GLO page closes, with no need for SAVE, and they stay after you switch off. Holding SAVE makes them all start at their starting values from the next power-on (see [SAVE](#10-save)).

**ひとりでに.** How often the set changes channel or programme when left alone. 1 is about once in five minutes; 8 is every ten-odd seconds.

The time to the next change counts from when the song begins. When you change the channel or the programme yourself, it counts again from when that song begins.

Touching anything delays the next change. It never changes while a page is open or while REC is catching, and in the middle of a loop or a fragment it waits for it to finish. It does change while REC keeps a stretch, and the stretch is forgotten.

**気まぐれ.** How much the set moves the pages' values (except SEL's) by itself. The higher it is, the more often it starts, the farther values move from their defaults, and the more move at once. At any level a value moves slowly, over tens of seconds, never suddenly.

It doesn't begin until 20 seconds after you last touched anything, and it stops when you open a page. It leaves alone a value you have turned far.

**明かり.** How much the keys' lights come on. The higher it is, the more often they come on, the more keys light at once, and the brighter they are; at low settings they come on only faintly.

しない turns them off (a key you press still lights: see [SEL](#sel)). Each channel lights in its own way.

- CH 02: a lit key lights again, fainter, a moment later, like an echo.
- CH 03: comes on, stays a while, goes.
- CH 06: short blinks.
- CH 09: slowly brightens and slowly fades.
- CH 12: blinks evenly for a while.
- CH 24: a key lights, stays lit a good while, then goes out, like a window.
- CH 62: rarely, faintly, for long.

Above the settings, 負荷 (load) shows how hard the set is working. You can ignore it.

---

## 8. Catching (REC)

REC catches a stretch of the music that is playing, and keeps it.

Press it, and from that moment it catches a stretch of whatever is playing: the song, a loop, or REC's own repeat. How long is left to chance: mostly short (a stutter, half a beat, a beat), now and then two beats, a bar or two, at most about 7 seconds. ● REC shows in the top left of the screen for a moment each time it catches.

As soon as the stretch ends, it is played over about six times, then the song comes back. A very short stretch stutters for a second and a half or so in all, and a long one repeats for about 20 seconds at most. Press REC again while it is played over, and a new stretch is caught from the repeat.

Press it in the middle of a bar, and the stretch starts in the middle of the bar too. At each seam, whatever was sounding when you pressed starts again. Played over right after the catch, it sounds as it did: without chops, catches or muffling.

The stretch is used after that, too. When the set loops by itself, it plays the stretch instead of its own bars. How long it goes on, and how it chops, catches or muffles, stay as that loop has them.

Pressed while the set is looping, the stretch can come out shorter than usual. During a fragment, as a record ends, or in the static after changing channel, it can't catch at once. ● REC then stays on the screen, and it catches from the next bar it can.

REC is lit while it catches a stretch and while one is kept. Hold it down to forget the stretch: REC's own repeat gives way to the song at once, and a loop of the set's ends with the pass now playing. A change of channel or programme forgets it too (one the set makes by itself as well), but the same programme's next record keeps it.

---

## 9. OCT and the eye-catch

OCT+ jumps to a random programme on another channel. OCT- jumps to another programme on this channel.

Either way, an eye-catch comes first: a short card, like the one between TV programmes, with a short jingle. Then the programme begins. There is no snow.

![One of the eye-catch cards: a cassette tape on pale rose, NULL CHANNEL below](img/screen-eyecatch.png "An eye-catch")

The previous programme's sound stops for the card. Press again during the eye-catch and it picks again and starts over.

There are 11 cards: a banded sun, turning shapes, a loading window, a cassette tape, a set showing itself in its own screen, a flower in a vase with しばらくお待ちください (please wait a moment), a moon with clouds drifting by, a turning globe of lines, a column on a chequered floor, a pool at night seen from above, and the late sun through blinds. The same card never comes twice running. There are 6 jingles.

---

## 10. SAVE

SAVE does two things, depending on how you press it.

**Tap.** As you let go, it keeps the set as it is: the channel, the programme, the pages' values, and what K1 to K4 moved with no page open. It replaces what was kept before.

保存しました (saved) shows under the programme's number, and SAVE lights for a moment. Next time you switch on, it starts there.

![The screen after saving: 保存しました under the programme's number](img/screen-saved.png "保存しました")

**Hold for 0.7 seconds.** What was kept is cleared at that moment (保存を消しました (save cleared) shows, and SAVE lights for a moment). The next power-on starts at CH 03, programme 1.

GLO's settings too start at their starting values from the next power-on. Until then they stay as they are.

The settings on GLO are kept without SAVE (see [GLO](#glo)).

---

## 11. The screen on a computer

You can show the FM-1's screen and panel in a browser on a computer. Connect the FM-1 by USB and, in NULL CHANNEL's folder, run `./mirror.sh`. It opens in Chrome or Edge.

You can also run it in the browser, without an FM-1: open https://hacha.github.io/nullchannel/emu/, with sound. From the source, run `./build.sh --web`, then `./serve.sh`, and open http://localhost:8000/.

---

## 12. Licence

NULL CHANNEL is GPL-3.0-only as a whole.

The plate reverb (`app/dsp/plate.c`) and `build.sh` come from AMB-1 by Charles Vestal, under MPL-2.0. `base/` is fm1-base by Charles Vestal, built on felucca-bsp from Felucca by Leo Kuroshita, under MPL-2.0.

The fonts are Barlow Semi Condensed and Terminus (OFL 1.1). The Japanese lines are drawn from Noto Sans JP (OFL 1.1) into bitmaps. JieLi SDK files are read at build time (Apache-2.0) and none are kept in the source.

M-VAVE and FM-1 are trademarks of their owners. NULL CHANNEL is independent firmware. It never enables Bluetooth or Wi-Fi. See LICENSING.md.
