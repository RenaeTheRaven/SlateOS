# AURA v0.3

Slate OS's assistant. Open it with the AURA tile, the AURA button on Start,
Home held, or Settings → AURA.

## The screen (`ui/src/ui/aura_ui.c`)

- **The look:** pure black. In the middle is the orb: three layers and a
  highlight, animated at 30 fps only while the screen is up.

  | State | The orb |
  | --- | --- |
  | Idle | breathes slowly; violet to teal |
  | Listening | cyan, and swells with the microphone's level |
  | Thinking | an arc turns around it |
  | Speaking | pulses |

- **Below the orb:** what was heard, AURA's answer, five suggestions, and a
  text field with Send and the microphone button.
- **Typing always works.** It is the fallback when there is no microphone,
  or when speech isn't understood.

## The voice

The five recorded lines come from `assets/aura/*.mp3` at the repository's
top. They are supplied artwork and not in git. The build converts them to
WAV (22050 Hz mono, 670 KB in all), and the image installs them to
`/usr/share/slate/aura/voice/`.

| Line | When |
| --- | --- |
| Welcome | the first time AURA opens (`/etc/cascadia-ui/aura.welcomed` after) |
| Listen | each activation, before the microphone opens |
| Thinking | a request still going after 2 s |
| offline | a request that needs the internet, without it |
| admin_required | a request that needs the administrator |

- **Playback:** `aplay`, as the user `slate`, in the background. The UI
  never waits on it.
- **AURA never hears itself:**
  - the microphone opens only when its line has finished;
  - nothing plays while it listens: a line asked for meanwhile stops the
    listener first;
  - typing also stops it.

## Listening

### What went wrong in the playtest

"What's the weather like today?" came out as "What's ten minus eleven?". The
offline recogniser matched everything against a grammar of AURA's commands,
and a grammar fits any sound to *some* command. That is a guess, not a
recognition.

### Now: the microphone (`ui/tools/aura-listen.c`)

- **Measured on the iPad:**
  - the CS42L63 at 48 kHz, with +24 dB at the codec;
  - its two channels are the same microphone;
  - no DC offset;
  - room noise at −49 dBFS RMS.
- **Processing:** one channel, a high-pass at about 90 Hz, a 31-tap
  windowed-sinc low-pass at 7 kHz, decimated to 16 kHz.
- **End of speech:** the voice detector (WebRTC, through PocketSphinx) runs
  on a 4× copy, and ends a request after **about a second of quiet**. A pause
  mid-sentence doesn't cut it off. 15 s at most; it gives up after 6 s with
  no voice.
- **The recording:** cut from the unamplified samples by the detector's
  start and end times (plus 0.2 s before, 0.3 s after), normalised to
  −3 dBFS. Its peak and clipped samples are logged. On the iPad, natural
  speech peaked around −11 dBFS with nothing clipped.

### Recognition

- **Online, first: Whisper Large V3 on Groq** (`aura-cloud hear`), in
  English, with a prompt for Australian English and place names
  (the published source lists the state capitals; put your own area's there).
  Each request takes 0.4–0.5 s.
- **What is rejected rather than guessed:**
  - fewer than two letters;
  - Whisper's usual fillers ("thank you", "thanks for watching", ...);
  - an average log-probability under −1.0, or a no-speech probability over
    0.6 with a log-probability under −0.5;
  - silence never reaches Whisper: the voice detector finds no voice.
- **Offline, the fallback:** PocketSphinx with the command grammar. Its
  guess is shown ("Did you say ...?") and done only on **Yes, do it**.
  Its lattice confidence was dropped: on some requests it ran for minutes
  on the iPad. The listener now also stops itself at 30 s, and the UI stops
  it at 32 s.
- **The transcript** is shown above the answer.
- **She never hears herself:**
  - nothing listens while AURA speaks;
  - the microphone opens 300 ms after her Listen line has finished;
  - a tap while she speaks stops her first;
  - she doesn't listen again after answering.

### Checked on the iPad

Natural speech (an ElevenLabs voice) was played by the iPad's own speaker
into its microphone:

| Said | Whisper heard | What happened |
| --- | --- | --- |
| "What's the weather like today?" | exactly | the forecast for the saved place, spoken |
| "Is it going to rain in (a nearby town) tomorrow?" | exactly | that town's forecast |
| "Hey, can you turn the screen up a bit?" | exactly | brightness up |
| pink noise | "The", log-prob −2.07 | rejected |
| silence | nothing sent | "I didn't hear anything" |
| offline: "set a timer for ten minutes" | (offline) "set timer for ten minute" | offered for confirmation |

## Understanding (`ui/src/ui/aura_engine.c`)

- **Local:** short, plain commands, seven words or fewer with a command
  word in them, run at once and offline (below).
- **GPT-OSS with AURA's functions:** everything else, every weather
  question, and anything the local engine can't do, when online.
- **The functions** (`ui/target/aura-tools.json`, installed as
  `/usr/share/slate/aura/tools.json`):
  - `open_app`, `set_brightness`, `set_volume`;
  - `get_status` (battery, time, date);
  - `calculate`;
  - `set_timer`, `cancel_timers`, `set_alarm`, `cancel_alarms`;
  - `get_weather`;
  - `open_terminal`, which always means the administrator's prompt.
- **How a function call is handled:**
  - its name is checked against that list;
  - every argument is checked by type and range;
  - Slate OS's own code runs it.
- **No arbitrary shell execution:** no function runs a program, and
  "sudo", "shell", "rm", "run a command" and Terminal are refused or sent to
  the administrator before GPT-OSS is involved at all.
- **Weather answers come only from data:**
  - for a weather question, the saved place's forecast is fetched first and
    handed to GPT-OSS;
  - a place GPT-OSS adds that the user never said is ignored;
  - when a place is named ("in Hobart"), GPT-OSS looks that one up;
  - each day is labelled in the data (Today, Tomorrow, Saturday), because
    the model got weekdays wrong from dates;
  - the answers were checked against Open-Meteo directly: Saturday 2%,
    Friday 0%.
- **Up to 4 rounds of function calls per request.** The last three
  exchanges are kept, for follow-ups.

## The local command engine

Everything runs locally and offline, through Slate OS's own functions:

| Ask | It does |
| --- | --- |
| open / launch / start *app* | any app by name ("the store", "wi-fi", "pictures" ...) |
| brightness up / down / *N* percent | the backlight |
| volume up / down / *N* / mute / unmute | the mixer |
| battery | level, and whether it is charging |
| what time is it / what day is it | if the clock is set |
| what is 12 times 7, (3 + 4) * 2, 15 percent of 80 | sums, in words or digits; "I can't divide by zero" |
| set a timer for 5 minutes / cancel the timers / what timers | up to 8 timers; a notification, a toast and the chime when one is done |
| set an alarm for 7:30 am / cancel the alarms | needs the clock set; kept in `/etc/cascadia-ui/alarms.conf` |
| weather | online only (a real connection test); without GPT-OSS, the saved place's forecast is fetched and said plainly; offline plays the line |
| terminal, the password, security, developer | **admin_required**, then the same administrator prompt as everywhere |
| run a command, sudo, shell ... | refused: AURA runs no commands |
| anything else | the language model if one is set up, else "I can't do that yet" |

Checked on the iPad, typed through the control FIFO (`aura TEXT`), and every
answer was right:
- battery, sums (including words and percent), divide by zero;
- brightness to 60% and down, volume up and to 40%;
- time and date;
- a 5-second timer that rang;
- an alarm set, listed and cancelled;
- Settings, Doom and the Store opened;
- Terminal and the password: the voice, then the prompt;
- `rm -rf` and `sudo` refused;
- hello, help;
- the weather offline (default routes taken down for the test): the voice.

## The cloud: GPT-OSS and AURA's own voice (`ui/apps/aura/aura-cloud.c`)

When the local engine has no answer, AURA asks **GPT-OSS**
(`openai/gpt-oss-20b` on Groq). Every answer is spoken in **AURA's
ElevenLabs voice**, local ones included.

- **`aura-cloud`** is a small HTTPS client (17 KB) built against the
  iPad's own musl and OpenSSL 3 (`ui/apps/aura/build.sh`):
  - the certificate chain is checked against `/etc/ssl/certs`, and the
    host name too;
  - `ask` sends the last three exchanges, so follow-up questions work;
  - `say` asks ElevenLabs (`eleven_flash_v2_5`) for **22050 Hz PCM**,
    streamed straight into `aplay` as it arrives, so there is no MP3 to
    decode;
  - `play` gives AURA's recorded lines and cached answers the same voice
    volume.
- **Pacing:** the system prompt asks for one or two short spoken sentences.
  Voice settings are stability 0.45, similarity 0.8, style 0.15, speaker
  boost, normal speed. Markdown and typographic punctuation (curly quotes,
  non-breaking hyphens) are turned into plain text.
- **Nothing blocks the UI.** Requests run as background processes. A new
  request, or a tap on the orb, stops her speaking.
- **The cache:**
  - `/var/cache/aura`, owned by the user `aura`;
  - each answer is fetched once for its text, voice and model, and the
    SHA-256 of those three names the file;
  - it holds up to 16 MB, least recently used going first;
  - Settings → AURA → Clear the voice cache empties it.
- **Text-only fallback:**
  - ElevenLabs refusing (no credits, a bad key: exit 4) turns the voice off
    for 30 minutes;
  - unreachable or not set up turns it off for 1 minute;
  - the answer stays on screen, with a note saying why.
- **Settings → AURA → Voice:** Spoken answers on or off, and Voice volume
  (her answers and the recorded lines). Neither needs the administrator.
- **She never hears herself:** nothing listens while she speaks. The
  microphone opens only after the Listen line, and a tap while she speaks
  stops her first.

### The keys

| Where | |
| --- | --- |
| On the build machine | `~/.config/slate/aura.env`: `GROQ_API_KEY`, `ELEVENLABS_API_KEY`, `ELEVENLABS_VOICE_ID` |
| To the running iPad | `ui/scripts/aura-keys.sh push`, over ssh's stdin, into `/etc/slate/aura/secrets` |
| Who can read them there | the user `aura` (uid 980) runs `aura-cloud` and alone can read them (root:aura 0640); apps run as `slate` and get "Permission denied" |
| Used how | read from the file into the TLS request's header; never on a command line, in the environment, in a log or in an error |
| Kept out of | git, `slate-state` (and so `bake`), and every image: `./cascadia` refuses to build a layer that holds them. After a boot, push them again |

**Checked on the iPad:** the key values were searched for, as patterns
passed on stdin, in the iPad's logs, temporary files, `dmesg`, every
process's command line and environment and its binaries, the build
outputs, the boot image and the whole git history. They were found nowhere.

### Checked on the iPad

| Step | Result |
| --- | --- |
| GPT-OSS | answered in 0.32 s ("the tallest mountain in Australia") |
| Spoken reply | a 6.8 s answer streamed and played in 7.4 s in all: about 0.6 s to the first sound |
| Played again | from the cache, no request |
| Through the AURA screen | a question, then "who wrote it?" answered from the conversation; local answers (the battery) spoken |
| Mic tapped while she spoke | she stopped, then Listen, then the microphone; never both |
| An invalid ElevenLabs key | the text answer with the note "Voice off for now"; the real keys pushed back after |
| Text | no unshowable characters |

### Ollama

An Ollama provider is also there for a local model: `llm=ollama`,
`ollama_url=`, `ollama_model=` in `/etc/slate/aura.conf` (root's). It isn't
tested.

## Weather (`ui/src/ui/weather.c`, `weather_ui.c`)

- **The forecast:** Open-Meteo, fetched as `slate`, every 30 minutes and
  whenever an answer needs it:
  - now: temperature, feels like, humidity, wind, rain;
  - the next 24 hours: temperature, rain chance;
  - 7 days: high, low, rain chance, rain in mm.
- **Search** (Weather → Change place):
  - towns and suburbs from Open-Meteo, each shown with its area, state,
    country and coordinates;
  - Australian places first, bigger first: of two places with one name, the
    more populous is listed first;
  - a **postcode** through OpenStreetMap's Nominatim, because Open-Meteo has
    no Australian postcodes;
  - **coordinates** typed in, as a fallback.
- **The saved place:** `/etc/cascadia-ui/weather.conf`, which is in
  slate-state.
- **Checked on the iPad:** a suburb name found in two states (both listed), a
  town, a postcode, and the
  screen with now, 24 hours and 7 days.

## Memory

| Part | Memory |
| --- | --- |
| The UI with AURA | 5 MB resident, unchanged |
| The listener | 7 MB, only while listening |
| `aura-cloud` | only while asking or speaking |
| The voice cache | up to 16 MB in RAM |
| Model and voice in the RAM image | 10.1 MB |

Nothing is written to the flash.
