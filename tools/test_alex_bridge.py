"""Unit tests for the Alex host bridge: routing, failover, validation, queue. No network, no API cost.

    python tools/test_alex_bridge.py
"""
import json
import os
import sys
import threading
import unittest
import urllib.error

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import alex_bridge as ab  # noqa: E402

CALC = json.dumps({"actions": [{"op": "open_app", "app": "calc"}, {"op": "calc_seq", "keys": "C2+2="}],
                   "reply": "{user}, 2 + 2 is equal to {result}."})


def ok(text):
    return lambda prompt: text


def fail(code):
    def f(prompt):
        raise urllib.error.HTTPError("u", code, "err", {}, None)
    return f


class RouterTests(unittest.TestCase):
    def test_gemini_primary(self):
        r = ab.Router([("gemini", ok(CALC)), ("groq", ok(CALC))])
        provider, actions, _ = r.route("open calculator, 2 plus 2")
        self.assertEqual(provider, "gemini")
        self.assertEqual(actions, ["open_app:calc", "calc_seq:C2+2="])

    def test_failover_to_groq_on_429(self):
        r = ab.Router([("gemini", fail(429)), ("groq", ok(CALC))])
        self.assertEqual(r.route("2 plus 2")[0], "groq")

    def test_failover_on_bad_json(self):
        r = ab.Router([("gemini", ok("not json")), ("groq", ok(CALC))])
        self.assertEqual(r.route("2 plus 2")[0], "groq")

    def test_both_down_uses_local_rules(self):
        r = ab.Router([("gemini", fail(503)), ("groq", fail(500))])
        provider, actions, reply = r.route("Hey Alex open calculator, sum of 2 plus 2")
        self.assertEqual(provider, "local")
        self.assertEqual(actions, ["calc_seq:C2+2="])
        self.assertIn("{result}", reply)

    def test_both_down_and_no_rule_is_graceful(self):
        r = ab.Router([("gemini", fail(503)), ("groq", fail(500))])
        provider, actions, reply = r.route("compose a symphony")
        self.assertEqual((provider, actions), ("local", []))
        self.assertTrue(reply)

    def test_circuit_breaker_skips_gemini(self):
        calls = []
        def g(prompt):
            calls.append(1)
            raise TimeoutError()
        r = ab.Router([("gemini", g), ("groq", ok(CALC))])
        for _ in range(5):
            r.route("x")
        self.assertEqual(len(calls), 3)


class WindowOpTests(unittest.TestCase):
    def test_window_and_desk_ops(self):
        plan = {"actions": [{"op": "window", "do": "close", "app": "calc"},
                            {"op": "window", "do": "left"}, {"op": "desk", "to": "next"}], "reply": "ok"}
        self.assertEqual(ab.validate_plan(plan)[0], ["window:close,calc", "window:left,this", "desk:next"])
        for bad in ({"op": "window", "do": "explode", "app": "calc"}, {"op": "window", "do": "close", "app": "x"},
                    {"op": "desk", "to": "9"}):
            with self.assertRaises(ValueError):
                ab.validate_plan({"actions": [bad], "reply": "x"})

    def test_query(self):
        self.assertEqual(ab.validate_plan({"actions": [{"op": "query", "what": "cpu"}], "reply": "{result}"})[0],
                         ["query:cpu"])
        with self.assertRaises(ValueError):
            ab.validate_plan({"actions": [{"op": "query", "what": "passwords"}], "reply": "x"})

    def test_app_tab(self):
        plan = {"actions": [{"op": "app_tab", "app": "settings", "tab": "Network"}], "reply": "ok"}
        self.assertEqual(ab.validate_plan(plan)[0], ["app_tab:settings,network"])
        with self.assertRaises(ValueError):
            ab.validate_plan({"actions": [{"op": "app_tab", "app": "calc", "tab": "x"}], "reply": "x"})


class VisionTests(unittest.TestCase):
    def test_png_encoder(self):
        import struct, zlib
        png = ab.png_encode(2, 1, b"\xff\x00\x00\x00\xff\x00")
        self.assertTrue(png.startswith(b"\x89PNG\r\n\x1a\n"))
        self.assertEqual(struct.unpack(">II", png[16:24]), (2, 1))
        idat = png[png.index(b"IDAT") + 4:png.index(b"IEND") - 8]
        self.assertEqual(zlib.decompress(idat), b"\x00\xff\x00\x00\x00\xff\x00")

    def make(self, ctx="focus=calc;wins=calc*;desk=1;cpu=1;mem=9"):
        self.spoken, self.asked = [], []
        def llm(prompt):
            return '{"actions": [{"op": "look", "question": "What error is shown?"}, {"op": "open_app", "app": "calc"}], "reply": "x"}'
        b = ab.Bridge(router=ab.Router([("groq", llm)]), speak_fn=self.spoken.append,
                      screen_fn=lambda: b"PNG", vision_fn=lambda png, q: self.asked.append((png, q)) or "It says disk full.")
        b.next_body("admin", ctx)
        return b

    def test_look_is_answered_by_the_bridge_not_the_guest(self):
        b = self.make()
        b.handle_text("hmm, what does that error say and then open the calculator")
        self.assertEqual(self.asked, [(b"PNG", "What error is shown?")])
        body = b.next_body("admin")
        self.assertIn("ACT=open_app:calc", body)
        self.assertNotIn("look", body)
        self.assertIn("SAY=It says disk full.", body)

    def test_no_look_while_locked(self):
        b = self.make("focus=desktop;wins=;desk=1;cpu=1;mem=9;locked")
        b.handle_text("hmm, what does that error say and then open the calculator")
        self.assertEqual(self.asked, [])
        self.assertIn("locked", b.next_body("admin"))

    def test_no_look_before_sign_in(self):
        b = self.make()
        b.last_poll = 0  # guest stopped polling: nobody is signed in
        b.handle_text("hmm, what does that error say and then open the calculator")
        self.assertEqual(self.asked, [])
        self.assertIn("sign in", b.next_body("admin"))

    def test_fast_path_look(self):
        self.assertEqual(ab.fast_route("what's on my screen")[0], ["look:Describe what is on the screen."])


class ReminderTests(unittest.TestCase):
    def test_reminder_fires_notify_and_speaks(self):
        spoken, timers = [], []
        b = ab.Bridge(router=ab.Router([("groq", lambda p: "{}")]), speak_fn=spoken.append)
        b.start_timer = lambda secs, fn: timers.append((secs, fn))
        b.next_body("admin", "focus=desktop;wins=;desk=1;cpu=1;mem=9")
        b.handle_text("remind me in 5 minutes to check the oven")
        self.assertEqual(spoken, ["Okay, I will remind you in 5 minutes."])
        self.assertEqual(timers[0][0], 300)
        self.assertNotIn("ACT=", b.next_body("admin"))  # nothing reaches the guest yet
        timers[0][1]()
        body = b.next_body("admin")
        self.assertIn("ACT=notify:check the oven", body)
        self.assertEqual(spoken[-1], "Reminder: check the oven.")

    def test_reminder_limits(self):
        for bad in ({"minutes": 0, "text": "x"}, {"minutes": 5000, "text": "x"}, {"minutes": "5", "text": "x"},
                    {"minutes": 5, "text": ""}):
            with self.assertRaises(ValueError):
                ab.validate_plan({"actions": [{"op": "remind", **bad}], "reply": ""})
        self.assertIsNone(ab.fast_route("remind me in 2000 hours to x"))


class DictationTests(unittest.TestCase):
    def test_fast_path_keeps_original_case(self):
        self.assertEqual(ab.fast_route("Type: Meeting at 5 PM with Hamza")[0], ["type_text:Meeting at 5 PM with Hamza"])

    def test_validation(self):
        self.assertEqual(ab.validate_plan({"actions": [{"op": "type_text", "text": "hi  there"}], "reply": ""})[0],
                         ["type_text:hi there"])
        with self.assertRaises(ValueError):
            ab.validate_plan({"actions": [{"op": "type_text", "text": ""}], "reply": ""})


class CopyTests(unittest.TestCase):
    def test_fast_path(self):
        self.assertEqual(ab.fast_route("copy the calculator result")[0], ["copy_from:calc"])
        self.assertEqual(ab.fast_route("copy this", "focus=browser;wins=browser*")[0], ["copy_from:browser"])
        self.assertIsNone(ab.fast_route("copy this", "focus=settings/Network;wins=settings*"))

    def test_validation(self):
        with self.assertRaises(ValueError):
            ab.validate_plan({"actions": [{"op": "copy_from", "app": "security"}], "reply": ""})


class SecurityAlertTests(unittest.TestCase):
    def test_alert_is_spoken_and_kept_out_of_context(self):
        spoken = []
        done = threading.Event()
        b = ab.Bridge(router=ab.Router([("groq", lambda p: "{}")]), speak_fn=lambda t: (spoken.append(t), done.set()))
        b.next_body("admin", "focus=desktop;wins=;desk=1;cpu=1;mem=9;alert=login:3,fim:1,")
        done.wait(2)
        self.assertEqual(spoken, ["Security alert: 3 failed sign-in attempts and 1 protected file changed. "
                                  "Open Security Center for details."])
        self.assertNotIn("alert", b.context)

    def test_unknown_alert_is_silent(self):
        self.assertEqual(ab.security_alert_text("bogus:1,"), "")


class FastRouteTests(unittest.TestCase):
    def test_exact_commands_skip_the_llm(self):
        cases = {
            "open the calculator": ["open_app:calc"],
            "Hey Alex, please close settings.": ["window:close,settings"],
            "close this": ["window:close,this"],
            "minimise the terminal": ["window:minimize,terminal"],
            "go to the firewall tab": ["app_tab:security,firewall"],
            "open the network tab in settings": ["app_tab:settings,network"],
            "open the sync tab in task manager": ["app_tab:taskmgr,sync"],
            "go to the sync tab": ["app_tab:taskmgr,sync"],
            "next desktop": ["desk:next"],
            "lock the screen": ["lock_screen"],
        }
        for text, actions in cases.items():
            plan = ab.fast_route(text)
            self.assertIsNotNone(plan, text)
            self.assertEqual(plan[0], actions, text)
            ab.validate_plan({"actions": [], "reply": plan[1]})

    def test_ambiguous_or_compound_goes_to_llm(self):
        for text in ("network tab", "go to the network tab", "open settings and turn on dark mode",
                     "close everything", "what is open", "go to the processes tab"):
            self.assertIsNone(ab.fast_route(text), text)

    def test_focus_disambiguates_tab(self):
        self.assertEqual(ab.fast_route("go to the network tab", "focus=diag/Overview;wins=diag*")[0],
                         ["app_tab:diag,network"])
        self.assertEqual(ab.fast_route("go to the processes tab", "focus=taskmgr/Sync;wins=taskmgr*")[0],
                         ["app_tab:taskmgr,processes"])

    def test_bridge_uses_fast_path(self):
        calls = []
        b = ab.Bridge(router=ab.Router([("groq", lambda p: calls.append(p))]), speak_fn=lambda t: None)
        b.next_body("admin")
        b.handle_text("open the terminal")
        self.assertEqual(calls, [])
        self.assertIn("PROVIDER=instant", b.next_body("admin"))


class WakeTests(unittest.TestCase):
    def test_wake_phrase_variants(self):
        for heard in ("Hey Alex, open terminal", "Hey, Alexa, open terminal", "alex open terminal"):
            m = ab.WAKE.match(heard)
            self.assertTrue(m, heard)
            self.assertEqual(heard[m.end():], "open terminal")
        self.assertIsNone(ab.WAKE.match("Alexander opened it"))

    def test_find_wake_after_greeting(self):
        self.assertEqual(ab.find_wake("Hello, hey Alex."), "")
        self.assertEqual(ab.find_wake("Hey Alexa, open the terminal"), "open the terminal")
        self.assertIsNone(ab.find_wake("how is the operating system going"))
        self.assertIsNone(ab.find_wake("I was talking to my friend about Alex yesterday"))


class ValidationTests(unittest.TestCase):
    def test_rejects_unknown_op(self):
        with self.assertRaises(ValueError):
            ab.validate_plan({"actions": [{"op": "format_disk"}], "reply": "ok"})

    def test_rejects_bad_calc_keys(self):
        with self.assertRaises(ValueError):
            ab.validate_plan({"actions": [{"op": "calc_seq", "keys": "2+2;rm"}]})

    def test_rejects_https_and_path_escape(self):
        with self.assertRaises(ValueError):
            ab.validate_plan({"actions": [{"op": "browser_open", "url": "https://x.com"}]})
        with self.assertRaises(ValueError):
            ab.validate_plan({"actions": [{"op": "mypc_open", "dir": "../system"}]})

    def test_settings_encoding(self):
        actions, _ = ab.validate_plan({"actions": [{"op": "settings_display", "dark": 1, "wallpaper": 3,
                                                    "accent": "orange"}]})
        self.assertEqual(actions, ["settings_display:dark=1,wallpaper=3,accent=orange"])

    def test_local_rules(self):
        for text, expect in [("lock my screen", "lock_screen"), ("take a screenshot", "screenshot"),
                             ("switch to dark mode", "settings_display:dark=1"),
                             ("what is my ip address", "sys_status"), ("open the terminal", "open_app:terminal"),
                             ("twelve times three", "calc_seq:C12*3=")]:
            self.assertEqual(ab.validate_plan(ab.local_route(text))[0], [expect], text)


class BridgeTests(unittest.TestCase):
    def setUp(self):
        self.spoken = []
        os.environ.pop("ALEX_USER_NAME", None)
        self.b = ab.Bridge(router=ab.Router([("gemini", ok(CALC))]), speak_fn=self.spoken.append)

    def test_queue_wire_format_and_ack_speech(self):
        self.assertIn("NONE", self.b.next_body("akif"))
        self.b.handle_text("Hey Alex, open calculator and add 2 plus 2")
        body = self.b.next_body("akif")
        self.assertIn("ID=1\nPROVIDER=gemini\nHEARD=open calculator and add 2 plus 2\n", body)
        self.assertIn("ACT=open_app:calc\nACT=calc_seq:C2+2=\nSAY=Akif, 2 + 2 is equal to {result}.\n", body)
        self.b.ack(1, True, "4")
        self.assertEqual(self.spoken, ["Akif, 2 + 2 is equal to 4."])

    def test_locked_ack_explains(self):
        self.b.next_body("admin", "focus=desktop;wins=;desk=1;cpu=1;mem=9;locked")  # locked guest polling
        self.b.handle_text("open calculator")
        self.b.next_body("admin")
        self.b.ack(1, False, "locked")
        self.assertIn("locked", self.spoken[0])


    def test_screen_context_reaches_the_llm(self):
        seen = []
        def llm(prompt):
            seen.append(prompt)
            return '{"actions": [{"op": "window", "do": "close", "app": "this"}], "reply": "Closed."}'
        b = ab.Bridge(router=ab.Router([("groq", llm)]), speak_fn=self.spoken.append)
        b.next_body("admin", "focus=calc;wins=calc*;desk=1;cpu=3;mem=20")
        b.handle_text("get rid of this window for me")
        self.assertIn("Screen: focus=calc;wins=calc*", seen[0])
        self.assertIn("User: get rid of this window for me", seen[0])
        self.assertIn("ACT=window:close,this", b.next_body("admin"))

    def test_query_result_is_phrased_by_the_llm(self):
        calls = []
        def llm(prompt, system=ab.SYSTEM_PROMPT, as_json=True):
            calls.append((prompt, as_json))
            if as_json:
                return '{"actions": [{"op": "query", "what": "cpu"}], "reply": "{result}"}'
            return "<think>hmm</think>The CPU is **18%** busy, mostly the desktop."
        b = ab.Bridge(router=ab.Router([("groq", llm)]), speak_fn=self.spoken.append)
        b.next_body("admin")
        b.handle_text("how busy is the cpu")
        b.next_body("admin")
        b.ack(1, True, "CPU 18% busy; busiest: desktop 12%")
        self.assertEqual(self.spoken, ["The CPU is 18% busy, mostly the desktop."])
        self.assertIn("Data: CPU 18% busy", calls[1][0])
        self.assertFalse(calls[1][1])

    def test_query_falls_back_to_template(self):
        def llm(prompt, system=ab.SYSTEM_PROMPT, as_json=True):
            if as_json:
                return '{"actions": [{"op": "query", "what": "mem"}], "reply": "Memory: {result}"}'
            raise TimeoutError()
        b = ab.Bridge(router=ab.Router([("groq", llm)]), speak_fn=self.spoken.append)
        b.next_body("admin")
        b.handle_text("memory?")
        b.next_body("admin")
        b.ack(1, True, "RAM 30% used")
        self.assertEqual(self.spoken, ["Memory: RAM 30% used"])

    def test_follow_up_sees_recent_turns(self):
        seen = []
        def llm(prompt):
            seen.append(prompt)
            return '{"actions": [{"op": "app_tab", "app": "settings", "tab": "network"}], "reply": "Done."}'
        b = ab.Bridge(router=ab.Router([("groq", llm)]), speak_fn=self.spoken.append)
        b.next_body("admin")
        b.handle_text("I need to change some settings")
        b.handle_text("now the network one")
        self.assertIn("Earlier: I need to change some settings -> app_tab:settings,network", seen[1])
        for i in range(10):
            b.handle_text(f"request {i}")
        self.assertEqual(len(b.history), 6)

    def test_question_is_spoken_at_once_not_twice(self):
        b = ab.Bridge(router=ab.Router([("groq", ok('{"actions": [], "reply": "Fine, {user}."}'))]),
                      speak_fn=self.spoken.append)
        b.handle_text("how are you")
        self.assertEqual(self.spoken, ["Fine, Admin."])
        b.next_body("admin")
        b.ack(1, True, "")
        self.assertEqual(self.spoken, ["Fine, Admin."])

    def test_action_reply_spoken_early_failure_still_spoken(self):
        b = ab.Bridge(router=ab.Router([("groq", ok('{"actions": [{"op": "query", "what": "cpu"}], "reply": "Checking."}'))]),
                      speak_fn=self.spoken.append)
        b.next_body("admin")
        b.handle_text("check the cpu now")
        self.assertEqual(self.spoken, ["Checking."])  # before the guest acted
        b.next_body("admin")
        b.ack(1, False, "unknown query")
        self.assertEqual(self.spoken[1], "I could not do that: unknown query.")

    def test_offline_guest_is_reported(self):
        self.b.handle_text("open calculator")
        self.assertIn("not connected", self.spoken[0])


class EnvTests(unittest.TestCase):
    def test_env_file_beats_stale_environment(self):
        import tempfile
        with tempfile.NamedTemporaryFile("w", suffix=".env", delete=False) as f:
            f.write("ALEX_TEST_KEY=new\n")
        os.environ["ALEX_TEST_KEY"] = "old"
        try:
            self.assertEqual(ab.load_env(f.name), ["ALEX_TEST_KEY"])
            self.assertEqual(os.environ["ALEX_TEST_KEY"], "new")
        finally:
            os.environ.pop("ALEX_TEST_KEY", None)
            os.unlink(f.name)


class WebGatewayTests(unittest.TestCase):
    def test_rejects_private_hosts_and_bad_schemes(self):
        self.assertIn("Bad URL", ab.fetch_web_page("file:///etc/passwd"))
        self.assertIn("Blocked", ab.fetch_web_page("http://127.0.0.1:8765/status"))
        self.assertIn("Blocked", ab.fetch_web_page("http://192.168.1.1/"))
        self.assertFalse(ab._is_public_host("127.0.0.1"))
        self.assertFalse(ab._is_public_host("10.0.2.2"))
        self.assertTrue(ab._is_public_host("93.184.216.34"))

    def test_redirects_are_rechecked_and_the_checked_address_is_used(self):
        import http.server
        from unittest import mock

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                if self.path == "/away":  # a public page that bounces to the host's own network
                    self.send_response(302)
                    self.send_header("Location", "http://router.test/admin")
                    self.end_headers()
                    return
                self.send_response(200)
                self.send_header("Content-Type", "text/html")
                self.end_headers()
                self.wfile.write(b"<title>Pinned</title><p>hello</p>")

            def log_message(self, *a):
                pass

        srv = http.server.HTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        port = srv.server_address[1]
        # public.test does not exist in DNS: the fetch only works by connecting to the checked address.
        fake = {"public.test": "127.0.0.1"}.get
        try:
            with mock.patch.object(ab, "_public_ip", fake):
                self.assertIn("TITLE=Pinned", ab.fetch_web_page(f"http://public.test:{port}/"))
                self.assertIn("Blocked", ab.fetch_web_page(f"http://public.test:{port}/away"))
        finally:
            srv.shutdown()


if __name__ == "__main__":
    unittest.main(verbosity=2)
