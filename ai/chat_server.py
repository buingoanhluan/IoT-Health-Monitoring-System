"""Serve the dashboard and proxy its chat requests to Groq (local synthetic-data demo only)."""
import json
import os
from pathlib import Path
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from groq import Groq

HOST, PORT = "127.0.0.1", 8000
WEB = Path(__file__).resolve().parents[1] / "web"
MODEL = "llama-3.3-70b-versatile"

class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(WEB), **kwargs)

    def reply(self, status, payload):
        body = json.dumps(payload, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        if self.path != "/api/chat":
            return self.reply(404, {"error": "Not found"})
        if self.headers.get("Origin") != f"http://{HOST}:{PORT}" or self.headers.get("Host") != f"{HOST}:{PORT}":
            return self.reply(403, {"error": "Local same-origin requests only"})
        try:
            size = int(self.headers.get("Content-Length", "0"))
            if not 0 < size <= 200_000 or self.headers.get_content_type() != "application/json":
                return self.reply(400, {"error": "Invalid request"})
            messages = json.loads(self.rfile.read(size))["messages"]
            if not isinstance(messages, list) or not 0 < len(messages) <= 42 or any(not isinstance(m, dict) or m.get("role") not in ("system", "user", "assistant") or not isinstance(m.get("content"), str) for m in messages):
                return self.reply(400, {"error": "Invalid messages"})
            result = client.chat.completions.create(model=MODEL, messages=messages, temperature=0.4, max_tokens=600)
            return self.reply(200, {"choices": [{"message": {"content": result.choices[0].message.content}}]})
        except Exception:
            return self.reply(502, {"error": "Chat service unavailable"})

if __name__ == "__main__":
    if os.environ.get("HEALTH_MONITOR_DEMO") != "1":
        raise RuntimeError("Synthetic data only. Set HEALTH_MONITOR_DEMO=1 to opt in.")
    client = Groq(api_key=os.environ["GROQ_API_KEY"])
    print(f"Local demo: http://{HOST}:{PORT}")
    ThreadingHTTPServer((HOST, PORT), Handler).serve_forever()
