# TriOS User Flows (viva guide)

This file follows a user from power-on to using apps, first **without Alex**, then **with Alex**.
Each step names the file that does the work, so you can open it during the viva.

---

## 1. The complete user journey at a glance

```mermaid
flowchart TD
    A["Power on: make run"] --> B["Bootloader: stage 1, stage 2<br/>32-bit mode, load kernel"]
    B --> C["Kernel starts: memory, drivers,<br/>disk, integrity check, network"]
    C --> D["Boot splash with real progress"]
    D --> E["Login screen"]
    E -->|"wrong password"| E2["Error + delay after repeated failures<br/>(audit logged)"]
    E2 --> E
    E -->|"admin / trios or guest / guest"| F["Desktop"]
    F --> G["Use apps with mouse + keyboard"]
    F --> H["Ask Alex (voice or typed)"]
    F --> I["Terminal: shell commands"]
    G --> J["Lock (Start menu, or idle auto-lock)"]
    H --> J
    I --> J
    J -->|"password"| F
    F --> K["Shut down / Restart / Recovery"]
```

---

## 2. Without Alex

### 2.1 Signing in

```mermaid
sequenceDiagram
    actor U as User
    participant KB as Keyboard driver (IRQ 1)
    participant D as desktop.cpp (login screen)
    participant A as auth.cpp
    participant FS as TRFS (system/users.db)
    participant LOG as system/audit.log
    U->>KB: types username + password, Enter
    KB->>D: key events
    D->>A: auth_login(user, password)
    A->>FS: read salt + stored hash
    A->>A: PBKDF2-SHA-256(password, salt), compare in constant time
    alt correct
        A->>LOG: LOGIN_OK
        A-->>D: success, uid
        D->>U: desktop appears
    else wrong
        A->>LOG: LOGIN_FAIL
        A-->>D: fail (delay grows after repeated failures)
        D->>U: "wrong password"
    end
```

Passwords are never stored. Only a salted PBKDF2 hash is kept, and only admin can read the users file.

### 2.2 Clicking an app (for example, Calculator)

```mermaid
sequenceDiagram
    actor U as User
    participant M as Mouse driver (IRQ 12)
    participant D as desktop.cpp main loop
    participant APP as apps_user.cpp (Calculator)
    participant R as render_scene + fb_present
    U->>M: moves mouse, clicks Calculator icon
    M->>D: MouseEvent(x, y, pressed)
    D->>D: hit-test: which icon or window is under (x, y)?
    D->>APP: desktop_open_app(Calc): new window, on top
    U->>D: clicks 2, +, 2, =
    D->>APP: click_calc(x, y)
    APP->>APP: calc_press(): uses asm_add from asmlib/math.asm
    D->>R: frame is dirty: redraw into back buffer, copy to screen
    R->>U: display shows 4
```

### 2.3 Typing a shell command (CLI or desktop Terminal)

```mermaid
sequenceDiagram
    actor U as User
    participant SH as shell.cpp
    participant CMD as commands_*.cpp
    participant K as Kernel services
    U->>SH: types "top" + Enter
    SH->>SH: split into words, find "top" in the command table
    SH->>CMD: cmd_top(args)
    CMD->>K: diag_query(cpu / mem / tasks)
    K-->>CMD: "CPU 3% busy ...", "RAM 27% used ..."
    CMD->>U: prints the lines (serial + screen, or the Terminal window)
```

The same shell code serves the text CLI and the desktop Terminal app. Output goes to whatever "sink" is set
(`console_set_sink`), so commands do not care where they print.

### 2.4 Opening a file the user is not allowed to read

```mermaid
flowchart LR
    U["guest types: cat system/audit.log"] --> O["open_readable() in commands_files.cpp"]
    O --> P{"fs_can_read(uid, file)?<br/>owner + permission bits"}
    P -->|"no"| X["permission denied"]
    P -->|"yes"| Y["print the file"]
```

`cat`, `grep`, `head`, `tail` and `wc` all go through the same permission check.

### 2.5 Browsing a web page

```mermaid
flowchart LR
    U["User types a URL in Browser"] --> B{"http or https?"}
    B -->|"http"| N["Kernel TCP/IP: DNS, TCP handshake,<br/>GET, strip HTML tags"]
    B -->|"https"| G["Ask host bridge /web gateway<br/>(TriOS has no TLS)"]
    G --> C{"public address?<br/>checked on every redirect"}
    C -->|"no"| X["Blocked private host"]
    C -->|"yes"| F["Host fetches over TLS,<br/>returns plain text"]
    N --> S["Browser shows title, text, links"]
    F --> S
```

---

## 3. With Alex

### 3.1 Three ways to ask Alex

| Way | How | Where it enters |
|---|---|---|
| Voice, push-to-talk | Press Enter in the bridge window, or click Listen in the Alex window | Bridge records the mic, speech-to-text |
| Voice, hands-free | Start the bridge with `--wake`, say "Hey Alex, ..." | Bridge hears the wake word, speech-to-text |
| Typed | Type in the Alex window, type in the bridge window, or run `alex <request>` in the desktop Terminal | `/prompt` on the bridge |

### 3.2 The full journey of one request

Example: *"Hey Alex, what is 12 times 3 plus 4?"*

```mermaid
sequenceDiagram
    actor U as User
    participant BR as Python bridge (host)
    participant AI as Groq / Gemini
    participant G as TriOS Alex client (assistant.cpp)
    participant APP as Calculator (apps_user.cpp)

    U->>BR: speaks
    BR->>AI: audio to Whisper (speech-to-text)
    AI-->>BR: "what is 12 times 3 plus 4"
    BR->>BR: fast_route? exact command? no
    BR->>AI: prompt + screen context + last 6 turns + allowed actions
    AI-->>BR: JSON plan: open_app calc, calc_seq C12*3+4=, reply text
    BR->>BR: validate: allowlisted ops, argument types + lengths
    BR->>BR: queue task ID=1
    loop every 100-400 ms
        G->>BR: GET /next?user=admin&ctx=focus, cpu, mem
    end
    BR-->>G: ID=1, ACT=open_app:calc, ACT=calc_seq:C12*3+4=, SAY=...
    G->>G: locked? refuse. Each op allowlisted again in run_action()
    G->>APP: open Calculator, press C 1 2 * 3 + 4 =
    APP-->>G: display "40"
    G->>BR: GET /ack?id=1&ok=1&res=40
    BR->>U: speaks "admin, the answer is 40."
```

### 3.3 The decision tree inside the bridge

```mermaid
flowchart TD
    IN["Request text"] --> FP{"Exact command?<br/>'open the terminal', 'type ...',<br/>'remind me in 5 minutes to ...'"}
    FP -->|"yes"| PLAN["Plan built instantly, no AI call"]
    FP -->|"no"| G{"Groq works?"}
    G -->|"yes"| PLAN2["AI plan"]
    G -->|"no"| GE{"Gemini works?"}
    GE -->|"yes"| PLAN2
    GE -->|"no"| LR["Local rules (basic commands)"]
    LR --> PLAN
    PLAN2 --> V{"Valid?<br/>only allowed ops, checked arguments"}
    PLAN --> V
    V -->|"no"| REF["Refuse + explain"]
    V -->|"yes"| SPLIT{"Bridge-only op?"}
    SPLIT -->|"look"| LOOK["Screenshot via QMP, ask Gemini,<br/>speak the description"]
    SPLIT -->|"remind"| REM["Start a timer; later queue a notify toast"]
    SPLIT -->|"guest ops"| Q["Queue for TriOS"]
```

### 3.4 Inside TriOS: what happens to each action

```mermaid
flowchart TD
    P["Plan arrives on /next"] --> L{"Screen locked?"}
    L -->|"yes"| R1["Refuse: locked"]
    L -->|"no"| OP{"Which op?"}
    OP -->|"open_app, window, app_tab,<br/>desk, query, calc_seq, settings"| RUN["Run at once"]
    OP -->|"type_text, notify"| CHK["Printable text only, length capped"] --> RUN
    OP -->|"copy_from"| CP["Copy app result to clipboard<br/>(never sent back to the AI)"] --> RUN
    OP -->|"shell, read-only command"| RUN
    OP -->|"shell, changes something"| ASK["Show Allow / Deny bar"]
    ASK -->|"Allow"| RUN
    ASK -->|"Deny"| R2["Refuse, audit ALEX_DENIED"]
    OP -->|"unknown op"| R3["Refuse: unknown action"]
    RUN --> AUD["Audit log (state-changing ops)"]
    AUD --> ACK["/ack with ok + short result"]
```

### 3.5 Answering a question about the system

*"What's my CPU usage?"*

```mermaid
sequenceDiagram
    actor U as User
    participant BR as Bridge
    participant G as TriOS
    participant AI as AI model
    U->>BR: "what's my CPU usage?"
    BR->>G: ACT=query:cpu
    G->>G: diag_query("cpu") reads live kernel counters
    G-->>BR: /ack res="CPU 12% busy at 2568 MHz, busiest: desktop 9%"
    BR->>AI: "phrase this as one friendly sentence"
    AI-->>BR: "Your CPU is fairly quiet at 12 percent."
    BR->>U: speaks it
```

### 3.6 Security alerts (Alex speaks first)

```mermaid
sequenceDiagram
    participant A as auth.cpp / integrity.cpp
    participant G as assistant.cpp
    participant BR as Bridge
    actor U as User
    A->>A: failed unlock / protected file changed / boot check failed
    G->>BR: next poll carries alert=login:1
    BR->>U: "Security alert: 1 failed sign-in attempt. Open Security Center for details."
    Note over G,BR: each alert is reported once (counter advances only after a successful poll)
```

### 3.7 Screen vision ("what's on my screen?")

```mermaid
flowchart LR
    Q["'what's on my screen?'"] --> C{"Guest online, signed in,<br/>not locked?"}
    C -->|"no"| X["Refuse (login screen shows demo passwords)"]
    C -->|"yes"| S["QMP screendump on 127.0.0.1:4444"]
    S --> P["Convert to PNG (zlib), delete temp file"]
    P --> GM["Gemini describes it"]
    GM --> SP["Alex speaks the description"]
```

---

## 4. Timing (measured)

| Step | Time |
|---|---|
| Exact command (fast path), e.g. "open the terminal" | No AI call: guest picks it up on the next poll (100-400 ms) |
| AI plan with kept-alive HTTPS | about 0.3-0.5 s (was 2-6 s before connection reuse) |
| Guest polling | 400 ms idle, 100 ms while the bridge is busy, 5 s when offline |
| Screen vision | screenshot about 0.1 s, answer about 2.4 s |

---

## 5. Viva one-liners

- **Who decides what to do?** The AI suggests a plan; both the bridge and TriOS check it against an allowlist before anything runs.
- **Can the AI run any command?** No. Only listed actions. Shell commands that change things need the user's Allow click, and everything is audited.
- **What if there is no internet or key?** Exact commands still work through the fast path and local rules.
- **What if the screen is locked?** TriOS refuses every Alex action until the user signs back in.
