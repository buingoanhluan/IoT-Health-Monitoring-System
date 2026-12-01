#include <Arduino.h>
#include <Wire.h>
#include "RTClib.h"

RTC_DS3231 rtc;

void setup() {
    Serial.begin(115200);

    // Khởi tạo I2C cho ESP32 (SDA: 21, SCL: 22)
    if (!Wire.begin(21, 22)) {
        Serial.println("Lỗi khởi tạo I2C!");
    }

    if (!rtc.begin()) {
        Serial.println("Không tìm thấy module DS3231!");
        Serial.flush();
        while (1) delay(10);
    }

    // --- PHẦN NẠP GIỜ ---
    // Dòng này sẽ lấy thời gian từ máy tính lúc ông Build code để nạp vào RTC
    Serial.println("Đang cập nhật thời gian từ PC...");
   rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
    
    // Nếu muốn nạp thủ công (Năm, Tháng, Ngày, Giờ, Phút, Giây)
    // rtc.adjust(DateTime(year, month, day, hour, minute, second));

    if (rtc.lostPower()) {
        Serial.println("RTC bị mất nguồn, đang đặt lại thời gian!");
    }
    
    Serial.println("Nạp giờ thành công!");
}

void loop() {
    DateTime now = rtc.now();

    // Dùng Serial.printf cho nó chuyên nghiệp giống ESP32 style
    Serial.printf("Thời gian hiện tại: %02d/%02d/%04d - %02d:%02d:%02d\n", 
                  now.day(), now.month(), now.year(), 
                  now.hour(), now.minute(), now.second());

    delay(1000);
}
