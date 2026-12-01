#include "secrets.h"
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdlib.h>
#include <time.h>
#include <sys/time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/event_groups.h"
#include "esp_system.h"
#include "esp_log.h"
#include "driver/i2c.h"
#include "driver/gpio.h"
#include "rom/ets_sys.h"

// Thư viện cho WiFi & MQTT
#include "nvs_flash.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "mqtt_client.h"
#include "esp_crt_bundle.h"
#include "esp_timer.h"

// ============================================================================
// CẤU HÌNH PHẦN CỨNG
// ============================================================================
#define I2C_PORT_NUM      I2C_NUM_0
#define I2C_SDA_IO        21   
#define I2C_SCL_IO        22   
#define I2C_FREQ_HZ       100000

#define I2C_ADDR_MAX30102 0x57
#define I2C_ADDR_DS3231   0x68
#define I2C_ADDR_LCD      0x27

#define DS18B20_PIN       GPIO_NUM_4

// ============================================================================
// CẤU HÌNH WIFI & MQTT 
// ============================================================================






#define MQTT_TOPIC_PUB      "health/device01/data"
#define MQTT_TOPIC_ACK      "health/device01/ack"

// Thời gian tối đa chờ WiFi khi mới khởi động.
// Hết thời gian này, thiết bị vẫn chuyển sang chế độ đo ngoại tuyến.
#define WIFI_STARTUP_TIMEOUT_MS 10000

static const char *TAG = "HEALTH_MONITOR";
esp_mqtt_client_handle_t mqtt_client = NULL;
volatile bool is_wifi_connected = false;
volatile bool is_mqtt_connected = false;

// Biến phục vụ đo độ trễ ESP32 -> Web theo phương pháp RTT/2.
// Chỉ dùng đồng hồ nội bộ của ESP32 nên không cần đồng bộ NTP.
static uint32_t g_packet_id = 0;
static volatile uint32_t g_pending_packet_id = 0;
static volatile int64_t g_packet_send_time_us = 0;
static portMUX_TYPE delay_mux = portMUX_INITIALIZER_UNLOCKED;

// ============================================================================
// BIẾN TOÀN CỤC
// ============================================================================
float g_heartrate = 0.0;
float g_pctspo2 = 0.0;
bool g_finger_on_sensor = false;
float g_temperature = 0.0;
uint8_t g_hour = 0, g_minute = 0, g_second = 0;

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
SemaphoreHandle_t i2c_mutex;

// --- CÁC BIẾN CHO LOGIC ĐO ĐẾM NGƯỢC ---
int measure_countdown = 10;     // Đếm ngược 10 giây
float sum_hr = 0, sum_spo2 = 0; // Biến cộng dồn để tính trung bình
int sample_count = 0;           // Đếm số lần lấy mẫu thành công
bool measurement_done = false;  // Cờ báo hiệu đã đo xong
volatile bool trigger_mqtt = false; // Cờ ra lệnh cho MQTT gửi data
float final_hr = 0, final_spo2 = 0; // Lưu kết quả chốt cuối cùng


// ============================================================================
// HÀM I2C CHUNG
// ============================================================================
void i2c_write_byte_common(uint8_t addr, uint8_t reg, uint8_t data) {
    xSemaphoreTake(i2c_mutex, portMAX_DELAY);

    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (addr << 1) | I2C_MASTER_WRITE, true);
    if (reg != 0xFF) i2c_master_write_byte(cmd, reg, true);
    i2c_master_write_byte(cmd, data, true);
    i2c_master_stop(cmd);
    i2c_master_cmd_begin(I2C_PORT_NUM, cmd, pdMS_TO_TICKS(50));
    i2c_cmd_link_delete(cmd);

    xSemaphoreGive(i2c_mutex);
}

// ============================================================================
// LCD 16x2 I2C
// ============================================================================
void lcd_send_nibble(uint8_t nibble, uint8_t rs) {
    uint8_t data = (nibble & 0xF0) | rs | 0x08;
    i2c_write_byte_common(I2C_ADDR_LCD, 0xFF, data | 0x04);
    ets_delay_us(2000);
    i2c_write_byte_common(I2C_ADDR_LCD, 0xFF, data & ~0x04);
    ets_delay_us(2000);
}

void lcd_send_byte(uint8_t byte, uint8_t rs) {
    lcd_send_nibble(byte & 0xF0, rs);
    lcd_send_nibble((byte << 4) & 0xF0, rs);
}

void lcd_init() {
    vTaskDelay(pdMS_TO_TICKS(50));
    lcd_send_nibble(0x30, 0); vTaskDelay(pdMS_TO_TICKS(5));
    lcd_send_nibble(0x30, 0); vTaskDelay(pdMS_TO_TICKS(1));
    lcd_send_nibble(0x30, 0); ets_delay_us(2000);
    lcd_send_nibble(0x20, 0); ets_delay_us(2000);
    lcd_send_byte(0x28, 0); 
    lcd_send_byte(0x0C, 0); 
    lcd_send_byte(0x01, 0);
    vTaskDelay(pdMS_TO_TICKS(2));
}

void lcd_set_cursor(uint8_t col, uint8_t row) {
    uint8_t row_offsets[] = { 0x00, 0x40 };
    lcd_send_byte(0x80 | (col + row_offsets[row]), 0);
}

void lcd_print(const char* str) {
    char buf[17];
    snprintf(buf, sizeof(buf), "%-16s", str);
    for(int i=0;i<16;i++) lcd_send_byte(buf[i],1);
}

// ============================================================================
// RTC DS3231
// ============================================================================
uint8_t bcd2dec(uint8_t val) { return ((val / 16 * 10) + (val % 16)); }

void ds3231_read_time() {
    xSemaphoreTake(i2c_mutex, portMAX_DELAY);

    uint8_t data[3];
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (I2C_ADDR_DS3231<<1)|I2C_MASTER_WRITE,true);
    i2c_master_write_byte(cmd, 0x00,true);
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (I2C_ADDR_DS3231<<1)|I2C_MASTER_READ,true);
    i2c_master_read(cmd, data,3,I2C_MASTER_LAST_NACK);
    i2c_master_stop(cmd);
    i2c_master_cmd_begin(I2C_PORT_NUM,cmd,pdMS_TO_TICKS(50));
    i2c_cmd_link_delete(cmd);

    xSemaphoreGive(i2c_mutex);

    g_second = bcd2dec(data[0]);
    g_minute = bcd2dec(data[1]);
    g_hour = bcd2dec(data[2]);
}

// ============================================================================
// DS18B20 1-Wire
// ============================================================================
bool ds18b20_reset() {
    gpio_set_direction(DS18B20_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level(DS18B20_PIN, 0);
    ets_delay_us(480);
    gpio_set_direction(DS18B20_PIN, GPIO_MODE_INPUT);
    ets_delay_us(70);
    int b = gpio_get_level(DS18B20_PIN);
    ets_delay_us(410);
    return b == 0;
}

void ds18b20_write_bit(int b) {
    gpio_set_direction(DS18B20_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level(DS18B20_PIN,0);
    ets_delay_us(b?10:60);
    gpio_set_direction(DS18B20_PIN,GPIO_MODE_INPUT);
    ets_delay_us(b?50:10);
}

int ds18b20_read_bit() {
    gpio_set_direction(DS18B20_PIN,GPIO_MODE_OUTPUT);
    gpio_set_level(DS18B20_PIN,0);
    ets_delay_us(2);
    gpio_set_direction(DS18B20_PIN,GPIO_MODE_INPUT);
    ets_delay_us(10);
    int b = gpio_get_level(DS18B20_PIN);
    ets_delay_us(50);
    return b;
}

void ds18b20_write_byte(uint8_t data) {
    for(int i=0;i<8;i++){
        ds18b20_write_bit(data & 1);
        data >>=1;
    }
}

uint8_t ds18b20_read_byte() {
    uint8_t data=0;
    for(int i=0;i<8;i++){
        if(ds18b20_read_bit()) data|=1<<i;
    }
    return data;
}

// ============================================================================
// MAX30102 CLASS
// ============================================================================
class MAX30102{
private:
    uint8_t _addr;
    void write_reg(uint8_t reg,uint8_t data){ i2c_write_byte_common(_addr,reg,data);}
    void read_reg(uint8_t reg,uint8_t* data,int len){
        if(len==0) return;
        xSemaphoreTake(i2c_mutex,portMAX_DELAY);
        i2c_cmd_handle_t cmd=i2c_cmd_link_create();
        i2c_master_start(cmd);
        i2c_master_write_byte(cmd,(_addr<<1)|I2C_MASTER_WRITE,true);
        i2c_master_write_byte(cmd,reg,true);
        i2c_master_start(cmd);
        i2c_master_write_byte(cmd,(_addr<<1)|I2C_MASTER_READ,true);
        i2c_master_read(cmd,data,len,I2C_MASTER_LAST_NACK);
        i2c_master_stop(cmd);
        i2c_master_cmd_begin(I2C_PORT_NUM,cmd,pdMS_TO_TICKS(50));
        i2c_cmd_link_delete(cmd);
        xSemaphoreGive(i2c_mutex);
    }
public:
    MAX30102(uint8_t address=I2C_ADDR_MAX30102):_addr(address){}
    void init(){
        write_reg(0x08,(0x2<<5));
        write_reg(0x09,0x03);
        write_reg(0x0a,(0x3<<5)+(0x3<<2)+0x3);
        write_reg(0x0c,0x50);
        write_reg(0x0d,0x50);
    }
    void read_fifo_ptrs(uint8_t* wptr,uint8_t* rptr){
        read_reg(0x04,wptr,1);
        read_reg(0x06,rptr,1);
    }
    void read_data(uint8_t* regdata,int samp){ read_reg(0x07,regdata,6*samp);}
};

MAX30102 sensor;

// ============================================================================
// WIFI & MQTT HANDLERS
// ============================================================================
static void wifi_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        is_wifi_connected = false;
        esp_wifi_connect();
        ESP_LOGW(TAG, "Mất kết nối WiFi, đang thử lại...");
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
        ESP_LOGI(TAG, "Đã lấy được IP: " IPSTR, IP2STR(&event->ip_info.ip));
        is_wifi_connected = true;
    }
}

static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data) {
    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
        case MQTT_EVENT_CONNECTED: {
            is_mqtt_connected = true;
            ESP_LOGI(TAG, "Đã kết nối tới MQTT Broker thành công!");

            int msg_id = esp_mqtt_client_subscribe(
                mqtt_client,
                MQTT_TOPIC_ACK,
                1
            );

            if (msg_id >= 0) {
                ESP_LOGI(TAG, "Đang lắng nghe ACK tại topic: %s", MQTT_TOPIC_ACK);
            } else {
                ESP_LOGE(TAG, "Không đăng ký được topic ACK.");
            }
            break;
        }

        case MQTT_EVENT_DATA: {
            const size_t ack_topic_len = strlen(MQTT_TOPIC_ACK);
            const bool is_ack_topic =
                event != NULL &&
                event->topic != NULL &&
                event->topic_len == (int)ack_topic_len &&
                strncmp(event->topic, MQTT_TOPIC_ACK, ack_topic_len) == 0;

            if (!is_ack_topic || event->data == NULL || event->data_len <= 0) {
                break;
            }

            char ack_buffer[32];
            int copy_len = event->data_len;
            if (copy_len >= (int)sizeof(ack_buffer)) {
                copy_len = sizeof(ack_buffer) - 1;
            }

            memcpy(ack_buffer, event->data, copy_len);
            ack_buffer[copy_len] = '\0';

            const uint32_t ack_packet_id = (uint32_t)strtoul(ack_buffer, NULL, 10);
            const int64_t ack_received_time_us = esp_timer_get_time();

            uint32_t pending_packet_id = 0;
            int64_t send_time_us = 0;

            portENTER_CRITICAL(&delay_mux);
            pending_packet_id = g_pending_packet_id;
            send_time_us = g_packet_send_time_us;

            if (ack_packet_id == pending_packet_id && send_time_us > 0) {
                g_pending_packet_id = 0;
                g_packet_send_time_us = 0;
            }
            portEXIT_CRITICAL(&delay_mux);

            if (ack_packet_id == pending_packet_id && send_time_us > 0) {
                const int64_t rtt_us = ack_received_time_us - send_time_us;

                if (rtt_us >= 0) {
                    const int64_t one_way_delay_us = rtt_us / 2;
                    ESP_LOGI(
                        "DELAY",
                        "ESP32->Web: %" PRId64 " us (%.3f ms)",
                        one_way_delay_us,
                        one_way_delay_us / 1000.0
                    );
                }
            }
            break;
        }

        case MQTT_EVENT_DISCONNECTED:
            is_mqtt_connected = false;
            ESP_LOGW(TAG, "Đã ngắt kết nối MQTT Broker, hệ thống vẫn tiếp tục đo.");
            break;

        case MQTT_EVENT_ERROR:
            is_mqtt_connected = false;
            ESP_LOGE(TAG, "Lỗi kết nối MQTT, hệ thống vẫn tiếp tục đo.");
            break;

        default:
            break;
    }
}

void wifi_init(void) {
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    wifi_config_t wifi_config = {};
    strcpy((char*)wifi_config.sta.ssid, WIFI_SSID);
    strcpy((char*)wifi_config.sta.password, WIFI_PASS);

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());
}

void mqtt_init(void) {
    esp_mqtt_client_config_t mqtt_cfg = {};
    
    // Cấu hình MQTT Broker 
    mqtt_cfg.broker.address.uri = MQTT_BROKER_URL;
    mqtt_cfg.credentials.username = MQTT_USERNAME;
    mqtt_cfg.credentials.authentication.password = MQTT_PASSWORD;
    
    // ĐÂY LÀ DÒNG CHÌA KHÓA BẢO MẬT ĐỂ VÀO HIVEMQ CLOUD (Thêm mới)
    mqtt_cfg.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;

    mqtt_client = esp_mqtt_client_init(&mqtt_cfg);
    esp_mqtt_client_register_event(mqtt_client, MQTT_EVENT_ANY, mqtt_event_handler, NULL);
    esp_mqtt_client_start(mqtt_client);
}

// ============================================================================
// TASK 1: MAX30102
// ============================================================================
void max30102_task(void* pvParameters){
    int cnt,samp,tcnt=0;
    uint8_t rptr,wptr,regdata[256];
    float firxv[5]={0},firyv[5]={0},fredxv[5]={0},fredyv[5]={0};
    float lastmeastime=0,meastime;
    float hrarray[5]={0},spo2array[5]={0};
    int hrcnt=0;

    while(1){
        sensor.read_fifo_ptrs(&wptr,&rptr);
        samp = ((32+wptr)-rptr)%32;
        if(samp>0){
            sensor.read_data(regdata,samp);
            for(cnt=0;cnt<samp;cnt++){
                meastime=0.01*tcnt++;

                // RED
                firxv[0]=firxv[1];firxv[1]=firxv[2];firxv[2]=firxv[3];firxv[3]=firxv[4];
                firxv[4]=(1/3.48311)*(256*256*(regdata[6*cnt+0]%4)+256*regdata[6*cnt+1]+regdata[6*cnt+2]);
                firyv[0]=firyv[1];firyv[1]=firyv[2];firyv[2]=firyv[3];firyv[3]=firyv[4];
                firyv[4]=(firxv[0]+firxv[4])-2*firxv[2]+(-0.1718123813*firyv[0])+(0.3686645260*firyv[1])+(-1.1718123813*firyv[2])+(1.9738037992*firyv[3]);

                // IR
                fredxv[0]=fredxv[1];fredxv[1]=fredxv[2];fredxv[2]=fredxv[3];fredxv[3]=fredxv[4];
                fredxv[4]=(1/3.48311)*(256*256*(regdata[6*cnt+3]%4)+256*regdata[6*cnt+4]+regdata[6*cnt+5]);
                fredyv[0]=fredyv[1];fredyv[1]=fredyv[2];fredyv[2]=fredyv[3];fredyv[3]=fredyv[4];
                fredyv[4]=(fredxv[0]+fredxv[4])-2*fredxv[2]+(-0.1718123813*fredyv[0])+(0.3686645260*fredyv[1])+(-1.1718123813*fredyv[2])+(1.9738037992*fredyv[3]);

                if(-1.0*firyv[4]>=100 && -1.0*firyv[2]>-1.0*firyv[0] && -1.0*firyv[2]>-1.0*firyv[4]){
                    if(meastime-lastmeastime<0.5) continue;
                    g_finger_on_sensor=true;
                    hrarray[hrcnt%5]=60/(meastime-lastmeastime);

                    float red_ac=firyv[4],red_dc=firxv[4],ir_ac=fredyv[4],ir_dc=fredxv[4];
                    float ratio=(red_ac/red_dc)/(ir_ac/ir_dc);
                    float spo2cur=110-25*ratio;
                    if(spo2cur>100) spo2cur=99.9;
                    spo2array[hrcnt%5]=spo2cur;

                    lastmeastime=meastime;
                    hrcnt++;
                    g_heartrate=(hrarray[0]+hrarray[1]+hrarray[2]+hrarray[3]+hrarray[4])/5;
                    if(g_heartrate<40||g_heartrate>150) g_heartrate=0;
                    g_pctspo2=(spo2array[0]+spo2array[1]+spo2array[2]+spo2array[3]+spo2array[4])/5;
                    if(g_pctspo2<80||g_pctspo2>101) g_pctspo2=0;
                }
               // (Chỉ dựa vào vật lý để nhận diện ngón tay) ---
                long raw_ir = (256*256*(regdata[6*cnt+3]%4)+256*regdata[6*cnt+4]+regdata[6*cnt+5]);

                // Hạ ngưỡng xuống 10000 
                if (raw_ir < 30000) {
                    g_finger_on_sensor = false;
                    g_heartrate = 0; 
                    g_pctspo2 = 0;
                } else {
                    g_finger_on_sensor = true; // Che sáng là nhận có tay
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

// ============================================================================
// TASK 2: ĐỌC NHIỆT ĐỘ (DS18B20) & RTC (DS3231)
// ============================================================================
void temp_rtc_task(void *pvParameters) {
    const int N = 5; 
    float temp_buffer[N] = {0};
    int temp_idx = 0;

    while (1) {
        ds3231_read_time();

        float temp_val = 0;
        portENTER_CRITICAL(&mux);
        if (ds18b20_reset()) {
            ds18b20_write_byte(0xCC);
            ds18b20_write_byte(0x44);
        }
        portEXIT_CRITICAL(&mux);

        vTaskDelay(pdMS_TO_TICKS(750)); 

        portENTER_CRITICAL(&mux);
        if (ds18b20_reset()) {
            ds18b20_write_byte(0xCC); 
            ds18b20_write_byte(0xBE); 
            uint8_t lsb = ds18b20_read_byte();
            uint8_t msb = ds18b20_read_byte();
            int16_t raw_temp = (msb << 8) | lsb;
            temp_val = raw_temp / 16.0; 
        }
        portEXIT_CRITICAL(&mux);

        temp_buffer[temp_idx % N] = temp_val;
        temp_idx++;

        float sum = 0;
        int count = (temp_idx < N) ? temp_idx : N;
        for (int i = 0; i < count; i++) sum += temp_buffer[i];
        g_temperature = (sum / count) + 2; 

        vTaskDelay(pdMS_TO_TICKS(250)); 
    }
}

// ============================================================================
// TASK 3: DISPLAY & MAIN LOGIC
// ============================================================================
void display_task(void* pvParameters){
    char buf0[32], buf1[32];

    enum MeasureState {
        STATE_IDLE,
        STATE_COUNTDOWN,
        STATE_SHOW_RESULT
    };

    MeasureState state = STATE_IDLE;

    int countdown = 10;
    int hold_result = 3;

    float last_hr = 0, last_spo2 = 0;
    float latest_hr = 0, latest_spo2 = 0;

    bool ready_for_new_measure = true;

    // Chỉ kiểm tra WiFi khi mới bật máy. Không chờ MQTT hoặc Web.
    // Nếu WiFi không kết nối trong khoảng thời gian quy định, thiết bị
    // thông báo chế độ ngoại tuyến rồi vẫn chuyển sang đo bình thường.
    const TickType_t wifi_check_start = xTaskGetTickCount();

    while (!is_wifi_connected) {
        const TickType_t elapsed = xTaskGetTickCount() - wifi_check_start;

        lcd_set_cursor(0, 0);
        lcd_print("Connecting WiFi");
        lcd_set_cursor(0, 1);
        lcd_print("Please wait...");

        if (elapsed >= pdMS_TO_TICKS(WIFI_STARTUP_TIMEOUT_MS)) {
            lcd_set_cursor(0, 0);
            lcd_print("WiFi not connect");
            lcd_set_cursor(0, 1);
            lcd_print("Offline");
            ESP_LOGW(TAG, "WiFi chưa kết nối, chuyển sang chế độ đo ngoại tuyến.");
            vTaskDelay(pdMS_TO_TICKS(2000));
            break;
        }

        vTaskDelay(pdMS_TO_TICKS(500));
    }

    if (is_wifi_connected) {
        lcd_set_cursor(0, 0);
        lcd_print("WiFi connected");
        lcd_set_cursor(0, 1);
        lcd_print("Start");
        ESP_LOGI(TAG, "WiFi đã kết nối, bắt đầu đo.");
        vTaskDelay(pdMS_TO_TICKS(1500));
    }

    while(1){
        // Việc đo không phụ thuộc vào WiFi, MQTT hay Web.
        // Nếu mạng mất, ESP32 vẫn hiển thị và đo dữ liệu bình thường.
        snprintf(buf0, sizeof(buf0), "Time %02d:%02d:%02d", g_hour, g_minute, g_second);
        lcd_set_cursor(0, 0);
        lcd_print(buf0);

        bool finger_now = g_finger_on_sensor;

        if (!finger_now) {
            ready_for_new_measure = true;
        }

        switch(state){
            case STATE_IDLE:
                if (finger_now && ready_for_new_measure) {
                    state = STATE_COUNTDOWN;
                    countdown = 10;
                    latest_hr = 0;
                    latest_spo2 = 0;
                    ready_for_new_measure = false;
                }

                snprintf(buf1, sizeof(buf1), "H:%d S:%d T:%.1f",
                         (int)last_hr, (int)last_spo2, g_temperature);
                lcd_set_cursor(0, 1);
                lcd_print(buf1);

                vTaskDelay(pdMS_TO_TICKS(1000));
                break;

            case STATE_COUNTDOWN:
                if (!finger_now) {
                    state = STATE_IDLE;
                    break;
                }

                snprintf(buf1, sizeof(buf1), "Dang do... %2ds", countdown);
                lcd_set_cursor(0, 1);
                lcd_print(buf1);

                if (g_heartrate > 40 && g_pctspo2 > 80) {
                    latest_hr = g_heartrate;
                    latest_spo2 = g_pctspo2;
                }

                countdown--;

                if (countdown <= 0) {
                    if (latest_hr > 0 && latest_spo2 > 0) {
                        final_hr = latest_hr;
                        final_spo2 = latest_spo2;

                        last_hr = final_hr;
                        last_spo2 = final_spo2;

                        // Luôn hoàn tất phép đo. Cờ này chỉ yêu cầu task MQTT
                        // gửi dữ liệu khi mạng sẵn sàng, không chặn phần cứng.
                        trigger_mqtt = true;
                    } else {
                        final_hr = last_hr;
                        final_spo2 = last_spo2;
                    }

                    hold_result = 3;
                    state = STATE_SHOW_RESULT;
                }

                vTaskDelay(pdMS_TO_TICKS(1000));
                break;

            case STATE_SHOW_RESULT:
                snprintf(buf1, sizeof(buf1), "H:%d S:%d T:%.1f",
                         (int)final_hr, (int)final_spo2, g_temperature);
                lcd_set_cursor(0, 1);
                lcd_print(buf1);

                vTaskDelay(pdMS_TO_TICKS(1000));
                hold_result--;

                if (hold_result <= 0) {
                    state = STATE_IDLE;
                }
                break;
        }
    }
}

// TASK 4: PUBLISH MQTT (Chỉ bắn data 1 lần khi có kết quả chốt)
// ============================================================================
void mqtt_publish_task(void* pvParameters) {
    char payload[256];

    while (1) {
        if (!trigger_mqtt) {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        // Việc đo cảm biến không phụ thuộc mạng. Nếu mạng chưa sẵn sàng,
        // task chỉ giữ lại kết quả để gửi sau, LCD vẫn hoạt động bình thường.
        if (!is_wifi_connected || !is_mqtt_connected || mqtt_client == NULL) {
            ESP_LOGW(TAG, "WiFi/MQTT chưa sẵn sàng, đang chờ để gửi dữ liệu...");
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }

        if (final_hr <= 0 || final_spo2 <= 0) {
            ESP_LOGW(TAG, "Kết quả đo không hợp lệ, hủy gói MQTT.");
            trigger_mqtt = false;
            continue;
        }

        const uint32_t packet_id = ++g_packet_id;

        snprintf(
            payload,
            sizeof(payload),
            "{\"packet_id\":%" PRIu32
            ",\"hr\":%d,\"spo2\":%d,\"temp\":%.1f,"
            "\"time\":\"%02d:%02d:%02d\"}",
            packet_id,
            (int)final_hr,
            (int)final_spo2,
            g_temperature,
            g_hour,
            g_minute,
            g_second
        );

        // Bắt đầu đo RTT ngay trước lệnh publish. Thời gian dùng đơn vị us
        // và được lấy hoàn toàn từ đồng hồ nội bộ ESP32.
        const int64_t send_time_us = esp_timer_get_time();

        portENTER_CRITICAL(&delay_mux);
        g_pending_packet_id = packet_id;
        g_packet_send_time_us = send_time_us;
        portEXIT_CRITICAL(&delay_mux);

        int msg_id = esp_mqtt_client_publish(
            mqtt_client,
            MQTT_TOPIC_PUB,
            payload,
            0,
            1,
            0
        );

        if (msg_id != -1) {
            ESP_LOGI(TAG, "Đã gửi lên MQTT: %s", payload);
            trigger_mqtt = false;
        } else {
            portENTER_CRITICAL(&delay_mux);
            if (g_pending_packet_id == packet_id) {
                g_pending_packet_id = 0;
                g_packet_send_time_us = 0;
            }
            portEXIT_CRITICAL(&delay_mux);

            ESP_LOGE(TAG, "Publish MQTT thất bại, sẽ thử lại.");
        }

        vTaskDelay(pdMS_TO_TICKS(200));
    }
}
// ============================================================================
// MAIN
// ============================================================================
extern "C" void app_main(){
    // Khởi tạo NVS Flash.
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    // Khởi tạo I2C và LCD trước WiFi để khi vừa cấp nguồn,
    // LCD hiển thị ngay trạng thái Connecting WiFi.
    i2c_mutex = xSemaphoreCreateMutex();
    if (i2c_mutex == NULL) {
        ESP_LOGE(TAG, "Không tạo được I2C mutex.");
        return;
    }

    i2c_config_t conf = {};
    conf.mode = I2C_MODE_MASTER;
    conf.sda_io_num = I2C_SDA_IO;
    conf.scl_io_num = I2C_SCL_IO;
    conf.sda_pullup_en = GPIO_PULLUP_ENABLE;
    conf.scl_pullup_en = GPIO_PULLUP_ENABLE;
    conf.master.clk_speed = I2C_FREQ_HZ;

    ESP_ERROR_CHECK(i2c_param_config(I2C_PORT_NUM, &conf));
    ESP_ERROR_CHECK(i2c_driver_install(I2C_PORT_NUM, conf.mode, 0, 0, 0));

    lcd_init();
    lcd_set_cursor(0, 0);
    lcd_print("Connecting WiFi");
    lcd_set_cursor(0, 1);
    lcd_print("Please wait...");

    sensor.init();
    gpio_set_pull_mode(DS18B20_PIN, GPIO_PULLUP_ONLY);

    // Bắt đầu WiFi và MQTT sau khi LCD đã sẵn sàng.
    // MQTT tự kết nối ở chế độ nền và không quyết định việc đo.
    wifi_init();
    mqtt_init();

    xTaskCreate(max30102_task, "max30102_task", 8192, nullptr, 5, nullptr);
    xTaskCreate(temp_rtc_task, "temp_rtc_task", 4096, nullptr, 3, nullptr);
    xTaskCreate(display_task, "display_task", 4096, nullptr, 2, nullptr);
    xTaskCreate(mqtt_publish_task, "mqtt_publish_task", 4096, nullptr, 1, nullptr);
}
