# Local setup (Windows / PowerShell)

Use a new test Firebase project, a restricted demo MQTT broker and synthetic records. Do not use the credentials from the original archive. Read [security notes](SECURITY.md).

## 1. Firmware

Open `firmware/` in VS Code + PlatformIO. Copy `include/secrets.example.h` to `include/secrets.h` and fill in Wi-Fi and MQTT values. Use an MQTT TLS URI (port 8883), and matching broker/topic settings in the web app. Build, upload and monitor at 115200 baud. The PlatformIO/CMake/sdkconfig files are reused from the earlier supplied ESP-IDF project because the final archive only includes `main.cpp`; the final C++ source is authoritative. The RTC setup utility in `tools/rtc_setup/` is also retained from the earlier archive and is a separate Arduino project.

## 2. Web dashboard

Copy `web/js/config.example.js` to `web/js/config.local.js`; enter the test Firebase Web app configuration and a restricted MQTT WSS endpoint (typically port 8884 for HiveMQ Cloud) plus credentials. Enable Email/Password authentication in Firebase and configure rules before use. Browser credentials are visible to the browser, even in ignored local files. Do not deploy this demo publicly with secrets. From the repository root, for the UI without chat:

```powershell
py -m http.server 8000 --bind 127.0.0.1 --directory web
```

Open `http://127.0.0.1:8000`. The landing page redirects to login. Create a test invite code as described below. This static server does not support AI chat; use the local chat proxy instead if desired.

## 3. Python environment and AI analyzer

From the repository root:

```powershell
py -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r ai/requirements.txt -r tools/requirements.txt
$env:HEALTH_MONITOR_DEMO = "1"
$env:GROQ_API_KEY = "YOUR_NEW_GROQ_KEY"
$env:FIREBASE_DATABASE_URL = "https://YOUR_TEST_DATABASE_URL"
$env:GOOGLE_APPLICATION_CREDENTIALS = "D:\private\new-test-service-account.json"
.\.venv\Scripts\python.exe ai/ai_analyzer.py
```

Set real replacement values only in your local shell, not in tracked files. The Firebase credential JSON should remain outside the repository. The analyzer listens for `trigger_analysis` and writes alerts under `patients/{patient_id}/alerts`. Saving a measurement through the web dashboard sets the trigger. Use a dedicated test account and synthetic profile/history only. Model availability and cloud access have not been re-tested.

## 4. Local chat (optional)

In another terminal with `HEALTH_MONITOR_DEMO=1` and `GROQ_API_KEY` set, run:

```powershell
.\.venv\Scripts\python.exe ai/chat_server.py
```

Stop the static server first if it is running on port 8000. Open `http://127.0.0.1:8000` (not localhost). The dashboard sends chat requests to this local proxy; the server holds the Groq key. No public hosting is supported by this proxy.

## 5. Tools

With the Firebase environment variables set as above, `python tools/gen_invite.py` creates registration invite codes in the test database. The simulator `python tools/fake_mqtt.py` generates synthetic readings every 5 seconds; it needs `HEALTH_MONITOR_DEMO=1`, `MQTT_BROKER` (hostname only), `MQTT_USERNAME`, `MQTT_PASSWORD` in the local environment. Both use the dedicated test environment only. The simulator includes packet IDs for the current ACK protocol; it is not a replacement for hardware latency measurement.
