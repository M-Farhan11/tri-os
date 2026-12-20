"""Alex host bridge: microphone -> speech-to-text -> LLM intent router -> TriOS -> text-to-speech.

TriOS (inside QEMU) polls this server over plain HTTP at 10.0.2.2:8765, which QEMU's user-mode
network forwards to 127.0.0.1:8765 here. API keys stay in this process (read from .env); they are
never sent to the guest.

    python tools/alex_bridge.py            # serve + type prompts in this console
    python tools/alex_bridge.py --wake     # also listen for "Hey Alex" on the microphone

Providers: Groq (primary, fastest) -> Gemini (fallback) -> local rules (offline); ALEX_PRIMARY=gemini swaps them. Voice input needs
`pip install sounddevice numpy`; everything else is the Python standard library.
"""
import argparse
import base64
import html
import http.client
import io
import ipaddress
import json
import os
import re
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid
import wave
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOST, PORT = "127.0.0.1", 8765  # loopback only: nothing on the LAN can inject commands
TIMEOUT = 8.0
STT_TIMEOUT = 15.0  # audio uploads take longer than text prompts

APPS = ["mypc", "terminal", "browser", "settings", "taskmgr", "security", "appmgr", "editor",
        "calc", "recovery", "viewer", "alex", "diag"]
APP_TABS = {
    "settings": ["home", "display", "sound", "keyboard", "mouse", "network", "accounts", "date & time",
                 "storage", "privacy", "security", "about"],
    "diag": ["overview", "processes", "hardware", "storage", "network", "kernel", "security", "report"],
    "security": ["overview", "integrity", "firewall", "events", "accounts", "roadmap"],
    "taskmgr": ["processes", "sync"],
}
COPY_APPS = ["calc", "editor", "browser", "terminal", "mypc"]  # apps with a Ctrl+C source
QUERIES = ["cpu", "mem", "disk", "net", "tasks", "uptime", "time", "windows", "security"]
WINDOW_OPS = ["close", "minimize", "maximize", "restore", "focus", "left", "right"]
ACCENTS = ["blue", "orange", "green", "violet"]

SYSTEM_PROMPT = f"""You are Alex, the voice assistant built into TriOS, a small 32-bit desktop operating system.
Turn the user's request into a JSON object and nothing else:
{{"actions": [ ... ], "reply": "one or two short spoken sentences"}}
Allowed actions (use only these, in the order they should run):
- {{"op": "open_app", "app": one of {APPS}}}
- {{"op": "window", "do": one of {WINDOW_OPS}, "app": an app above or "this" for the focused window}}
- {{"op": "app_tab", "app": "settings" | "diag" | "security" | "taskmgr", "tab": a tab name}}  opens the app on that tab.
  Tabs: {APP_TABS}
- {{"op": "look", "question": "..."}}  ONLY when the user asks about what is on the screen ("what's on my
  screen", "read this error"): the bridge takes a screenshot and answers from it
- {{"op": "copy_from", "app": one of {COPY_APPS}}}  copies that app's result/text/URL to the clipboard
- {{"op": "type_text", "text": "..."}}  dictation: types the words into the Text Editor (opens it)
- {{"op": "remind", "minutes": 1-1440, "text": "what to remind"}}  a desktop notification and spoken reminder later
- {{"op": "query", "what": one of {QUERIES}}}  live system data; put {{result}} in the reply to say it
- {{"op": "desk", "to": 1-4 or "next" or "prev"}}   switch virtual desktop
- {{"op": "calc_seq", "keys": "calculator keys, only 0-9 + - * / = C, start with C, end with ="}}
  The calculator works on integers and evaluates left to right, e.g. "C12*3+4=".
- {{"op": "terminal_run", "cmd": "a TriOS shell command"}}  shell commands: ls, cat <f>, pwd, df, mem,
  pages, uptime, dmesg, net, ping <ip>, ps, help, echo <t>, mkdir <d>, touch <f>, write <f> <text>, rm <f>, cd <d>
- {{"op": "mypc_open", "dir": "folder path, empty for root"}}
- {{"op": "browser_open", "url": "http://... (plain http only)"}}
- {{"op": "settings_display", "dark": 0 or 1, "wallpaper": 0-3, "accent": one of {ACCENTS}}} (fields optional)
  wallpapers: 0 Indigo, 1 Ocean Teal, 2 Slate, 3 Ubuntu Aubergine
- {{"op": "screenshot"}}
- {{"op": "sys_status"}}   reports free RAM, IP address and time
- {{"op": "lock_screen"}}
Each request starts with "Screen:" describing what the user sees: focus=<app>[/<tab>] is the window in
front ("this", "here", "it" mean that window), wins lists open windows (* focused, - minimized,
@n on another desktop), desk is the current desktop, cpu/mem are live percentages. Use it to resolve
references, and answer simple questions about it directly in "reply". "Earlier:" lines are the last
requests and the actions taken; use them for follow-ups such as "now the network tab" or "close it".
In "reply" write {{user}} for the user's name and {{result}} for the output of the last action,
e.g. "{{user}}, 2 + 2 is equal to {{result}}." If the request is just a question, answer it in "reply"
with an empty actions list. Never invent other ops. Keep replies short; they are spoken aloud."""


# --------------------------------------------------------------------------- config
def load_env(path=os.path.join(ROOT, ".env")):
    """Fill os.environ from KEY=VALUE lines. .env wins over the process environment: a stale key left in
    Windows' user variables once silently replaced a freshly generated one. Returns the overridden names."""
    overridden = []
    if not os.path.exists(path):
        return overridden
    with open(path, encoding="utf-8-sig") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#") or "=" not in line:
                continue
            key, val = line.split("=", 1)
            key, val = key.strip(), val.strip().strip('"').strip("'")
            if not val:
                continue
            if os.environ.get(key) and os.environ[key] != val:
                overridden.append(key)
            os.environ[key] = val
    return overridden


def log(*parts):
    print(time.strftime("%H:%M:%S"), "[alex]", *parts, flush=True)


# --------------------------------------------------------------------------- plan validation
def validate_plan(obj):
    """Return (actions, reply) with every action checked against the allowlist, or raise ValueError."""
    if not isinstance(obj, dict) or not isinstance(obj.get("actions", []), list):
        raise ValueError("plan must be an object with an actions list")
    reply = str(obj.get("reply", ""))[:150].replace("\n", " ")
    out = []
    for a in obj.get("actions", [])[:6]:
        if not isinstance(a, dict):
            raise ValueError("action must be an object")
        op = a.get("op")
        if op == "open_app":
            if a.get("app") not in APPS:
                raise ValueError(f"unknown app {a.get('app')!r}")
            out.append(f"open_app:{a['app']}")
        elif op == "window":
            app = a.get("app", "this")
            if a.get("do") not in WINDOW_OPS or (app != "this" and app not in APPS):
                raise ValueError("bad window action")
            out.append(f"window:{a['do']},{app}")
        elif op == "app_tab":
            app, tab = a.get("app"), str(a.get("tab", "")).lower().strip()
            if app not in APP_TABS or tab not in APP_TABS[app]:
                raise ValueError("unknown app tab")
            out.append(f"app_tab:{app},{tab}")
        elif op == "copy_from":
            if a.get("app") not in COPY_APPS:
                raise ValueError("nothing to copy from that app")
            out.append(f"copy_from:{a['app']}")
        elif op == "type_text":
            text = " ".join(str(a.get("text", "")).split())[:200]
            if not text or not text.isprintable():
                raise ValueError("bad dictation")
            out.append(f"type_text:{text}")
        elif op == "remind":  # timed by the bridge; the guest later gets notify:<text>
            minutes, text = a.get("minutes"), " ".join(str(a.get("text", "")).replace(",", " ").split())[:80]
            if not isinstance(minutes, int) or not 1 <= minutes <= 1440 or not text:
                raise ValueError("bad reminder")
            out.append(f"remind:{minutes},{text}")
        elif op == "look":  # handled by the bridge itself, never sent to the guest
            out.append("look:" + " ".join(str(a.get("question") or "Describe the screen.").split())[:150])
        elif op == "query":
            if a.get("what") not in QUERIES:
                raise ValueError("unknown query")
            out.append(f"query:{a['what']}")
        elif op == "desk":
            to = str(a.get("to", ""))
            if to not in ("1", "2", "3", "4", "next", "prev"):
                raise ValueError("desk must be 1-4, next or prev")
            out.append(f"desk:{to}")
        elif op == "calc_seq":
            keys = str(a.get("keys", ""))
            if not re.fullmatch(r"[0-9+\-*/=C]{1,40}", keys):
                raise ValueError("bad calculator keys")
            out.append(f"calc_seq:{keys}")
        elif op == "terminal_run":
            cmd = str(a.get("cmd", "")).strip()
            if not cmd or len(cmd) > 120 or not all(32 <= ord(c) < 127 for c in cmd):
                raise ValueError("bad shell command")
            out.append(f"terminal_run:{cmd}")
        elif op == "mypc_open":
            d = str(a.get("dir", "")).strip("/")
            if len(d) > 47 or not re.fullmatch(r"[\w./-]*", d) or ".." in d:
                raise ValueError("bad folder")
            out.append(f"mypc_open:{d}")
        elif op == "browser_open":
            url = str(a.get("url", "")).strip()
            if url and "://" not in url:
                url = "http://" + url
            if not re.fullmatch(r"http://[\x21-\x7e]{1,90}", url):
                raise ValueError("only short plain http:// URLs are supported")
            out.append(f"browser_open:{url}")
        elif op == "settings_display":
            parts = []
            if "dark" in a:
                parts.append(f"dark={1 if a['dark'] in (1, True, '1') else 0}")
            if "wallpaper" in a:
                wp = int(a["wallpaper"])
                if not 0 <= wp <= 3:
                    raise ValueError("wallpaper must be 0..3")
                parts.append(f"wallpaper={wp}")
            if "accent" in a:
                if a["accent"] not in ACCENTS:
                    raise ValueError("bad accent")
                parts.append(f"accent={a['accent']}")
            out.append("settings_display:" + ",".join(parts))
        elif op in ("screenshot", "sys_status", "lock_screen"):
            out.append(op)
        else:
            raise ValueError(f"op {op!r} is not allowed")
    if not out and not reply:
        raise ValueError("empty plan")
    return out, reply


def parse_json(text):
    text = text.strip()
    if text.startswith("```"):
        text = re.sub(r"^```(?:json)?|```$", "", text, flags=re.M).strip()
    return json.loads(text)


# --------------------------------------------------------------------------- providers
# gemini-2.5-flash was closed to new keys; Google's 404 names 3.5-flash-lite as the replacement.
GEMINI_DEFAULT = "gemini-3.5-flash-lite"
# Groq sits behind Cloudflare, which rejects the default "Python-urllib" agent with error 1010.
UA = {"User-Agent": "trios-alex-bridge/1.0"}


class Pool:
    """One kept-alive HTTPS connection per API host. A fresh TLS connection measured 2-6 s on this
    link versus 0.3-0.5 s for a reused one, so reuse is the single biggest latency win."""

    def __init__(self):
        self.conns, self.locks, self.guard = {}, {}, threading.Lock()

    def post(self, url, data, headers, timeout):
        u = urllib.parse.urlsplit(url)
        path = u.path + (f"?{u.query}" if u.query else "")
        with self.guard:
            lock = self.locks.setdefault(u.netloc, threading.Lock())
        with lock:  # one request at a time per connection
            for attempt in (0, 1):
                conn = self.conns.get(u.netloc)
                if conn is None:
                    conn = self.conns[u.netloc] = http.client.HTTPSConnection(u.netloc, timeout=timeout)
                conn.timeout = timeout
                if conn.sock is not None:
                    conn.sock.settimeout(timeout)
                try:
                    conn.request("POST", path, data, {**UA, **headers})
                    r = conn.getresponse()
                    return r.status, r.reason, r.read()
                except (http.client.HTTPException, ConnectionError, OSError):
                    conn.close()
                    del self.conns[u.netloc]
                    if attempt or isinstance(sys.exc_info()[1], TimeoutError):
                        raise  # a timeout is not a stale socket: do not wait twice


POOL = Pool()


def http_post(url, data, headers, timeout=TIMEOUT):
    """POST bytes; returns the body or raises urllib.error.HTTPError for non-2xx (callers read e.code)."""
    for attempt in (0, 1):  # one retry: Gemini answers 503 "high demand" spikes that clear in a second
        status, reason, body = POOL.post(url, data, headers, timeout)
        if status < 300:
            return body
        if attempt or status not in (429, 503):
            raise urllib.error.HTTPError(url, status, reason, None, io.BytesIO(body))
        time.sleep(1.5)


def http_json(url, body, headers, timeout=TIMEOUT):
    return json.loads(http_post(url, json.dumps(body).encode(), {"Content-Type": "application/json", **headers},
                                timeout))


ANSWER_PROMPT = """You are Alex, the voice of the TriOS desktop. You get the user's question and live system
data. Answer in one or two short spoken sentences using only that data. No markdown, no lists, no JSON."""


def call_gemini(prompt, system=SYSTEM_PROMPT, as_json=True):
    key = os.environ.get("GEMINI_API_KEY")
    if not key:
        raise RuntimeError("GEMINI_API_KEY not set")
    model = os.environ.get("ALEX_GEMINI_MODEL", GEMINI_DEFAULT)
    data = http_json(
        f"https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent",
        {"systemInstruction": {"parts": [{"text": system}]},
         "contents": [{"role": "user", "parts": [{"text": prompt}]}],
         "generationConfig": {"responseMimeType": "application/json" if as_json else "text/plain",
                              "temperature": 0.1,
                              "thinkingConfig": {"thinkingLevel": "minimal"}}},  # halves latency for short plans
        {"x-goog-api-key": key})
    return data["candidates"][0]["content"]["parts"][0]["text"]


def call_groq(prompt, system=SYSTEM_PROMPT, as_json=True):
    key = os.environ.get("GROQ_API_KEY")
    if not key:
        raise RuntimeError("GROQ_API_KEY not set")
    # llama-3.3-70b-versatile was retired; qwen3.8-27b planned every test prompt correctly in ~0.8 s.
    model = os.environ.get("ALEX_GROQ_MODEL", "qwen/qwen3.8-27b")
    data = http_json(
        "https://api.groq.com/openai/v1/chat/completions",
        {"model": model, "temperature": 0.1, "response_format": {"type": "json_object" if as_json else "text"},
         "messages": [{"role": "system", "content": system}, {"role": "user", "content": prompt}]},
        {"Authorization": f"Bearer {key}"})
    return data["choices"][0]["message"]["content"]


NUM_WORDS = {"zero": 0, "one": 1, "two": 2, "three": 3, "four": 4, "five": 5, "six": 6, "seven": 7,
             "eight": 8, "nine": 9, "ten": 10, "eleven": 11, "twelve": 12, "twenty": 20, "hundred": 100}
OPS = [("plus", "+"), ("add", "+"), ("minus", "-"), ("subtract", "-"), ("times", "*"),
       ("multiplied by", "*"), ("into", "*"), ("x", "*"), ("divided by", "/"), ("over", "/"),
       ("+", "+"), ("-", "-"), ("*", "*"), ("/", "/")]
APP_WORDS = {"calculator": "calc", "calc": "calc", "terminal": "terminal", "browser": "browser",
             "settings": "settings", "task manager": "taskmgr", "security": "security",
             "app manager": "appmgr", "editor": "editor", "text editor": "editor", "my pc": "mypc",
             "files": "mypc", "file explorer": "mypc", "recovery": "recovery", "image viewer": "viewer",
             "security center": "security", "diagnostics": "diag", "system diagnostics": "diag"}
APP_SPOKEN = {"calc": "the calculator", "terminal": "the terminal", "browser": "the browser",
              "settings": "settings", "taskmgr": "task manager", "security": "security center",
              "appmgr": "app manager", "editor": "the editor", "mypc": "my PC", "recovery": "recovery",
              "viewer": "the image viewer", "diag": "diagnostics"}
_FILLER = re.compile(r"^(?:(?:hey |ok |okay )?alexa?\W*)?(?:please |can you |could you )*|\W*(?:please|thanks|thank you)?\W*$")
_APP_RE = "|".join(sorted(map(re.escape, APP_WORDS), key=len, reverse=True))


def fast_route(text, context=""):
    """Instant plans for exact, unambiguous commands; anything else returns None and goes to the LLM.
    Patterns must match the whole utterance, so "open settings and turn on dark mode" is not cut short."""
    t = _FILLER.sub("", text.lower().strip()).strip(" .!?")
    focus = re.search(r"focus=([a-z]+)", context)
    focus = focus.group(1) if focus else ""
    if m := re.fullmatch(rf"(?:open|launch|start|show)(?: the| my)? ({_APP_RE})", t):
        app = APP_WORDS[m.group(1)]
        return [f"open_app:{app}"], f"Opening {APP_SPOKEN[app]}."
    if m := re.fullmatch(rf"(close|minimi[sz]e|maximi[sz]e|restore)(?: the| my)? ({_APP_RE}|this|it|this window)", t):
        do = {"close": "close", "minimise": "minimize", "minimize": "minimize", "maximise": "maximize",
              "maximize": "maximize", "restore": "restore"}[m.group(1)]
        app = "this" if m.group(2) in ("this", "it", "this window") else APP_WORDS[m.group(2)]
        return [f"window:{do},{app}"], "Done."
    if m := re.fullmatch(r"(?:go to|open|show|switch to)(?: the)? ([a-z& ]+?) tab(?: in ([a-z ]+))?", t):
        tab, where = m.group(1).strip(), (m.group(2) or "").strip()
        apps = [APP_WORDS[where]] if where in APP_WORDS else [a for a in APP_TABS if tab in APP_TABS[a]]
        if focus in apps and tab in APP_TABS[focus]:
            apps = [focus]  # "network tab" while Diagnostics is in front means its tab
        if len(apps) == 1 and apps[0] in APP_TABS and tab in APP_TABS[apps[0]]:
            return [f"app_tab:{apps[0]},{tab}"], f"Opening the {tab} tab."
        return None
    if m := re.fullmatch(r"(?:switch to |go to )?(?:desktop|desk) ([1-4])|(next|previous) desktop", t):
        to = m.group(1) or ("next" if m.group(2) == "next" else "prev")
        return [f"desk:{to}"], "Switching desktop."
    if re.fullmatch(r"lock(?: the| my)? (?:screen|computer|pc)", t):
        return ["lock_screen"], "Locking your screen."
    if m := re.fullmatch(r"(?:type|write|dictate)(?: this)?(?: in(?:to)? the editor)?:? (.{1,200})", text.strip(), re.I):
        if not re.search(r"\b(?:and then|then open|and open)\b", m.group(1), re.I):  # compound: let the LLM plan
            return [f"type_text:{' '.join(m.group(1).split())}"], "Typed it in the editor."
    if m := re.fullmatch(rf"copy (?:the |my )?(this|that|{_APP_RE})(?: result| text| url| address| output| answer)?", t):
        app = focus if m.group(1) in ("this", "that") else APP_WORDS[m.group(1)]
        if app in COPY_APPS:
            return [f"copy_from:{app}"], "Copied to the clipboard."
    if m := re.fullmatch(r"remind me in (\d{1,4}) (minutes?|mins?|hours?) to (.{1,80})", t):
        minutes = int(m.group(1)) * (60 if m.group(2).startswith("hour") else 1)
        if 1 <= minutes <= 1440:
            return [f"remind:{minutes},{' '.join(m.group(3).replace(',', ' ').split())}"], ""
    if re.fullmatch(r"what(?:'s| is) on (?:my|the) screen|what do you see|(?:look at|describe|read) (?:my|the) screen", t):
        return ["look:Describe what is on the screen."], ""
    if re.fullmatch(r"take a screenshot|screenshot", t):
        return ["screenshot"], "Screenshot saved."
    return None



def local_route(prompt):
    """Offline rules for the demo commands, so Alex still works with no keys or no internet."""
    p = prompt.lower()
    for w, n in NUM_WORDS.items():
        p = re.sub(rf"\b{w}\b", str(n), p)
    actions = []
    reply = "Done, {user}."
    m = re.search(r"(-?\d+)\s*(plus|add|minus|subtract|times|multiplied by|into|x|divided by|over|[+\-*/])\s*(-?\d+)", p)
    for word, app in sorted(APP_WORDS.items(), key=lambda kv: -len(kv[0])):
        if re.search(rf"\b(open|launch|start|show|go to)\b.*\b{word}\b", p) and not m:
            actions.append({"op": "open_app", "app": app})
            reply = f"Opened {word}, {{user}}."
            break
    if m:
        sym = dict(OPS)[m.group(2)]
        a, b = m.group(1), m.group(3)
        actions.append({"op": "calc_seq", "keys": f"C{a}{sym}{b}=".replace("C-", "C0-")})
        reply = f"{{user}}, {a} {sym} {b} is equal to {{result}}."
    elif "screenshot" in p or "screen shot" in p:
        actions, reply = [{"op": "screenshot"}], "Screenshot saved as {result}."
    elif re.search(r"\block\b", p):
        actions, reply = [{"op": "lock_screen"}], "Locking your screen, {user}."
    elif "dark mode" in p or "light mode" in p:
        actions = [{"op": "settings_display", "dark": 1 if "dark" in p else 0}]
        reply = "Switched to " + ("dark" if "dark" in p else "light") + " mode."
    elif re.search(r"\b(status|memory|ram|ip address|what time)\b", p):
        actions, reply = [{"op": "sys_status"}], "{user}, you have {result}."
    elif mm := re.search(r"\b(?:run|execute)\s+(.+)$", p):
        actions = [{"op": "terminal_run", "cmd": mm.group(1).strip()}]
        reply = "{result}"
    if not actions:
        raise ValueError("no local rule matched")
    return {"actions": actions, "reply": reply}


def default_providers():
    order = [("groq", call_groq), ("gemini", call_gemini)]
    if os.environ.get("ALEX_PRIMARY", "").lower() == "gemini":
        order.reverse()
    return [(n, f) for n, f in order if os.environ.get(f"{n.upper()}_API_KEY")]


class Router:
    """Primary provider, then the other, then local rules. Three failures in a row put a provider
    in a 60 s cool-down so a dead API does not add its timeout to every request."""

    def __init__(self, providers=None):
        self.providers = providers if providers is not None else default_providers()
        self.fails = {}
        self.cooldown_until = {}

    def route(self, prompt, raw=None):
        """prompt goes to the LLMs (it may carry screen context); raw is the user's own words for local rules."""
        errors = []
        for name, fn in self.providers:
            if time.time() < self.cooldown_until.get(name, 0.0):
                errors.append(f"{name}: cooling down")
                continue
            try:
                actions, reply = validate_plan(parse_json(fn(prompt)))
                self.fails[name] = 0
                return name, actions, reply
            except Exception as e:  # HTTP 429/5xx, timeout, missing key or bad JSON: try the next one
                errors.append(f"{name}: {short_error(e)}")
                log(f"{name} failed ({short_error(e)}), trying next")
                self.fails[name] = self.fails.get(name, 0) + 1
                if self.fails[name] >= 3:
                    self.cooldown_until[name] = time.time() + 60
                    self.fails[name] = 0
        try:
            actions, reply = validate_plan(local_route(raw if raw is not None else prompt))
            return "local", actions, reply
        except ValueError:
            log("all providers failed:", "; ".join(errors))
            return "local", [], "Sorry, I could not reach my AI providers and no offline rule matched."


def answer_from_data(router, question, data):
    """Turn raw query output ("CPU 18% busy; busiest: desktop 12%") into a natural spoken answer.
    Returns None when no provider answers, so the caller falls back to the plan's template."""
    for name, fn in router.providers:
        if time.time() < router.cooldown_until.get(name, 0.0):
            continue
        try:
            text = fn(f"Question: {question}\nData: {data}", system=ANSWER_PROMPT, as_json=False)
            text = re.sub(r"<think>.*?</think>", "", text, flags=re.S)  # reasoning models may prepend this
            text = " ".join(text.replace("*", "").split())[:220]
            if text:
                return text
        except Exception as e:
            log(f"{name} answer failed ({short_error(e)})")
    return None


# --------------------------------------------------------------------------- screen vision
QMP_ADDR = ("127.0.0.1", 4444)  # make run exposes QMP here, on loopback only
VISION_PROMPT = """You are Alex, looking at a screenshot of the TriOS desktop. Answer the user's question
about it in one to three short spoken sentences. Read text exactly when asked. No markdown."""


def png_encode(width, height, rgb):
    """Minimal PNG (8-bit RGB, no filter) with zlib only, so the bridge needs no imaging library."""
    stride = width * 3
    raw = b"".join(b"\x00" + rgb[y * stride:(y + 1) * stride] for y in range(height))

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def screen_png(addr=QMP_ADDR):
    """Ask QEMU for the current frame over QMP (screendump writes a PPM) and return it as PNG."""
    path = os.path.join(tempfile.gettempdir(), f"alex-screen-{os.getpid()}.ppm")
    with socket.create_connection(addr, timeout=3) as sock:
        f = sock.makefile("rw")
        f.readline()  # greeting
        for cmd in ({"execute": "qmp_capabilities"},
                    {"execute": "screendump", "arguments": {"filename": path}}):
            f.write(json.dumps(cmd) + "\n")
            f.flush()
            while True:
                reply = json.loads(f.readline())
                if "error" in reply:
                    raise RuntimeError(reply["error"].get("desc", "QMP error"))
                if "return" in reply:
                    break
    try:
        with open(path, "rb") as fh:
            data = fh.read()
    finally:
        os.remove(path)  # the frame may show private text: never leave it on disk
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", data)
    if not m:
        raise RuntimeError("unexpected screendump format")
    w, h = int(m.group(1)), int(m.group(2))
    return png_encode(w, h, data[m.end():m.end() + w * h * 3])


def describe_screen(png, question):
    key = os.environ.get("GEMINI_API_KEY")
    if not key:
        raise RuntimeError("GEMINI_API_KEY not set")
    model = os.environ.get("ALEX_GEMINI_MODEL", GEMINI_DEFAULT)
    data = http_json(
        f"https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent",
        {"systemInstruction": {"parts": [{"text": VISION_PROMPT}]},
         "contents": [{"role": "user", "parts": [
             {"inline_data": {"mime_type": "image/png", "data": base64.b64encode(png).decode()}},
             {"text": question}]}],
         "generationConfig": {"temperature": 0.2, "thinkingConfig": {"thinkingLevel": "minimal"}}},
        {"x-goog-api-key": key}, timeout=STT_TIMEOUT)
    text = data["candidates"][0]["content"]["parts"][0]["text"]
    return " ".join(text.replace("*", "").split())[:300]


def short_error(e):
    if isinstance(e, urllib.error.HTTPError):
        return f"HTTP {e.code}"
    return f"{type(e).__name__}: {str(e)[:80]}"


# --------------------------------------------------------------------------- speech
class WinTTS:
    """One long-lived PowerShell + System.Speech engine. Starting PowerShell and loading the speech
    assembly for every sentence cost 1-2 s before the first word; now each line is spoken at once."""
    SCRIPT = ("Add-Type -AssemblyName System.Speech; $s = New-Object System.Speech.Synthesis.SpeechSynthesizer; "
              "[Console]::InputEncoding = [Text.Encoding]::UTF8; "
              "while (($l = [Console]::In.ReadLine()) -ne $null) { if ($l) { $s.Speak($l) }; [Console]::Out.WriteLine('done') }")

    def __init__(self):
        self.proc = None
        self.lock = threading.Lock()

    def start(self):
        if self.proc is None or self.proc.poll() is not None:
            self.proc = subprocess.Popen(["powershell", "-NoProfile", "-NonInteractive", "-Command", self.SCRIPT],
                                         stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                         text=True, encoding="utf-8", bufsize=1)

    def say(self, text):
        with self.lock:
            self.start()
            self.proc.stdin.write(" ".join(text.split()) + "\n")
            self.proc.stdin.flush()
            self.proc.stdout.readline()  # returns when the sentence has been spoken


_win_tts = WinTTS()


def beep():
    """Short 'I'm listening' cue; much faster than speaking a word."""
    try:
        import winsound
        winsound.Beep(880, 120)
    except (ImportError, RuntimeError):
        pass


def speak(text):
    text = text.strip()
    if not text:
        return
    log("says:", text)
    try:
        if sys.platform == "win32":
            _win_tts.say(text)
        elif sys.platform == "darwin":
            subprocess.run(["say", text], timeout=30, check=False)
        else:
            subprocess.run(["espeak", text], timeout=30, check=False)
    except (OSError, subprocess.TimeoutExpired) as e:
        log("text-to-speech unavailable:", e)


def record_utterance(max_wait=6.0, max_len=10.0, silence=0.6):
    """Record 8 kHz mono until ~0.6 s of silence after speech (shorter feels laggy-free without
    cutting normal pauses between words). Returns WAV bytes or None."""
    try:
        import numpy as np
        import sounddevice as sd
    except ImportError:
        log("voice input needs: pip install sounddevice numpy")
        return None
    # 8 kHz (telephone quality) halves the upload; Whisper transcribes it as well as 16 kHz, and on a
    # slow uplink (~15 KB/s measured) a 16 kHz clip could not finish uploading before the timeout.
    rate, block = 8000, 800  # 100 ms blocks
    frames, started, quiet, waited = [], False, 0.0, 0.0
    with sd.InputStream(samplerate=rate, channels=1, dtype="int16", blocksize=block) as stream:
        # The first 300 ms set the room's noise floor; speech must be clearly louder.
        floor = max(float(np.sqrt(np.mean(stream.read(block)[0].astype(np.float32) ** 2))) for _ in range(3))
        threshold = max(400.0, floor * 3)
        while True:
            data, _ = stream.read(block)
            level = float(np.sqrt(np.mean(data.astype(np.float32) ** 2)))
            if level > threshold:
                started, quiet = True, 0.0
            elif started:
                quiet += 0.1
            if started:
                frames.append(data.copy())
                if quiet >= silence or len(frames) * 0.1 >= max_len:
                    break
            else:
                waited += 0.1
                if waited >= max_wait:
                    return None
    buf = io.BytesIO()
    with wave.open(buf, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(b"".join(f.tobytes() for f in frames))
    return buf.getvalue()


def transcribe(wav):
    """Groq Whisper first, Gemini audio understanding as the fallback."""
    timeout = STT_TIMEOUT + len(wav) / 8000  # give the upload itself time at 8 KB/s on a slow link
    if os.environ.get("GROQ_API_KEY"):
        try:
            boundary = uuid.uuid4().hex
            body = (f"--{boundary}\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\n"
                    f"{os.environ.get('ALEX_STT_MODEL', 'whisper-large-v3-turbo')}\r\n"
                    f"--{boundary}\r\nContent-Disposition: form-data; name=\"language\"\r\n\r\nen\r\n"
                    f"--{boundary}\r\nContent-Disposition: form-data; name=\"file\"; filename=\"a.wav\"\r\n"
                    "Content-Type: audio/wav\r\n\r\n").encode() + wav + f"\r\n--{boundary}--\r\n".encode()
            data = http_post("https://api.groq.com/openai/v1/audio/transcriptions", body,
                             {"Authorization": f"Bearer {os.environ['GROQ_API_KEY']}",
                              "Content-Type": f"multipart/form-data; boundary={boundary}"}, timeout)
            return json.loads(data).get("text", "").strip()
        except Exception as e:
            log("groq speech-to-text failed:", short_error(e))
    if os.environ.get("GEMINI_API_KEY"):
        try:
            model = os.environ.get("ALEX_GEMINI_MODEL", GEMINI_DEFAULT)
            data = http_json(
                f"https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent",
                {"contents": [{"role": "user", "parts": [
                    {"text": "Transcribe this audio exactly. Reply with the transcript only."},
                    {"inlineData": {"mimeType": "audio/wav", "data": base64.b64encode(wav).decode()}}]}]},
                {"x-goog-api-key": os.environ["GEMINI_API_KEY"]}, timeout=timeout)
            return data["candidates"][0]["content"]["parts"][0]["text"].strip()
        except Exception as e:
            log("gemini speech-to-text failed:", short_error(e))
    return ""


WAKE = re.compile(r"^\W*(?:hey|hi|ok|okay)?\W*alexa?\b\W*", re.I)  # STT often hears "Alexa"
# In wake mode the phrase may follow a greeting ("Hello, hey Alex ..."), so search the first words.
WAKE_ANY = re.compile(r"\b(?:(?:hey|hi|ok|okay)\W+)?alexa?\b\W*", re.I)


def find_wake(text):
    """Return the command after the wake phrase, or None when there is no wake phrase near the start."""
    m = WAKE_ANY.search(text)
    if not m or m.start() > 20:
        return None
    return text[m.end():].strip()


# --------------------------------------------------------------------------- browser TLS gateway
def _public_ip(host):
    """One address for host, or None unless every address it resolves to is public."""
    if not host:
        return None
    try:
        infos = socket.getaddrinfo(host, None, type=socket.SOCK_STREAM)
    except OSError:
        return None
    ips = [ipaddress.ip_address(info[4][0].split("%")[0]) for info in infos]
    if not ips or any(not ip.is_global or ip.is_multicast for ip in ips):
        return None
    return str(ips[0])


def _is_public_host(host):
    return _public_ip(host) is not None


class _PinnedHTTP(http.client.HTTPConnection):
    """Connects to the address that was checked, so DNS can not change between check and fetch."""

    def __init__(self, host, ip, **kw):
        super().__init__(host, **kw)
        self.ip = ip

    def connect(self):
        self.sock = socket.create_connection((self.ip, self.port), self.timeout)


class _PinnedHTTPS(http.client.HTTPSConnection):
    def __init__(self, host, ip, **kw):
        super().__init__(host, **kw)
        self.ip = ip

    def connect(self):
        sock = socket.create_connection((self.ip, self.port), self.timeout)
        self.sock = self._context.wrap_socket(sock, server_hostname=self.host)  # certificate still checked for host


def fetch_web_page(raw_url, max_redirects=5):
    """Fetch http/https web page for TriOS Browser over host TLS, returning plain readable text."""
    url = raw_url
    for _ in range(max_redirects + 1):
        parsed = urllib.parse.urlparse(url)
        if parsed.scheme not in ("http", "https") or not parsed.hostname:
            return "STATUS=Bad URL (http/https only)\nBODY:\nInvalid URL."
        ip = _public_ip(parsed.hostname)  # checked again for every redirect hop
        if not ip:
            return "STATUS=Blocked private host\nBODY:\nBlocked non-public IP/hostname."
        cls = _PinnedHTTPS if parsed.scheme == "https" else _PinnedHTTP
        conn = cls(parsed.hostname, ip, port=parsed.port, timeout=TIMEOUT)
        path = (parsed.path or "/") + (f"?{parsed.query}" if parsed.query else "")
        try:
            conn.request("GET", path, headers={"User-Agent": "Mozilla/5.0 (TriOS/3.0)",
                                               "Accept": "text/html,text/plain,*/*", "Accept-Encoding": "identity"})
            resp = conn.getresponse()
            location = resp.getheader("Location")
            if resp.status in (301, 302, 303, 307, 308) and location:
                conn.close()
                url = urllib.parse.urljoin(url, location)
                continue
            final_url = url
            status = f"{resp.status} {resp.reason or 'OK'}"
            raw_bytes = resp.read(160 * 1024)
        except Exception as e:
            return f"STATUS={short_error(e)}\nBODY:\nUnable to load {raw_url}\nReason: {short_error(e)}"
        finally:
            conn.close()
        break
    else:
        return "STATUS=Too many redirects\nBODY:\nThe page redirected too many times."

    raw = raw_bytes.decode("utf-8", errors="replace")
    m_title = re.search(r"(?is)<title[^>]*>(.*?)</title>", raw)
    title = html.unescape(re.sub(r"\s+", " ", m_title.group(1))).strip() if m_title else (parsed.hostname or "Page")

    links = []
    for href, lbl in re.findall(r'(?is)<a\b[^>]*\bhref=["\']([^"\']+)["\'][^>]*>(.*?)</a>', raw):
        if len(links) >= 6:
            break
        clean_lbl = html.unescape(re.sub(r"<[^>]+>|\s+", " ", lbl)).strip()
        abs_url = urllib.parse.urljoin(final_url, href)
        if clean_lbl and abs_url.startswith(("http://", "https://")):
            links.append((abs_url[:120], clean_lbl[:22]))

    cleaned = re.sub(r"(?is)<(script|style|head|svg|noscript)[^>]*>.*?</\1>", " ", raw)
    cleaned = re.sub(r"(?is)<!--.*?-->", " ", cleaned)
    cleaned = re.sub(r"(?i)<(?:br|/p|/div|/li|/h[1-6]|/tr)[^>]*>", "\n", cleaned)
    cleaned = re.sub(r"(?i)<li[^>]*>", "\n- ", cleaned)
    cleaned = re.sub(r"<[^>]+>", " ", cleaned)
    cleaned = html.unescape(cleaned)
    lines = [re.sub(r"[ \t]+", " ", ln).strip() for ln in cleaned.splitlines()]
    text = "\n".join(ln for ln in lines if ln)
    text = "".join(ch if (ch == "\n" or 32 <= ord(ch) < 127) else " " for ch in text)[:2800]

    out = [f"TITLE={title[:22]}", f"URL={final_url[:120]}", f"STATUS={status[:60]}"]
    for u, l in links:
        out.append(f"LINK={u}|{l}")
    out.append("BODY:")
    out.append(text or "(Empty page)")
    return "\n".join(out) + "\n"


# --------------------------------------------------------------------------- task queue + server
def security_alert_text(alert):
    """'fim:2,login:3,' -> one spoken sentence; unknown keys are ignored."""
    parts = dict(kv.split(":", 1) for kv in alert.split(",") if ":" in kv)
    said = []
    if parts.get("login", "").isdigit():
        n = int(parts["login"])
        said.append(f"{n} failed sign-in attempt{'s' if n != 1 else ''}")
    if parts.get("fim", "").isdigit():
        n = int(parts["fim"])
        said.append(f"{n} protected file{'s' if n != 1 else ''} changed")
    if parts.get("integrity") == "1":
        said.append("the measured boot check failed")
    return f"Security alert: {' and '.join(said)}. Open Security Center for details." if said else ""


class Bridge:
    def __init__(self, router=None, speak_fn=speak, record_fn=record_utterance, stt_fn=transcribe,
                 screen_fn=screen_png, vision_fn=describe_screen):
        self.router = router or Router()
        self.speak, self.record, self.stt = speak_fn, record_fn, stt_fn
        self.screen, self.vision = screen_fn, vision_fn
        self.lock = threading.Lock()
        self.queue = []      # tasks waiting for the guest to fetch
        self.sent = {}       # id -> task, waiting for its ack
        self.next_id = 1
        self.state = "idle"
        self.guest_user = "admin"
        self.mic = threading.Lock()  # one recording at a time (wake loop vs push-to-talk)
        self.last_poll = 0.0
        self.wake_mode = False
        self.context = ""  # latest screen context reported by the guest
        self.history = []  # last turns for follow-ups ("now the network tab"); bounded below

    def guest_online(self):
        return time.time() - self.last_poll < 6.0

    def display_name(self):
        name = os.environ.get("ALEX_USER_NAME") or self.guest_user
        return name[:1].upper() + name[1:]

    def handle_text(self, text):
        """Route one request and queue the plan for the guest. Runs in a worker thread."""
        text = WAKE.sub("", text).strip()
        if not text:
            return
        self.state = "thinking"
        t0 = time.time()
        fast = fast_route(text, self.context)
        recent = "".join(f"Earlier: {h}\n" for h in self.history)
        prompt = (f"Screen: {self.context}\n" if self.context else "") + recent + f"User: {text}"
        if fast:
            provider, (actions, reply) = "instant", fast
        else:
            provider, actions, reply = self.router.route(prompt, text)
        reminders = [a[7:] for a in actions if a.startswith("remind:")]
        if reminders:  # timers live in the bridge; nothing reaches the guest until one fires
            actions = [a for a in actions if not a.startswith("remind:")]
            reply = self.remind(reminders[0])
        looks = [a[5:] for a in actions if a.startswith("look:")]
        if looks:  # screen vision runs here in the bridge; the guest only gets the other actions
            actions = [a for a in actions if not a.startswith("look:")]
            reply = self.look(looks[0])
        reply = reply.replace("{user}", self.display_name())
        self.history = (self.history + [f"{text} -> {', '.join(actions) or 'answer'}"])[-6:]
        # Say it now when the words do not depend on TriOS's result: a plain answer, or an action
        # reply like "Opening settings" (spoken while the guest executes; failures are still spoken).
        spoken = not actions or ("{result}" not in reply and self.guest_online() and "locked" not in self.context)
        with self.lock:
            task = {"id": self.next_id, "heard": text, "provider": provider, "actions": actions,
                    "say": reply, "created": time.time(), "spoken": spoken}
            self.next_id += 1
            self.queue.append(task)
        log(f"#{task['id']} [{provider} {time.time() - t0:.1f}s] {text!r} -> {actions} say={reply!r}")
        self.state = "idle"
        if spoken:
            self.speak(reply.replace("{result}", ""))
        elif not self.guest_online():
            self.speak("TriOS is not connected yet. Start it with make run, and I will do it once it is up.")

    def remind(self, spec):
        minutes, text = spec.split(",", 1)

        def fire():
            with self.lock:
                self.queue.append({"id": self.next_id, "heard": f"reminder: {text}", "provider": "reminder",
                                   "actions": [f"notify:{text}"], "say": f"Reminder: {text}.",
                                   "created": time.time(), "spoken": True})
                self.next_id += 1
            log(f"reminder due: {text!r}")
            self.speak(f"Reminder: {text}.")
        # shortcut: reminders live in memory and are lost if the bridge restarts; persist them if needed.
        self.start_timer(int(minutes) * 60, fire)
        unit = "minute" if minutes == "1" else "minutes"
        return f"Okay, I will remind you in {minutes} {unit}."

    def start_timer(self, seconds, fn):
        t = threading.Timer(seconds, fn)
        t.daemon = True
        t.start()

    def look(self, question):
        # TriOS polls only while someone is signed in, so a live poll proves a session; the login
        # and lock screens are never captured (the login screen even shows the demo passwords).
        if not self.guest_online() or not self.context:
            return "Please sign in to TriOS first, then I can look at the screen."
        if "locked" in self.context:
            return "Your session is locked, so I will not look at the screen."
        try:
            return self.vision(self.screen(), question)
        except Exception as e:
            log(f"screen vision failed ({short_error(e)})")
            return "I could not see the screen. Start TriOS with make run, which opens the QMP port I use."

    def listen_once(self, cue=True):
        if not self.mic.acquire(blocking=False):
            log("already listening")
            return
        try:
            self.state = "listening"
            if cue:
                beep()
            log("listening... speak now")
            wav = self.record()
            t0 = time.time()
            text = self.stt(wav) if wav else ""
            if text:
                log(f"heard ({time.time() - t0:.1f}s):", text)
        finally:
            self.state = "idle"
            self.mic.release()
        if text:
            self.handle_text(text)
        else:
            self.speak("Sorry, I did not catch that.")

    def wake_loop(self):
        log('wake word mode: say "Hey Alex, ..."')
        while True:
            if self.state != "idle":
                time.sleep(0.2)
                continue
            with self.mic:
                wav = self.record(max_wait=5.0)
            if not wav:
                continue
            t0 = time.time()
            text = self.stt(wav)
            if not text:
                continue
            command = find_wake(text)
            if command is None:
                log(f"ignored (no 'Hey Alex'): {text!r}")
                continue
            log(f"heard ({time.time() - t0:.1f}s):", text)
            if not command:  # just "Hey Alex": beep, then take the command
                self.listen_once()
            else:
                self.handle_text(command)

    def next_body(self, user, ctx=""):
        self.guest_user = user or self.guest_user
        if ctx:
            ctx, _, alert = ctx.partition(";alert=")
            self.context = ctx[:200]
            if alert:  # TriOS sends each new security event once; say it without blocking the poll
                text = security_alert_text(alert)
                if text:
                    log(f"security alert: {alert}")
                    threading.Thread(target=self.speak, args=(text,), daemon=True).start()
        self.last_poll = time.time()
        keys = ",".join(k for k, env in (("gemini", "GEMINI_API_KEY"), ("groq", "GROQ_API_KEY"))
                        if os.environ.get(env)) or "none"
        head = f"STATE={self.state}\nKEYS={keys}\n"
        with self.lock:
            self.queue = [t for t in self.queue if time.time() - t["created"] < 30]  # stale voice commands expire
            if not self.queue:
                return head + "NONE\n"
            task = self.queue.pop(0)
            self.sent[task["id"]] = task
        lines = [f"ID={task['id']}", f"PROVIDER={task['provider']}", f"HEARD={task['heard'][:70]}"]
        lines += [f"ACT={a}" for a in task["actions"]]
        lines.append(f"SAY={task['say']}")
        return head + "\n".join(lines) + "\n"

    def ack(self, task_id, ok, res):
        with self.lock:
            task = self.sent.pop(task_id, None)
        if not task:
            return
        log(f"#{task_id} ack ok={ok} res={res!r}")
        if task.get("spoken") and ok:
            return
        if not ok:
            text = {"locked": "Your session is locked. Please sign in first.",
                    "denied by user": "Okay, I cancelled that command."}.get(res, f"I could not do that: {res}.")
        elif any(a.startswith("query:") for a in task["actions"]) and res:
            # Live data: let the LLM phrase it; the plan's own template is the fallback.
            text = answer_from_data(self.router, task["heard"], res) or task["say"].replace("{result}", res)
        else:
            text = task["say"].replace("{result}", res or "done")
        self.state = "speaking"
        try:
            self.speak(text)
        finally:
            self.state = "idle"

    def make_handler(self):
        bridge = self

        class Handler(BaseHTTPRequestHandler):
            def do_GET(self):
                url = urllib.parse.urlparse(self.path)
                q = {k: v[0] for k, v in urllib.parse.parse_qs(url.query).items()}
                if url.path == "/next":
                    body = bridge.next_body(q.get("user", ""), q.get("ctx", ""))
                elif url.path == "/ack":
                    threading.Thread(target=bridge.ack, daemon=True,
                                     args=(int(q.get("id", 0)), q.get("ok") == "1", q.get("res", ""))).start()
                    body = "OK\n"
                elif url.path == "/prompt":
                    bridge.guest_user = q.get("user", bridge.guest_user)
                    threading.Thread(target=bridge.handle_text, args=(q.get("text", ""),), daemon=True).start()
                    body = "QUEUED\n"
                elif url.path == "/listen":
                    threading.Thread(target=bridge.listen_once, daemon=True).start()
                    body = "LISTENING\n"
                elif url.path == "/status":
                    body = json.dumps({"state": bridge.state, "queued": len(bridge.queue)}) + "\n"
                elif url.path == "/web":
                    body = fetch_web_page(q.get("url", ""))
                else:
                    self.send_error(404)
                    return
                data = body.encode()
                self.send_response(200)
                self.send_header("Content-Type", "text/plain")
                self.send_header("Content-Length", str(len(data)))
                self.send_header("Connection", "close")
                self.end_headers()
                self.wfile.write(data)

            def log_message(self, *_):  # the guest polls every 400 ms; keep the console readable
                pass

        return Handler


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--wake", action="store_true", help='listen on the microphone for "Hey Alex"')
    ap.add_argument("--port", type=int, default=PORT)
    args = ap.parse_args()
    for name in load_env():
        log(f"note: {name} from .env replaces a different value set in the Windows environment")
    bridge = Bridge()
    bridge.wake_mode = args.wake
    server = ThreadingHTTPServer((HOST, args.port), bridge.make_handler())
    threading.Thread(target=server.serve_forever, daemon=True).start()
    order = " -> ".join([n for n, _ in bridge.router.providers] + ["local rules"])
    log(f"bridge on http://{HOST}:{args.port} (guest: 10.0.2.2:{args.port}); providers: {order}")
    if sys.platform == "win32":
        threading.Thread(target=_win_tts.start, daemon=True).start()  # warm the voice before first use
    if args.wake:
        threading.Thread(target=bridge.wake_loop, daemon=True).start()
    log("type a request and press Enter" + ("" if args.wake else ", or press Enter alone to speak")
        + " (Ctrl+C to quit)")
    try:
        for line in sys.stdin:
            if line.strip():
                bridge.handle_text(line.strip())
            elif args.wake:
                log('wake mode is listening already: just say "Hey Alex, ..."')
            else:
                bridge.listen_once()  # push-to-talk
        while True:  # stdin closed (e.g. started in the background): keep serving
            time.sleep(3600)
    except KeyboardInterrupt:
        log("bye")
        os._exit(0)  # daemon threads may be blocked in the microphone read


if __name__ == "__main__":
    main()
