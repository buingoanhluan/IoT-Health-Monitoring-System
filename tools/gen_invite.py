import os
import secrets
import firebase_admin
from firebase_admin import credentials, db
import string
from datetime import datetime

# ── Kết nối Firebase ──────────────────────────────────────────
if os.environ.get("HEALTH_MONITOR_DEMO") != "1":
    raise RuntimeError("Use a dedicated test Firebase project only; set HEALTH_MONITOR_DEMO=1 to opt in.")

cred = credentials.Certificate(os.environ["GOOGLE_APPLICATION_CREDENTIALS"])
if not firebase_admin._apps:
    firebase_admin.initialize_app(cred, {
        "databaseURL": os.environ["FIREBASE_DATABASE_URL"]
    })

# ── Tạo code ngẫu nhiên 6 ký tự ──────────────────────────────
def gen_code(length=6):
    chars = string.ascii_uppercase + string.digits
    return ''.join(secrets.choice(chars) for _ in range(length))

# ── Kiểm tra code chưa tồn tại trên Firebase ─────────────────
def is_unique(code):
    snap = db.reference('invite_codes') \
             .order_by_child('code') \
             .equal_to(code) \
             .get()
    return not snap

# ── Tạo và lưu code lên Firebase ─────────────────────────────
def create_code():
    code = gen_code()
    while not is_unique(code):
        code = gen_code()

    db.reference('invite_codes').push({
        'code':      code,
        'used':      False,
        'createdAt': datetime.now().isoformat()
    })
    return code

# ── Main ──────────────────────────────────────────────────────
print("=" * 40)
print("   CÔNG CỤ TẠO INVITE CODE")
print("=" * 40)

try:
    n = int(input("Tạo bao nhiêu code? (VD: 3): ").strip())
except ValueError:
    n = 1

print()
codes = []
for i in range(n):
    code = create_code()
    codes.append(code)
    print(f"  ✅ Code {i+1}: {code}")

print()
print("=" * 40)
print(f"Đã tạo {n} invite code và lưu lên Firebase.")
print("Gửi các code này cho từng gia đình để đăng ký.")
print("=" * 40)
