# IoT-Based Remote Health Monitoring & Alert System

**ESP32 · ESP-IDF · FreeRTOS · PPG · MQTT/TLS · Firebase · Python · Groq LLM**

A group capstone prototype for acquiring optical pulse signals, estimating heart rate and SpO₂, measuring temperature, transmitting results over MQTT, and visualizing recorded measurements with a browser dashboard and event-driven AI analysis. Developed for the IoT practice course, Group 05 (ITFL416064), academic year 2025–2026.

![Physical prototype](docs/prototype/result.png)

## Architecture

```mermaid
flowchart LR
    PPG[MAX30102 Red / IR] -->|I2C| ESP[ESP32 / FreeRTOS]
    TEMP[DS18B20] -->|1-Wire| ESP
    RTC[DS3231] -->|I2C| ESP
    ESP --> LCD[LCD1602]
    ESP -->|MQTT TLS / JSON| MQ[MQTT broker]
    MQ -->|WSS| WEB[Web dashboard]
    WEB -->|packet_id ACK| MQ
    MQ --> ESP
    WEB -->|save measurement and trigger| DB[(Firebase RTDB)]
    DB -->|trigger_analysis| AI[Python AI analyzer]
    AI <-->|Groq API| LLM[Llama 3.3 70B]
    AI -->|alerts| DB
    DB --> WEB
    WEB <-->|Optional local chat proxy| CHAT[Python chat server]
    CHAT --> LLM
```

## Embedded firmware

| Component | Interface / purpose |
|---|---|
| ESP32 | Embedded processing and Wi-Fi |
| MAX30102 | I2C optical PPG acquisition, red/IR FIFO |
| DS18B20 | 1-Wire digital temperature sensing |
| DS3231 | I2C real-time clock |
| LCD1602 | I2C local measurement display |

- Four FreeRTOS tasks: PPG processing (priority 5), temperature/RTC (3), display (2), MQTT publication (1).
- Register-level sensor interfacing, digital filtering, peak detection and empirical AC/DC ratio-based SpO₂ estimation.
- 10-second measurement sequence, local display and offline measurement support.
- MQTT over TLS, packet identifiers and ACK-based RTT/2 estimation.

[Hardware pin assignment](hardware/pinout.md) · [Report block diagram](docs/architecture/report-block-diagram.png)

| Startup | Measurement |
|---|---|
| ![Startup](docs/prototype/startup.png) | ![Measurement](docs/prototype/measurement.png) |

## Web and AI

![Original web login screen](docs/screenshots/landing-page.png)

The supplied web frontend includes login/registration, patient profiles, live MQTT reception, Firebase history, charts, measurement saving and AI alerts. When a measurement is saved, the frontend sets `/trigger_analysis` to pending. The Python analyzer reads the profile and up to 10 most recent measurements, calculates mean/min/max, applies rule-based classifications, calls Groq using `llama-3.3-70b-versatile`, parses `advice` and `risk_score`, applies a heuristic override and writes an alert to Firebase. The chat UI uses the optional local Python proxy in this portfolio version; no Groq key is shipped to browsers.

This is LLM-assisted analysis, **not** a locally trained LSTM or Isolation Forest implementation. The final report includes some descriptions of those methods and notification delivery, but no corresponding training scripts, weights or Telegram/FCM implementation were supplied. AI scores and thresholds are not clinically validated.

## Reported results

| Metric | Result |
|---|---:|
| Latency trials | 10 |
| Mean estimated one-way latency (RTT/2) | 465.687 ms |
| Min / max | 347.499 / 713.028 ms |
| ≤500 ms | 7/10 |
| <1 second | 10/10 |
| Packet loss | 0% reported over 3 test runs |

![Measured latency from course report](docs/test_results/latency_rtt.png)

These are historical results from the 133-page final report, not a new run. RTT/2 assumes symmetric delays. The report does not specify the total number of packets in the loss tests. See [results and CSV](docs/test_results/README.md) and [selected report pages](docs/report/selected-report-pages.pdf).

## Repository layout

```text
firmware/        Final ESP-IDF source + PlatformIO build configuration
web/             Final HTML/CSS/JavaScript frontend
ai/              Firebase-triggered analyzer and optional local chat proxy
tools/           MQTT synthetic publisher, invite code generator, RTC utility
hardware/        Pin mapping derived from firmware
docs/            Architecture, prototype photos, report excerpts, test data
```

## Getting started

Read [local setup](docs/SETUP.md) and [security notes](docs/SECURITY.md) before building. Credentials are not included. Use a dedicated test broker/database and synthetic profiles only. AI and tools need Python dependencies and environment variables; firmware requires `secrets.h`; the web requires `config.local.js`. The project was reorganized for a portfolio; compilation, hardware operation and cloud integration have not been revalidated.

## Team & individual contribution

Group members: Võ Gia Triết, Phan Ngọc Như Quỳnh, Phạm Ngọc Quý, Bùi Ngô Anh Luân, Nguyễn Nhựt Thành. Supervisor: Trịnh Quốc Thanh. Individual contribution of **Bùi Ngô Anh Luân** (as documented in the final report assignment table): ESP32 programming, schematic design and sensor pin assignment. Web and AI were team contributions. The original CAD schematic is not included in the supplied final archive.

## Documentation

[Report index](docs/report/README.md) · [Selected report pages](docs/report/selected-report-pages.pdf) · [Experimental results](docs/test_results/README.md). Full report, manuscript and Visio poster are retained in a separate local reference archive for privacy and team approval. No open-source license is asserted without the team's permission.

## Disclaimer

Educational prototype only. Not a validated medical device, diagnostic tool or production patient-data system. Use synthetic data for demonstrations.
