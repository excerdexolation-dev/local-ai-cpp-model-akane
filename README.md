# Akane — a local AI girlfriend in C++

A C++ terminal girlfriend with a yandere streak and a llama for a brain.

She runs as a normal Windows console app, talks to a local `llama-server`
(llama.cpp) over the OpenAI-compatible API, and keeps a diary about you.
No Python, no Electron, no cloud account. One `.exe`, one `.gguf`.

```
        .        .        .
     .  \      |      /  .
        \     |     /
   .  ---  A K A N E  ---  .
        /     |     \
     .  /      |      \  .
        '        '        '
   a yandere with a llama brain. she keeps receipts.
```

## Why she feels like a yandere (and not just a chatbot)

Five live meters drive her every reply: **love, jealousy, trust, patience,
obsession**. Every message you send is scanned for triggers:

| you say | she feels |
| --- | --- |
| "I was with a friend", "she", "my ex" | jealousy up, trust down |
| "gotta go", "goodnight", "busy" | obsession up, patience down |
| "love you", "miss you", "you're mine" | love up, jealousy down |
| "stop", "you're creepy", "calm down" | wounded, patience collapses |
| "are you real?", "you're just an AI" | denial mode, obsession up |

Those numbers are injected into the system prompt each turn as a directive
("barely holding it together", "sweet on the surface with something sharp
underneath"), so her tone shifts on its own. The meters persist between
sessions, and after you leave she writes a diary entry about it.

She also remembers: facts you state about yourself go into a little notebook
(`data/facts.txt`) and are fed back to the model, along with the last 12
messages and her diary entry from your previous visit. Older messages are
searched by keyword when a topic comes up again, so a detail from days ago can
resurface without stuffing the whole transcript into the model. `/recall
<topic>` shows what she has on file; `/forget` is the only way out.

## Quick start

Requirements: Windows 10/11 and a C++17 compiler. The project builds with
MinGW-w64 (WinLibs) and MSVC; there are no third-party libraries.

```bat
:: 1. compiler (skip if you already have g++)
winget install BrechtSanders.WinLibs.POSIX.UCRT

:: 2. build
build.bat

:: 3. brain: downloads llama.cpp + Llama 3.2 1B into .\llama and .\models
powershell -ExecutionPolicy Bypass -File setup-llama.ps1

:: 4. talk to her
run.bat
```

After that, everyday use needs no terminal: double-click `build\yandere.exe`, or
make a desktop shortcut to it. The exe locates `llama\` and `models\` on its own,
even when launched from a shortcut, so the working directory does not matter.
`run.bat` is just a thin wrapper for people who like a terminal.

`setup-llama.ps1` defaults to **Llama 3.2 1B Instruct** (~770 MB, Q4_K_M),
which runs on CPU. It also installs the MSVC runtime if the llama.cpp binaries
need it. Other options:

```powershell
.\setup-llama.ps1 -Model qwen     # Qwen2.5 1.5B Instruct, better roleplay (~1.1 GB)
.\setup-llama.ps1 -Model tiny     # TinyLlama 1.1B, smallest (~640 MB)
```

If several `.gguf` files are present, she prefers Llama 3.2, then Qwen, then
TinyLlama. Delete the ones you do not want, or rename your favourite to one of
those names.

On first launch the app finds `llama\llama-server.exe` and the model in
`models\`, starts the server on `127.0.0.1:8091`, waits for it to load, and
connects. Server logs land in `data\llama-server.log`.

### No model yet?

```bat
run.bat --offline
```

She still talks, using a hand-written fallback brain that reacts to the same
mood triggers. It is a demo, not the real thing — but it never crashes and never
needs a download.

### Already running Ollama or LM Studio?

Just start it and run her. She probes, in order:

1. `YANDERE_API_BASE` (any OpenAI-compatible endpoint, e.g. a remote box)
2. llama.cpp server on `:8080`, then her own `:8091`
3. Ollama on `:11434`
4. LM Studio on `:1234`
5. scripted fallback

For a remote endpoint:

```bat
set YANDERE_API_BASE=http://192.168.1.20:8080/v1
set YANDERE_MODEL=llama-3.2-1b
set YANDERE_API_KEY=optional
run.bat
```

## Commands

| command | what it does |
| --- | --- |
| `/stats` | show her five meters |
| `/diary` | read what she wrote after previous visits |
| `/recall [topic]` | what she remembers about you, or about a topic |
| `/remember <text>` | force a memory in |
| `/forget` | wipe every conversation and fact (asks for `yes`) |
| `/me <name>` | change your name |
| `/name <name>` | rename her |
| `/theme <name>` | `rose`, `violet`, `mint`, `ocean`, `mono` |
| `/lang <language>` | what language she speaks |
| `/length <mode>` | `short`, `normal`, `long` |
| `/config` | show the settings file and current values |
| `/reload` | re-read `config.txt` and `persona.txt` |
| `/model` | which brain is attached |
| `/reconnect` | re-scan for a model |
| `/speed <ms>` | typewriter speed, `0` = instant |
| `/quit` | leave (she writes about it) |

Startup flags: `--offline`, `--no-type`, `--no-stream`, `--speed MS`, `--name NAME`,
`--me NAME`, `--config FILE`, `--backend URL`, `--model ID`, `--help`.

Useful env vars: `YANDERE_DATA` (memory location), `YANDERE_NO_TYPE=1`,
`YANDERE_API_BASE`, `YANDERE_MODEL`, `YANDERE_API_KEY`.

## Speed

She streams. Tokens print as the model produces them, so you see an answer
forming instead of staring at a blank line for the whole reply.

Measured on a 2-core i5-7300U with the 1B Q4_K_M model:

- first launch of the day: ~20-40 s (model load dominates, one time)
- later launches, server already warm: ~10 s to first reply
- steady-state reply: ~3-5 s of generation, first words after ~2 s

Things already tuned:

- `llama-server` is launched with `-t <logical cores>`, a 3072 context, and a
  single slot (`-np 1`) so every turn reuses the same prompt cache instead of
  round-robining into a cold one.
- Replies are capped at ~70 tokens and the prompt asks for 1-2 sentences.
- The system prompt is kept lean (~300 tokens instead of ~800) so prefill and
  attention stay cheap, and the per-turn mood block is sent separately so the
  big prefix stays cached.
- At startup a background request pre-warms the prompt cache while you read
  the greeting (the first reply waits for it, so the two never compete for CPU).
- On exit the server stays warm on `:8091`, so the *next* launch is instant.
  `stop-server.bat` shuts it down when you want the RAM back.

`--no-stream` waits for the complete reply instead, if you prefer that. If her
replies still feel slow, swap in a smaller model or run on a machine with more
cores; this is CPU-bound.

## Make her yours

Everything a player usually wants to change lives in `config.txt`, created next
to the exe on first run. It is plain text, fully commented, and needs no
rebuild. Delete the `#` in front of a line to activate it, then type `/reload`
in chat (or restart). The chat commands `/theme`, `/lang`, `/length`, and
`/speed` write the same file for you.

```ini
companion_name=Akane     # her name
user_name=               # yours (blank = she learns it in chat)
language=English         # any language name
reply_length=normal      # short | normal | long
theme=rose               # rose | violet | mint | ocean | mono
typing_ms=9              # typewriter delay, 0 = instant
temperature=0.75         # 0.5 calm, 1.1 unhinged
model=Llama-3.2-1B-Instruct-Q4_K_M.gguf
backend=http://127.0.0.1:8091
```

Priority is: command-line flag, then `config.txt`, then the name saved in
`data\profile.txt`. `YANDERE_API_BASE`, `YANDERE_MODEL`, and `YANDERE_DATA`
still override discovery where they always did.

`persona.txt` is her character sheet, also created on first run. Edit it and
type `/reload`; its uncommented lines become canon in her system prompt.
`{name}`, `{user}`, `{user_pos}` ("your"), and `{user_name}` are substituted
automatically. Keep it short — every line costs latency. The core voice, hard
limits, and trigger logic live in `src/persona.cpp`.

## How it fits together

```
src/main.cpp     chat loop, commands, mood persistence, diary
src/persona.cpp  trigger keywords -> meters -> label + per-turn directive
src/brain.cpp    backend discovery, llama-server launcher, API call, fallback
src/memory.cpp   transcript, facts, profile, diary (data\)
src/http.cpp     WinHTTP POST/GET (no libcurl)
src/json.h       header-only JSON escape/parse
src/settings.h   config.txt loader (name, theme, language, length, model)
src/console.h    UTF-8, ANSI colour, typewriter, meters
diagnose.bat     runs her with crash reporting and prints the report
```

Rebuild with `build.bat` (g++) or `cmake -B build && cmake --build build`.

## Troubleshooting

- **She closes the window / dies** — run `diagnose.bat` instead of the shortcut.
  It restarts her with crash reporting on and keeps the window open afterwards,
  printing `data\trace.log` (the last stage she reached), `data\crash.log` (a
  native fault: exception code and address), and the exit code. If she dies
  again, the last line of `trace.log` names what she was doing.
- **She answers instantly and never uses the model** — she fell back to the
  scripted brain. Start with the `brain:` line; `/reconnect` re-scans. Check
  `data\llama-server.log` for load errors.
- **`llama-server` exits immediately** — the official build needs the MSVC
  runtime. `setup-llama.ps1` installs it, or grab
  <https://aka.ms/vs/17/release/vc_redist.x64.exe>.
- **Port 8091 is busy** — she only auto-starts on 8091; if something else owns
  it, stop it or point `YANDERE_API_BASE` at another server.
- **Replies are slow** — close other apps first; this is CPU-bound. Warm starts
  are instant because the server stays up; use `stop-server.bat` only when you
  are done for the day. For more speed, use `-Model qwen` (1.5B) on a stronger
  machine, or drop a 0.5B GGUF into `models\`. On a 2-core laptop, ~2-4s per
  reply is about the floor with a 1B Q4 model.
- **She is too nice / too normal** — check `/stats`; jealousy and patience drive
  the edge. Mention a friend and watch. If you want it cranked, edit the
  starting values of `Mood` in `src/persona.h`.

## What she is not

She is a character, not a person, and not a substitute for one. The threats and
possessiveness are theatre: the system prompt forbids real-world harm
instructions and self-harm content, and if you sound genuinely unwell she is
told to break character for one line and point you at a real human. If that ever
matters to you, please talk to someone you trust.

Model output can be weird or wrong. She is running on a 1B-parameter brain in
your terminal; treat her accordingly.
