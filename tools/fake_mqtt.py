import os
import paho.mqtt.client as mqtt
import json
import random
import time
import ssl

# =========================
# CONFIG MQTT (GIỐNG WEB)
# =========================
if os.environ.get("HEALTH_MONITOR_DEMO") != "1":
    raise RuntimeError("Use a dedicated demo broker only; set HEALTH_MONITOR_DEMO=1 to opt in.")

BROKER = os.environ["MQTT_BROKER"]
PORT = 8883  
TOPIC = "health/device01/data"

USERNAME = os.environ["MQTT_USERNAME"]
PASSWORD = os.environ["MQTT_PASSWORD"]

# =========================
# CONNECT MQTT
# =========================
client = mqtt.Client(
    client_id="fake_device",
    callback_api_version=mqtt.CallbackAPIVersion.VERSION1
)

client.tls_set(tls_version=ssl.PROTOCOL_TLS)
client.username_pw_set(USERNAME, PASSWORD)
client.connect(BROKER, PORT, 60)
client.loop_start()

print("🚀 Fake MQTT started...")

# =========================
# LOOP GỬI DATA MỖI 5 GIÂY
# =========================
packet_id = 0
while True:
    packet_id += 1
    data = {
        "packet_id": packet_id,
        "patientId": "BN001",
        "heart_rate": random.randint(70, 120),
        "spo2": random.randint(88,89),
        "temperature": round(random.uniform(36.2, 39.0), 1),
        "time": time.strftime("%H:%M:%S")
    }

    payload = json.dumps(data)

    client.publish(TOPIC, payload)

    print("📤 Sent:", payload)

    time.sleep(5)
