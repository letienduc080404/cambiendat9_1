#include "ChuongTrinhChinh.h"
#include "A7680_MQTT.h"
#include "A7680_Sim.h"
#include <HardwareSerial.h>
#include <RTClib.h>
#include <Wire.h>

extern "C" {
#include "Soil_Sensor.h"
}

// ================= USER CONFIG =================
static const char *APN = "";
static const char *SIM_PIN = nullptr;
static const char *TB_HOST = "nguyendinhdat.io.vn";
static const uint16_t TB_PORT = 1883;
static const char *TB_DEVICE_TOKEN = "GMwTEv4U420UMNRapGS0";

// Cấu hình chân Module SIM A7680S (UART2)
static const int MODEM_RX_PIN = 22;
static const int MODEM_TX_PIN = 23;
static const uint32_t MODEM_BAUD = 115200;

// Cấu hình chân Module RTC DS3231 (I2C)
#define I2C_SDA 19
#define I2C_SCL 18
// ===============================================

HardwareSerial ModemSerial(2);
A7680Modem modem(ModemSerial);
A7680MqttClient mqtt(modem);
A7680ThingsBoard tb(mqtt);

RTC_DS3231 rtc;

uint32_t lastAttrReqMs = 0;

// ================= CẤU TRÚC DỮ LIỆU CẢM BIẾN =================
typedef struct {
  float moisture;
  float Temp;
  float conductivity;
  float ph;
  float nitro;
  float phospho;
  float pota;
  float salinity;
  float TDS;
} SensorData;

QueueHandle_t sensorQueue;

String getESP32_UID() {
  uint64_t chipid = ESP.getEfuseMac();
  char uid_str[20];
  snprintf(uid_str, sizeof(uid_str), "%04X%08X", (uint16_t)(chipid >> 32),
           (uint32_t)chipid);
  return String(uid_str);
}

// ================= CALLBACK THINGSBOARD =================
void onRpcRequest(uint32_t requestId, const String &payload) {
  // Trả lời ThingsBoard khi có lệnh điều khiển gửi xuống
  tb.sendRpcResponse(requestId, "{\"success\":true,\"echo\":true}");
}

void onAttrUpdate(const String &payload) {
  // Xử lý khi có cập nhật Attribute từ Web (Hiện tại để trống)
}

void onAttrResponse(uint32_t requestId, const String &payload) {
  // Xử lý phản hồi Attribute (Hiện tại để trống)
}

// ================= HÀM KẾT NỐI VÀ DỌN DẸP =================
void cleanupMqttSession() {
  tb.disconnect();
  mqtt.release();
  mqtt.stop();
}

bool connectCellularAndThingsBoard() {
  cleanupMqttSession();

  if (!modem.begin(APN, SIM_PIN))
    return false;
  if (!tb.connect(TB_HOST, TB_PORT, TB_DEVICE_TOKEN, "esp32-a7680s-demo"))
    return false;
  if (!tb.subscribeAttributes())
    return false;
  if (!tb.subscribeRpc())
    return false;

  return true;
}

// ================= RTOS TASK =================
void TaskReadSensor(void *pvParameters) {
  for (;;) {
    // ĐỌC CẢM BIẾN NPK 9-IN-1 (Slave = 0x02)
    Read_Sensor(0x02, TOTAL_DISSOLVE_SOLIDS_TDS);

    // Copy dữ liệu từ các biến toàn cục (trong Soil_Sensor) vào struct
    SensorData data;
    data.moisture = moisture;
    data.Temp = Temp;
    data.conductivity = conductivity;
    data.ph = ph;
    data.nitro = nitro;
    data.phospho = phospho;
    data.pota = pota;
    data.salinity = salinity;
    data.TDS = TDS;

    // Đẩy dữ liệu vào Queue (chờ tối đa 100ms nếu Queue đang đầy)
    if (sensorQueue != NULL) {
      xQueueSend(sensorQueue, &data, pdMS_TO_TICKS(100));
    }

    // Chu kỳ đọc cảm biến mỗi 2 giây
    vTaskDelay(pdMS_TO_TICKS(2000));
  }
}

void TaskThingsBoard(void *pvParameters) {
  // Đăng ký Callback
  tb.setRpcCallback(onRpcRequest);
  tb.setAttributesCallback(onAttrUpdate);
  tb.setAttributesResponseCallback(onAttrResponse);

  // Kích hoạt kết nối lần đầu
  connectCellularAndThingsBoard();

  for (;;) {
    tb.loop(50);

    // Tự động kết nối lại nếu rớt mạng MQTT
    if (!mqtt.isConnected()) {
      vTaskDelay(pdMS_TO_TICKS(3000));
      connectCellularAndThingsBoard();
      continue; // Bắt đầu lại vòng lặp sau khi kết nối lại
    }

    uint32_t now = millis();

    // CHỜ LẤY DỮ LIỆU TỪ QUEUE (Tối đa 1 giây)
    SensorData data;
    if (xQueueReceive(sensorQueue, &data, pdMS_TO_TICKS(1000)) == pdPASS) {
      // 1. ĐỌC THỜI GIAN DS3231 VÀ FORMAT CHUỖI
      DateTime now_rtc = rtc.now();
      char timeBuffer[30];
      snprintf(timeBuffer, sizeof(timeBuffer), "%02d:%02d:%02d %02d/%02d/%04d",
               now_rtc.hour(), now_rtc.minute(), now_rtc.second(),
               now_rtc.day(), now_rtc.month(), now_rtc.year());

      // 2. TẠO CHUỖI JSON TỪ DỮ LIỆU NHẬN ĐƯỢC
      String telemetry = "{";
      telemetry += "\"ThoiGian\":\"" + String(timeBuffer) + "\",";
      telemetry += "\"DoAm\":" + String(data.moisture, 2) + ",";
      telemetry += "\"NhietDo\":" + String(data.Temp, 2) + ",";
      telemetry += "\"DoDanDien\":" + String(data.conductivity, 2) + ",";
      telemetry += "\"Ph\":" + String(data.ph, 2) + ",";
      telemetry += "\"Nito\":" + String(data.nitro, 2) + ",";
      telemetry += "\"PhotPho\":" + String(data.phospho, 2) + ",";
      telemetry += "\"Kali\":" + String(data.pota, 2) + ",";
      telemetry += "\"DoMan\":" + String(data.salinity, 2) + ",";
      telemetry += "\"TongChatRanHoaTan\":" + String(data.TDS, 2);
      telemetry += "}";

      // 3. GỬI LÊN THINGSBOARD VÀ XỬ LÝ LỖI
      if (!tb.sendTelemetryJson(telemetry)) {
        cleanupMqttSession();
        vTaskDelay(pdMS_TO_TICKS(1000));
        connectCellularAndThingsBoard();
      }
    }

    // 4. Request Attribute định kỳ mỗi 60 giây
    if (now - lastAttrReqMs >= 60000) {
      lastAttrReqMs = now;
      uint32_t reqId = now / 1000;
      tb.requestAttributes(reqId, "fw_version,serial_number",
                           "targetTemp,ledState");
    }
  }
}

// ================= SETUP (Thay thế setup cũ) =================
void KhoiTao() {
  // Để serial khởi tạo debug chung nếu cần
  Serial.begin(115200);

  // Khởi tạo I2C và kết nối RTC DS3231
  Wire.begin(I2C_SDA, I2C_SCL);
  if (rtc.begin()) {
    if (rtc.lostPower()) {
      rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
    }
  }

  // Khởi tạo UART cho Cảm biến đất
  UART_CONFIG();

  // Khởi tạo UART cho Modem SIM
  ModemSerial.begin(MODEM_BAUD, SERIAL_8N1, MODEM_RX_PIN, MODEM_TX_PIN);
  vTaskDelay(pdMS_TO_TICKS(1200));

  // TẠO QUEUE CHỨA 5 PHẦN TỬ (5 SENSORDATA)
  sensorQueue = xQueueCreate(5, sizeof(SensorData));

  // TẠO TASK RTOS TRÊN ESP32
  // Task 1: Dành cho việc đọc cảm biến (chạy trên Core 0)
  xTaskCreatePinnedToCore(TaskReadSensor, // Hàm thực thi
                          "TaskSensor",   // Tên task
                          4096,           // Stack size
                          NULL,           // Tham số
                          1,              // Độ ưu tiên
                          NULL,           // Task handle
                          0               // Core 0
  );

  // Task 2: Dành cho kết nối ThingsBoard (chạy trên Core 1)
  xTaskCreatePinnedToCore(TaskThingsBoard, // Hàm thực thi
                          "TaskTB",        // Tên task
                          8192, // Stack size (8KB cho JSON String an toàn)
                          NULL, // Tham số
                          1,    // Độ ưu tiên
                          NULL, // Task handle
                          1     // Core 1
  );
}

void ChayChuongTrinhChinh() {
  vTaskDelay(pdMS_TO_TICKS(100)); // Nhường xung cho RTOS vạn hành trơn tru
}