# TriOS Voice AI Assistant ("Alex") — Implementation Blueprint (`ai_assistant.md`)

> **Concept Owners:** Hamza Ali & Akif Naveed  
> **Target System:** TriOS Virtual Desktop OS (`qemu-system-i386`, `1024×768×32`, Intel `e1000` SLIRP networking)  
> **AI Stack:** **Google Gemini API (Primary)** + **Groq API (Automatic Fallback)** + Voice STT/TTS + Native TriOS Intent Dispatcher

---

## 0. Implementation Status (as built)

| Piece | State | File |
|---|---|---|
| Host bridge (HTTP on 127.0.0.1:8765, Groq `qwen3.8-27b` → Gemini `3.5-flash-lite` → local rules, 60 s cool-down per provider) | TESTED | `tools/alex_bridge.py`, `tools/test_alex_bridge.py` |
| Voice in: push-to-talk (Enter on empty line or Listen button) and `--wake` "Hey Alex" | IMPLEMENTED | bridge (`sounddevice` + Groq Whisper, Gemini audio fallback) |
| Voice out: Windows System.Speech / macOS `say` / Linux `espeak` | IMPLEMENTED | bridge `speak()` |
| Guest client: polling, plan execution, acks, approval bar, audit, lock refusal | TESTED | `kernel/gui/assistant.cpp`, `test_alex_assistant_executes_and_respects_lock` |
| UI: taskbar pill + status strip, Alex window, provider badge | VERIFIED | `desktop.cpp`, `assistant.cpp` |
| Window control: close / minimize / maximize / restore / front / snap any app, switch desktops (`window`, `desk`) | TESTED | `desktop_window_op`, QEMU plans ID 4-5 |
| App tabs: "open the network tab" in Settings, Security Center, Diagnostics, Task Manager (`app_tab`) | TESTED | `ui_tab_lookup`, QEMU plans ID 6-7, `test_desktop_taskmgr_sync_tab` |
| Live queries: cpu, mem, disk, net, tasks, uptime, time, windows, security (`query`) answered in a spoken sentence | TESTED | `diag_query`, `answer_from_data`, QEMU plans ID 8-9 |
| Screen context on every poll (focused app/tab, windows, desktop, cpu, mem, locked) and a six-turn memory | TESTED | `screen_context`, `Bridge.history` |
| Speed: exact commands answered instantly without the LLM, kept-alive HTTPS (2-6 s → 0.3-0.5 s per call), 100 ms polling while busy, early speech | TESTED | `fast_route`, `Pool`, `POLL_BUSY` |
| Screen vision: "what's on my screen" takes a QMP screendump (127.0.0.1:4444) and asks Gemini; refused before sign-in or while locked (the login screen shows demo passwords) | TESTED | bridge `look`, `screen_png`, `describe_screen` |
| Reminders: "remind me in 10 minutes to stretch" (1-1440 min, 80 chars), shown as a toast via the guest `notify` op; timers live in the bridge only | TESTED | bridge `remind`, guest `notify`, QEMU plan ID 10 |
| Dictation: "type hello world" appends printable text (200 chars) to the Text Editor | TESTED | guest `type_text`, `editor_append`, QEMU plan ID 11 |
| Clipboard: "copy the calculator result" copies from calc, editor, browser, terminal or This PC; the reply never echoes the text and Alex never reads the clipboard | TESTED | guest `copy_from`, QEMU plan ID 12 |
| Security alerts: failed sign-ins, changed protected files and a failed boot check ride on the next poll (`;alert=`) and are spoken once | TESTED | `security_now`, `security_alert_text`, QEMU wrong-password check |
| Terminal: `alex <request>` in the desktop Terminal goes through the same typed-prompt path | TESTED | `alex_submit`, `cmd_alex` |

Wire protocol (guest ⇄ bridge): `GET /next?user=&ctx=focus=settings/Network;wins=settings*,calc-;desk=1;cpu=12;mem=30` → `STATE=`, `KEYS=`, `ID=`, `PROVIDER=`, `HEARD=`, `ACT=op:arg` (repeatable), `SAY=` (with `{user}`/`{result}`); guest replies `GET /ack?id=&ok=0|1&res=`. Typed prompts: `GET /prompt?user=&text=`; mic: `GET /listen`. Keys setup: [ALEX_KEYS_SETUP.txt](ALEX_KEYS_SETUP.txt). Security: [SECURITY.md](SECURITY.md).

The sections below are the original blueprint, kept for the viva.

## 1. Goal & Example User Experience

**"Alex"** is a hands-free voice-and-text OS agent deeply wired into TriOS's native desktop apps and shell. Instead of acting as a detached chatbot, Alex **controls the live operating system** visually and reads real OS computation results back to the active user.

### Signature End-to-End Scenario ("Hey Alex, open Calculator and compute 2 + 2")
1. **User (Akif) speaks into microphone:**  
   > *"Hey Alex, go on to calculator, open calculator. Sum of 2 plus 2."*
2. **Wake-word & STT** captures the utterance cleanly as text + speaker name (`Akif`, from active TriOS profile or session greeting config).
3. **LLM Intent Router (Gemini Primary -> Groq Fallback)** parses natural speech into a strict ordered OS action plan:
   ```json
   {
     "actions": [
       { "op": "open_app", "app": "calc" },
       { "op": "calc_press_seq", "keys": "C2+2=" }
     ],
     "reply_template": "{user}, 2 + 2 is equal to {result}."
   }
   ```
4. **TriOS Desktop Kernel** opens the **Calculator** window (`desktop_open_app(AppId::Calc)`), visibly presses `'C'`, `'2'`, `'+'`, `'2'`, `'='` using `asmlib` checked arithmetic (`asm_add(2, 2, &res)`), reads the live display buffer (`"4"`), and returns `result = "4"`.
5. **Voice Synthesizer (TTS) speaks aloud:**  
   > *"Akif, 2 + 2 is equal to 4."*

Other natural commands follow the exact same deterministic pipeline:
- *"Hey Alex, open Terminal and check memory / network status"* → opens `Terminal`, executes `mem` / `net`, summarizes actual MB free & `10.0.2.15` IP.
- *"Alex, switch to Ubuntu dark mode"* → opens `Settings`, calls `gfx_set_dark(true); gfx_set_wallpaper(3);`.
- *"Alex, take a screenshot"* → triggers `desktop_take_screenshot()`, opens `Image Viewer`, confirms file `shots/shot_1.bmp`.
- *"Alex, lock my screen"* → locks session via `auth_lock()`.

---

## 2. Why a Split Virtual Bridge Architecture Fits TriOS Best

Before writing code, respect three real technical constraints observed in the TriOS kernel ([architecture.md](architecture.md)):
1. **No TLS 1.2/1.3 in `kernel/net/net.cpp`:** Gemini (`generativelanguage.googleapis.com`) and Groq (`api.groq.com`) require HTTPS + JSON + bearer/header keys (`Content-Length` often > 2 KB). Currently TriOS supports **plaintext HTTP/1.x** over QEMU's `e1000` SLIRP gateway (`10.0.2.2`).
2. **No Physical Microphone / PCM Audio Driver:** `kernel/drivers/audio.cpp` drives the PC Speaker (`0x61`) for square-wave beeps only; TriOS has no host microphone capture or neural TTS hardware.
3. **448 KB Kernel Cap & Key Security:** Embedding third-party HTTPS/JSON/audio blobs into `kernel.bin` would threaten the `458,752`-byte bootloader limit, and **API keys (`GEMINI_API_KEY`, `GROQ_API_KEY`) must NEVER be compiled into `trios.img` or committed to Git**.

### Clean Solution: Dual-Side Cooperative Design (Zero Hacks, 100% Virtual)
```text
+-------------------------------------------------------------------------+
| HOST MACHINE (Windows / Linux running QEMU)                             |
|                                                                         |
|  [Microphone] --> (1) Wake Word + STT (Vosk / Groq Whisper / Speech)    |
|                          |                                              |
|                          v                                              |
|                   (2) LLM Failover Router (tools/alex_bridge.py)        |
|                       - Primary:  Google Gemini (GEMINI_API_KEY)        |
|                       - Fallback: Groq Llama    (GROQ_API_KEY)          |
|                       - Enforces JSON Action Schema + Auth Guardrails   |
|                          |                                              |
|    HTTP on 127.0.0.1:8765  <===>  QEMU SLIRP Gateway 10.0.2.2:8765      |
|                          ^                                              |
|  [Host Speakers] <-- (3) TTS Engine (SAPI / pyttsx3) speaks OS result   |
+-------------------------------------------------------------------------+
                                   ||  (Real e1000 Ethernet / IPv4 / TCP)
                                   vv
+-------------------------------------------------------------------------+
| TRIOS GUEST OS (qemu-system-i386)                                       |
|                                                                         |
|  net_http_get("http://10.0.2.2:8765/...")  (kernel/net/net.cpp)         |
|       |                                                                 |
|       v                                                                 |
|  Assistant Agent Window & Dispatcher (kernel/gui/assistant.cpp)         |
|    - Shows Alex status (Idle / Listening / Thinking / Gemini / Groq)    |
|    - Parses compact action protocol -> executes inside real TriOS UI:   |
|        AppId::Calc | Terminal | MyPC | Browser | Settings | Screenshot  |
|    - Reads real state back -> sends ACK result to 10.0.2.2:8765/ack     |
+-------------------------------------------------------------------------+
```

*(**Future Pure In-Guest Path:** If a later semester/capstone extension moves TriOS above `448 KB` and integrates `mbedTLS` + `Intel HDA`/`ES1370` PCM drivers, the same Intent Dispatcher in Step 4 stays identical — only the HTTP endpoint switches from `10.0.2.2:8765` to direct TLS connections.)*

---

## 3. Step-by-Step Broken-Down Implementation Plan

---

### STEP 0 — Environment, Secrets Hygiene & Prerequisites
**Goal:** Keep `GEMINI_API_KEY` and `GROQ_API_KEY` completely outside `trios.img` and Git history.
1. Add `.env` and `tools/__pycache__/` to `.gitignore`.
2. Require keys exclusively from host environment variables or an untracked `.env` file loaded by `tools/alex_bridge.py`:
   - `GEMINI_API_KEY` (Google AI Studio key — primary provider)
   - `GROQ_API_KEY` (Groq Console key — fallback provider)
   - Optional `ALEX_USER_NAME` (defaults to TriOS logged-in `auth_username()`, e.g., `"Akif"`, `"Hamza"`, `"admin"`).
3. **Never** pass API keys over unencrypted QEMU HTTP or write them into `TRFS v2` files. Keys live only inside the host Python bridge process.

---

### STEP 1 — Compact Wire Protocol Between Host Bridge & TriOS Guest
Because TriOS is a freestanding C++17 kernel without `nlohmann/json`, keep the guest-facing wire format ultra-lean (**line-delimited `KEY=VALUE` over HTTP** — parseable in < 30 lines of C++ with zero heap fragmentation!).

1. **Guest Polls Host for Pending Work (`GET http://10.0.2.2:8765/next?user=Akif`):**
   - When idle: host replies `200 OK` with `NONE`.
   - When voice/text prompt completes LLM routing: host replies `200 OK` with compact command lines:
     ```text
     ID=42
     PROVIDER=gemini
     SPEAKER=Akif
     ACT=open_app:calc
     ACT=calc_seq:C2+2=
     SAY={user}, 2 + 2 is equal to {result}.
     ```
2. **Guest Executes Actions & Sends Result Back (`GET http://10.0.2.2:8765/ack?id=42&ok=1&res=4`):**
   - URL-encoded minimal query parameters (`?id=...&ok=1&res=...`) work out of the box with TriOS's existing TCP HTTP client (`net.cpp`) with only a tiny URL-encoder helper, avoiding large chunked HTTP POST parsers!
   - Alternatively, `POST /submit?user=Akif&q=...` lets users type a prompt directly inside the TriOS **Alex** window when testing without a microphone!

---

### STEP 2 — LLM Provider Router (Gemini Primary + Groq Automatic Fallback)
Implement cleanly inside `tools/alex_bridge.py` (`Router` class):

1. **System Prompt & Strict Tool Allowlist:**
   Instruct the model to return **ONLY** a compact JSON object matching:
   - Allowed `op` values:
     - `open_app` (`app`: `mypc | terminal | browser | settings | taskmgr | security | appmgr | editor | calc | recovery | viewer`)
     - `calc_seq` (`keys`: chars from `0123456789+-*/=C`)
     - `terminal_run` (`cmd`: shell command string, max 120 chars)
     - `mypc_open` (`dir`: relative folder path, max 47 chars)
     - `browser_open` (`url`: `http://...` or search query)
     - `settings_display` (`dark`: `0|1`, `wallpaper`: `0..3`, `accent`: `blue|orange|green|violet`)
     - `screenshot` (captures screen to `shots/shot_N.bmp`)
     - `sys_status` (queries RAM/Disk/IP/RTC time)
     - `lock_screen`
     - `speak` (`reply_template`: concise 1–2 sentence spoken answer)
2. **Primary / Fallback Routing Logic (`route_prompt(user_text, username)`):**
   - **Attempt 1 — Primary (Google Gemini):**
     - `POST https://generativelanguage.googleapis.com/v1beta/models/gemini-3.5-flash-lite:generateContent` (key in the `x-goog-api-key` header)``
     - `responseMimeType: "application/json"`, strict timeout `<= 4.0s`.
   - **Failure Triggers Switching to Fallback:**
     - HTTP `429` (rate limit / quota exhausted), `500/502/503/504`, network timeout/connection error, missing `GEMINI_API_KEY`, or invalid/non-conformant JSON output.
   - **Attempt 2 — Fallback (Groq):**
     - `POST https://api.groq.com/openai/v1/chat/completions` (`Authorization: Bearer $GROQ_API_KEY`)
     - Model: `llama-3.3-70b-versatile`, `response_format: {"type": "json_object"}`, timeout `<= 4.0s`.
   - **Offline Local Fallback (Zero Keys / No Internet Safety Net):**
     - Deterministic regex matcher handles basic demo commands locally (`open calculator`, `2 + 2`, `lock screen`, `screenshot`, `open terminal`) with `PROVIDER=local` so viva demos still work even if campus Wi-Fi drops!
3. **Cooldown / Circuit Breaker:** If Gemini fails 3 consecutive calls, temporarily route straight to Groq for `60s` (`gemini_cooldown_until`) to keep voice latency under `1s` instead of waiting 4s per turn.

---

### STEP 3 — Host Voice Pipeline (Wake Word → STT → LLM → TriOS → TTS)
Implement cleanly inside `tools/alex_bridge.py`:

1. **Audio Capture & Voice Activity Detection (VAD):**
   - Stream 16 kHz mono PCM chunks using `sounddevice` (or `pyaudio`) with RMS energy / WebRTC VAD end-of-utterance detection (`~700ms` silence).
2. **Speech-to-Text (STT):**
   - **Online Fast Mode:** Send recorded WAV clip to Groq Audio (`whisper-large-v3-turbo`) or Gemini multimodal audio input!
   - **Offline Wake-Word Gate:** Run lightweight local keyword matching (e.g., Vosk / `openwakeword` or quick local short-phrase STT) listening for **`"hey alex"`** or **`"alex"`**, then record the command payload cleanly (or support **Push-to-Talk** via GUI button / hotkey for noisy viva halls!).
3. **Speaker Personalization:**
   - Default greeting uses the user's configured display name (`"Akif"`, `"Hamza"`, `"Farhan"`) or active TriOS `auth_username()` passed by the guest poll URL (`GET /next?user=admin`).
   - Optionally extract user name if user says *"Hey Alex, I'm Akif, ..."* and pass it into `{user}` in `reply_template`.
4. **Spoken Feedback (TTS):**
   - Wait up to `2.5s` for TriOS `GET /ack?id=...&res=...` so `{result}` contains the **actual OS output** (`"4"` from Calculator, `"63 MB usable"` from Terminal, `"shots/shot_1.bmp"` from Screenshot).
   - Substitute `{user}` and `{result}` cleanly, then speak via Windows SAPI (`win32com.client` / `pyttsx3`) or `edge-tts`, and play a subtle chime (`audio_beep(880, 50)`) inside TriOS so both visual & audio cues feel cohesive!

---

### STEP 4 — TriOS Native Action Dispatcher & Calculator / App Hooks
Changes needed inside TriOS (`kernel/`):

1. **Expose Clean Internal Action Functions (`kernel/include/desktop.h`, `apps_user.cpp`):**
   - Add `AppId::Assistant` ("Alex", `IconId::Assistant`) to `desktop.h` and `desktop.cpp`.
   - In `kernel/gui/apps_user.cpp`: move `calc_press(char c)` / `calc.display` helper access out cleanly via a single small function:
     - `const char* desktop_calc_sequence(const char* keys);` → opens Calculator (`desktop_open_app(AppId::Calc)`), feeds each character of `keys` (`'C'`, `'2'`, `'+'`, `'2'`, `'='`) through the **exact real `calc_press()`** using `asm_add/sub/mul/div`, and returns `calc.display` (`"4"`, `"Div/0"`, etc.)!
   - Ensure `desktop_terminal_run(cmd)` captures output into a short summary buffer (`last_term_out`) using `console_set_sink()` so Alex can read CLI results aloud (`mem`, `uptime`, `net`).
2. **Add Lightweight Query Parameter Helper in `kernel/net/net.cpp` (only if needed):**
   - `net_http_get()` already exists (`kernel/include/net.h`); allow non-HTML plain text responses (no HTML stripping damage when `Content-Type: text/plain`, or add `net_http_get_raw()` <= 15 lines shared helper!).
3. **Create `kernel/gui/assistant.cpp` (`~180` lines max per `/ponytail`):**
   - Maintains `AlexState`: enabled toggle (default ON when `10.0.2.2:8765` responds), polling timer (`every 40 ticks = 400 ms` inside `desktop_run()` — never blocking the UI loop!), last provider badge (`GEMINI` / `GROQ` / `LOCAL`), typed prompt input box + `Ask Alex` button, live conversation log (8 entries), and structured action executor (`dispatch_alex_plan()`):
     - Loops line-by-line over host response (`ACT=open_app:calc`, `ACT=calc_seq:C2+2=`), executes each real TriOS API in order, captures `res`, replaces `{result}` in `SAY=...`, adds a Desktop Notification (`desktop_notify("Alex", reply)`), plays confirmation tone (`audio_beep(784, 60)`), logs to `audit_log("ALEX_CMD", cmd)`, and sends `GET http://10.0.2.2:8765/ack?id=...&res=...`.

---

### STEP 5 — Native "Alex" GUI App & Taskbar Integration (`/impeccable`)
1. **Desktop & Taskbar Visibility:**
   - Add a **Taskbar Mic / Alex pill** right beside **Search** (`[Start] [Search] [Alex] ...`) showing live state color:
     - Muted / Bridge Offline: `t.text_muted` (`Alex Off`)
     - Connected / Standby: `t.accent` (`Alex Ready`)
     - Executing / Speaking: `t.success` (`Alex Active`)
2. **Alex Window Layout (`540×400`):**
   - Header strip: Alex waveform/mic icon, active provider badge (`Primary: Gemini` vs `Fallback: Groq` vs `Local`), bridge connection indicator (`10.0.2.2:8765`), and Push-to-Talk trigger button (`Listen Now` sends `/listen` over HTTP to host mic!).
   - Scrolling transcript panel: user utterances in accent tint, Alex spoken confirmations + executed action chips (`Opened Calculator`, `Pressed 2+2= -> 4`).
   - Bottom input bar: type any command manually (`"open terminal and check net"`) + `Send` button (routes to `http://10.0.2.2:8765/prompt?text=...` so Alex is 100% testable even without a mic!).

---

### STEP 6 — Exact Execution Sequence for *"Alex, open Calculator, 2 + 2"*
Tracing every single hop from speech to spoken response:
1. Microphone captures PCM audio -> Host STT produces `"Hey Alex, go on to calculator, open calculator. Sum of 2 + 2."`.
2. Host Router calls Gemini (`gemini-3.5-flash-lite`, override with `ALEX_GEMINI_MODEL`) with `GEMINI_API_KEY`.
   - *(If Gemini returns 429/5xx/timeout, Router logs warning and automatically calls Groq `llama-3.3-70b-versatile` with `GROQ_API_KEY`.)*
3. Host queues task `ID=1`:
   - `ACT=open_app:calc`
   - `ACT=calc_seq:C2+2=`
   - `SAY={user}, 2 + 2 is equal to {result}.`
4. Within `<= 400 ms`, TriOS's `alex_poll()` receives `ID=1` from `http://10.0.2.2:8765/next`.
5. `dispatch_alex_plan()` runs inside the live TriOS desktop loop:
   - Opens **Calculator** window and brings it to front (`z_order`).
   - Feeds `'C'`, `'2'`, `'+'`, `'2'`, `'='` into `calc_press()`, invoking `asmlib` `asm_add(2, 2, &res)` → `calc.display` visually renders **`4`** on screen!
   - Formats local reply `"Akif, 2 + 2 is equal to 4."`, adds Desktop Notification, renders UI.
6. TriOS calls `GET http://10.0.2.2:8765/ack?id=1&ok=1&res=4`.
7. Host Bridge receives `res=4` and speaks via TTS: **"Akif, 2 + 2 is equal to 4."**

---

### STEP 7 — Security Boundaries & Guardrails (Mandatory)
1. **Authentication Lock Gate:** When `!auth_is_logged_in() || auth_is_locked()`, **Alex MUST refuse all OS/app actions** (only an explicit safe `"Lock status: please sign in first"` reply — never unlock via voice alone, never open apps pre-login!).
2. **Privilege Enforcement:** Every Alex action executes under the currently signed-in session UID (`auth_uid()`, `auth_is_admin()`). If signed in as `guest`:
   - Opening `Recovery -> Drop to CLI`, `Reset User FS`, creating users, or reading `system/users.db` / `system/audit.log` **remains strictly denied** (`Permission denied`).
3. **Command Allowlist & Sanitization:**
   - Never pass unvalidated LLM text directly into `shell_exec_line()` without length caps (`<= 127` chars) and rejecting destructive commands (`rm system/*`) unless explicitly confirmed.
   - Calculator parser `calc_seq` accepts strictly `[0-9+\-*/=C]` (no buffer overflows).
   - Host Bridge binds ONLY to `127.0.0.1:8765` (never `0.0.0.0`) so LAN attackers cannot inject commands into QEMU!
4. **Audit Trail:** Every executed Alex intent records `audit_log("ALEX_ACT", action_summary)` inside `system/audit.log`.
5. **Validated plans only (v2):** the LLM never sends raw commands. Every action is checked against fixed lists in the bridge (`APPS`, `WINDOW_OPS`, `APP_TABS`, `QUERIES`) and again in the guest, which rejects unknown apps, tabs and topics with `ok=0`. `query` is read-only; window and tab actions use the same paths as the mouse.
6. **Fast path is exact (v2):** `fast_route` matches whole utterances only ("open the terminal", "close this", "go to the firewall tab"). A compound or ambiguous request ("open settings and turn on dark mode", a tab name two apps share) always goes to the LLM.
7. **No promises while locked (v2):** the guest reports `locked` in its screen context, and the bridge then waits for the guest's answer instead of speaking an early "Done".

---

### STEP 8 — Testing & Acceptance Criteria

Before merging `feat/alex-assistant` into `main`, verify **all 4 test layers**:
1. **Host Router Unit Tests (`pytest` / `unittest`, zero live API cost):**
   - Mock `Gemini HTTP 200` -> asserts Gemini selected (`provider == "gemini"`).
   - Mock `Gemini HTTP 429 / Timeout` + `Groq HTTP 200` -> asserts seamless automatic failover (`provider == "groq"`).
   - Mock both down -> asserts safe local regex fallback or graceful error message.
   - Malicious LLM JSON (e.g., trying invalid op `format_disk`) -> asserts validator rejects it.
2. **Guest QEMU SLIRP Integration Test (`tests/run_tests.py`):**
   - Start a minimal Python fake bridge server on `127.0.0.1:<ephemeral_port>` queuing:
     - `ACT=open_app:calc`
     - `ACT=calc_seq:C2+2=`
     - `SAY={user}, 2 + 2 is equal to {result}.`
   - Boot `trios.img` with `gui=True`, sign in `trios\n`, verify TriOS polls the server, executes Calculator (`calc_seq`), and POSTs/GETs `/ack?...res=4` back cleanly!
   - Also verify locked-session safety: lock screen -> host queues `open_app:terminal` -> TriOS refuses (`ok=0&res=locked`).
3. **Live Voice Smoke Test (Manual in Viva Hall):**
   - Export `GEMINI_API_KEY` + `GROQ_API_KEY`, run `python tools/alex_bridge.py`, launch `make run`, say *"Hey Alex, open Calculator, sum of 2 + 2"*, verify Calculator shows `4` and host speakers say *"Akif, 2 + 2 is equal to 4."*

---

## 4. Recommended Git Execution Order When Implementing Next
1. Branch cleanly from `main`: `git switch -c feat/alex-assistant`.
2. Add `net_http_get_raw()` (`kernel/net/net.cpp`) + `desktop_calc_sequence()` (`kernel/gui/apps_user.cpp`) + `AppId::Assistant` (`kernel/gui/assistant.cpp` & `desktop.cpp`).
3. Add `tools/alex_bridge.py` (`Gemini` primary + `Groq` fallback + STT/TTS + local HTTP server) and `tools/requirements-alex.txt` (kept separate from kernel build `requirements.txt`).
4. Add unit tests (`tools/test_alex_router.py`) + QEMU SLIRP integration test (`tests/run_tests.py`).
5. Run `make clean && make && make test`, update `HANDOFF.md` & `plan.md`, and merge to `main`.
