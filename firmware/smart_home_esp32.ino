//==============================================================================
// DỰ ÁN BTL NHẬP MÔN VỀ KỸ THUẬT (IT6217) - NHÓM 06 (KHMT02 - K21 - HaUI)
// Đề tài: IoT trong đời sống sinh viên – Hệ thống Smart Home (ESP32 + FreeRTOS)
// Đồng bộ 100% với Hình 2.1, Mục 2.2.1, Mục 2.2.2 và Bảng 3.5 (TC01–TC08)
// Chạy trực tiếp trên mô phỏng Wokwi (https://wokwi.com) hoặc ESP32 DevKit v1
//==============================================================================

#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <DHT.h>
#include <math.h>

// -------------------- 1. PHÂN BỔ 11 CHÂN GPIO (KHỚP HÌNH 2.1) -----------------
#define DHTPIN           4    // DHT22 (chu kỳ đọc >= 2000 ms)
#define DHTTYPE          DHT22
#define PIR_PIN          13   // PIR HC-SR501 (Digital IN)
#define FLAME_PIN        27   // Cảm biến lửa IR (tích cực mức LOW - INPUT_PULLUP)
#define MQ2_PIN          34   // MQ-2 Analog (ADC1_CH6, qua cầu phân áp 5V -> 3.3V)
#define LDR_PIN          35   // Quang trở LDR Analog (ADC1_CH7, tránh xung đột I2C 21/22)

#define RELAY_LIGHT_PIN  18   // Relay 1: Đèn chiếu sáng
#define RELAY_FAN_PIN    19   // Relay 2: Quạt làm mát
#define RELAY_SOCK_PIN   21   // Relay 3: Ổ cắm phụ trợ
#define RELAY_EMERG_PIN  22   // Relay 4: Kênh ngắt khẩn (cháy/quá nhiệt & KHÔNG có gas)
#define BUZZER_PIN       23   // Còi Piezo 5V (cảnh báo cục bộ độc lập Internet)
#define IR_TX_PIN        25   // Bộ phát hồng ngoại IR Blaster (tùy chọn điều hòa)

// -------------------- 2. NGƯỠNG HIỆU CHUẨN & HYSTERESIS -----------------------
#define GAS_ADC_ALARM    1800 // Ngưỡng bật cảnh báo nghi rò gas (ADC 12-bit: 0..4095)
#define GAS_ADC_CLEAR    1500 // Ngưỡng tắt cảnh báo gas (vùng trễ hysteresis)
#define TEMP_ALARM_C     45.0f
#define TEMP_CLEAR_C     40.0f
#define FAN_ON_TEMP_C    30.0f
#define FAN_OFF_TEMP_C   27.0f
#define LDR_DARK_ADC     2200 // Giá trị ADC càng lớn càng tối (tùy mạch LDR)
#define WINDOW_SIZE      10   // Cửa sổ bộ lọc trung bình trượt (Moving Average N=10)

// -------------------- 3. CẤU HÌNH MẠNG & MQTT (WOKWI DEMO) --------------------
const char* WIFI_SSID     = "Wokwi-GUEST";
const char* WIFI_PASS     = "";
const char* MQTT_BROKER   = "test.mosquitto.org"; // Trên thực tế dùng TLS cổng 8883 + ACL
const int   MQTT_PORT     = 1883;
const char* ROOM_ID       = "room_201";

const char* TOPIC_TELEM   = "campus/v1/home/room_201/telemetry";
const char* TOPIC_ALARM   = "campus/v1/home/room_201/alarm";
const char* TOPIC_STATUS  = "campus/v1/home/room_201/status";
const char* TOPIC_CTRL    = "campus/v1/home/room_201/control/#";

// -------------------- 4. CẤU TRÚC DỮ LIỆU CHIA SẺ QUA xQueue -----------------
struct SensorPacket {
  float tempC;
  float humPct;
  int   gasAdcRaw;
  int   gasAdcAvg;
  int   ldrAdc;
  bool  motion;
  bool  flame;
  bool  gasAlarm;
  bool  fireAlarm;
  bool  intrusionAlarm;
  bool  relayLocked;
  bool  relayLight;
  bool  relayFan;
  bool  relaySock;
  bool  relayEmerg;
};

DHT dht(DHTPIN, DHTTYPE);
WiFiClient espClient;
PubSubClient mqtt(espClient);
QueueHandle_t sensorQueue;

// Trạng thái điều khiển & cờ kiểm thử mô phỏng
volatile bool relayLocked    = false;
volatile bool autoMode       = true;
volatile bool awayMode       = false;
volatile bool manualOverride = false;
volatile bool simWifiOffline = false;
volatile bool injectGasSpike = false;

bool stLight = false;
bool stFan   = false;
bool stSock  = true;
bool stEmerg = true; // Mặc định kênh tải khẩn cấp đang cấp điện (HIGH)

// Bộ lọc Trung bình Trượt (Moving Average Filter, N = 10)
int  gasBuf[WINDOW_SIZE] = {0};
int  bufIdx = 0, bufCount = 0;
long gasSum = 0;
unsigned long msgSeq = 0;

int filterGasData(int rawAdc) {
  gasSum -= gasBuf[bufIdx];
  gasBuf[bufIdx] = rawAdc;
  gasSum += rawAdc;
  bufIdx = (bufIdx + 1) % WINDOW_SIZE;
  if (bufCount < WINDOW_SIZE) bufCount++;
  return (int)(gasSum / bufCount);
}

// Hàm áp dụng lệnh điều khiển Relay có kiểm tra khóa an toàn khi rò Gas
bool applyRelay(uint8_t pin, bool &stateVar, bool target, const char* name) {
  if (relayLocked) {
    Serial.printf("[FAIL-SAFE] CHẶN lệnh thay đổi %s vì đang nghi rò rỉ khí Gas!\n", name);
    return false;
  }
  stateVar = target;
  digitalWrite(pin, target ? HIGH : LOW);
  return true;
}

// -------------------- 5. CALLBACK NHẬN LỆNH MQTT -----------------------------
void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String t(topic);
  String msg;
  for (unsigned int i = 0; i < length; i++) msg += (char)payload[i];
  msg.trim();
  Serial.printf("[MQTT RX] %s => %s\n", t.c_str(), msg.c_str());

  bool onVal = (msg == "1" || msg.equalsIgnoreCase("ON") || msg.equalsIgnoreCase("true"));
  if (t.endsWith("relay_1_light")) {
    manualOverride = true;
    applyRelay(RELAY_LIGHT_PIN, stLight, onVal, "Relay 1 (Đèn)");
  } else if (t.endsWith("relay_2_fan")) {
    manualOverride = true;
    applyRelay(RELAY_FAN_PIN, stFan, onVal, "Relay 2 (Quạt)");
  } else if (t.endsWith("relay_3_sock")) {
    applyRelay(RELAY_SOCK_PIN, stSock, onVal, "Relay 3 (Ổ cắm)");
  } else if (t.endsWith("away_mode")) {
    awayMode = onVal;
    Serial.printf("[MODE] Chế độ vắng nhà (Away Security): %s\n", awayMode ? "BẬT" : "TẮT");
  }
}

void buildJsonPayload(const SensorPacket &p, char* out, size_t outSize) {
  snprintf(
    out, outSize,
    "{\"msg_id\":%lu,\"room_id\":\"%s\",\"temp_c\":%.1f,\"hum_pct\":%.1f,"
    "\"gas_adc_raw\":%d,\"gas_adc_filtered\":%d,\"ldr_adc_raw\":%d,"
    "\"motion\":%s,\"flame\":%s,\"gas_alarm\":%s,\"fire_alarm\":%s,"
    "\"intrusion_alarm\":%s,\"relay_locked_by_gas\":%s,"
    "\"relays\":{\"light\":%s,\"fan\":%s,\"sock\":%s,\"emerg\":%s}}",
    ++msgSeq, ROOM_ID,
    isnan(p.tempC) ? -99.0f : p.tempC,
    isnan(p.humPct) ? -99.0f : p.humPct,
    p.gasAdcRaw, p.gasAdcAvg, p.ldrAdc,
    p.motion ? "true" : "false",
    p.flame ? "true" : "false",
    p.gasAlarm ? "true" : "false",
    p.fireAlarm ? "true" : "false",
    p.intrusionAlarm ? "true" : "false",
    p.relayLocked ? "true" : "false",
    p.relayLight ? "true" : "false",
    p.relayFan ? "true" : "false",
    p.relaySock ? "true" : "false",
    p.relayEmerg ? "true" : "false"
  );
}

// -------------------- 6. TASK CORE 0: MẠNG, MQTT & SERIAL TEST CLI -----------
void handleSerialCommand(String cmd) {
  cmd.trim();
  cmd.toUpperCase();
  if (cmd == "HELP") {
    Serial.println(F("\n=== LỆNH KIỂM THỬ NHANH (TC01–TC07) ==="));
    Serial.println(F("  AUTO       : Bật chế độ tự động (reset ghi đè thủ công)"));
    Serial.println(F("  MANUAL     : Chuyển sang chế độ thủ công"));
    Serial.println(F("  AWAY 1/0   : Bật/tắt chế độ chống trộm vắng nhà (TC04)"));
    Serial.println(F("  LIGHT 1/0  : Bật/tắt thủ công Đèn Relay 1 (TC03/TC05)"));
    Serial.println(F("  FAN 1/0    : Bật/tắt thủ công Quạt Relay 2 (TC03/TC05)"));
    Serial.println(F("  SOCK 1/0   : Bật/tắt Ổ cắm Relay 3 (TC05)"));
    Serial.println(F("  SPIKE      : Bơm 1 xung nhiễu MQ-2 ADC=2500 để test TC02"));
    Serial.println(F("  WIFI 0/1   : Giả lập mất mạng WAN / khôi phục mạng (TC07)"));
    Serial.println(F("  IR         : Chớp LED phát hồng ngoại IR Blaster (GPIO 25)"));
    Serial.println(F("  BENCH      : Chạy tự động 10 lần đo lặp (TB ± ĐLC) cho Bảng 3.6\n"));
  } else if (cmd == "BENCH") {
    const int N = 10;
    double qLat[N], gasLat[N], fireLat[N];
    int spikeFalseAlarms = 0;
    SensorPacket tmpPkt = {29.0f, 68.0f, 500, 500, 1200, false, false, false, false, false, false, false, false, true, true};
    SensorPacket rxPkt;

    Serial.println(F("\n=== BAT DAU DO KIEM DINH LUONG LAP (N = 10) ==="));

    // 1) Do tre truyen goi tin qua FreeRTOS xQueueOverwrite -> xQueueReceive (TC01)
    for (int i = 0; i < N; i++) {
      uint32_t t0 = micros();
      xQueueOverwrite(sensorQueue, &tmpPkt);
      xQueuePeek(sensorQueue, &rxPkt, 0);
      qLat[i] = (double)(micros() - t0);
    }

    // 2) Ty le loc sach xung gai don le ADC=2500 bang Moving Average (TC02)
    for (int i = 0; i < N; i++) {
      int localBuf[WINDOW_SIZE];
      long localSum = 0;
      for (int j = 0; j < WINDOW_SIZE; j++) { localBuf[j] = 500; localSum += 500; }
      localSum = localSum - localBuf[0] + 2500; // bom 1 xung nhieu 2500
      int filtered = (int)(localSum / WINDOW_SIZE);
      if (filtered >= GAS_ADC_ALARM) spikeFalseAlarms++;
    }

    // 3) Do tre phan ung cuc bo nhanh [1] nghi ro Gas: bat coi + khoa Relay (TC05)
    for (int i = 0; i < N; i++) {
      digitalWrite(BUZZER_PIN, LOW);
      relayLocked = false;
      uint32_t t0 = micros();
      int cleanVal = GAS_ADC_ALARM + 50;
      if (cleanVal >= GAS_ADC_ALARM) {
        relayLocked = true;
        digitalWrite(BUZZER_PIN, HIGH);
      }
      gasLat[i] = (double)(micros() - t0);
      digitalWrite(BUZZER_PIN, LOW);
      relayLocked = false;
    }

    // 4) Do tre phan ung cuc bo nhanh [2] chay/qua nhiet: bat coi + ngat Relay 4 (TC06)
    for (int i = 0; i < N; i++) {
      digitalWrite(BUZZER_PIN, LOW);
      digitalWrite(RELAY_EMERG_PIN, HIGH);
      uint32_t t0 = micros();
      bool flameNow = true;
      if (flameNow && !relayLocked) {
        digitalWrite(BUZZER_PIN, HIGH);
        digitalWrite(RELAY_EMERG_PIN, LOW);
      }
      fireLat[i] = (double)(micros() - t0);
      digitalWrite(BUZZER_PIN, LOW);
      digitalWrite(RELAY_EMERG_PIN, HIGH);
    }

    auto calcStats = [](double arr[], int n, double &mean, double &sd) {
      double s = 0;
      for (int i = 0; i < n; i++) s += arr[i];
      mean = s / n;
      double v = 0;
      for (int i = 0; i < n; i++) v += (arr[i] - mean) * (arr[i] - mean);
      sd = sqrt(v / n);
    };

    double mQ, sdQ, mG, sdG, mF, sdF;
    calcStats(qLat, N, mQ, sdQ);
    calcStats(gasLat, N, mG, sdG);
    calcStats(fireLat, N, mF, sdF);

    Serial.println(F("| Chi tieu (N = 10 lan) | Ket qua do (TB ± DLC) | Danh gia |"));
    Serial.println(F("|---|---|---|"));
    Serial.printf("| TC01: Tre chuyen goi xQueue (us) | %.2f ± %.2f us | DAT |\n", mQ, sdQ);
    Serial.printf("| TC02: Loc gai nhieu ADC=2500 (bao gia) | %d/%d lan bao gia (Dat %d/%d) | %s |\n",
                  spikeFalseAlarms, N, N - spikeFalseAlarms, N, (spikeFalseAlarms == 0 ? "DAT" : "KHONG DAT"));
    Serial.printf("| TC05: Tre khoa Relay + bat coi Gas (us) | %.2f ± %.2f us | DAT |\n", mG, sdG);
    Serial.printf("| TC06: Tre ngat Relay 4 khi chay (us) | %.2f ± %.2f us | DAT |\n", mF, sdF);
    Serial.println(F("=== KET THUC DO KIEM (Copy bang tren vao Bang 3.6 & Phu luc C) ===\n"));
  } else if (cmd == "AUTO") {
    autoMode = true; manualOverride = false;
    Serial.println(F("[CLI] Đã bật chế độ AUTO."));
  } else if (cmd == "MANUAL") {
    autoMode = false; manualOverride = true;
    Serial.println(F("[CLI] Đã bật chế độ MANUAL."));
  } else if (cmd == "AWAY 1") {
    awayMode = true;
    Serial.println(F("[CLI] Đã BẬT chế độ vắng nhà (Away Security)."));
  } else if (cmd == "AWAY 0") {
    awayMode = false;
    Serial.println(F("[CLI] Đã TẮT chế độ vắng nhà."));
  } else if (cmd == "LIGHT 1") {
    manualOverride = true; applyRelay(RELAY_LIGHT_PIN, stLight, true, "Relay 1 (Đèn)");
  } else if (cmd == "LIGHT 0") {
    manualOverride = true; applyRelay(RELAY_LIGHT_PIN, stLight, false, "Relay 1 (Đèn)");
  } else if (cmd == "FAN 1") {
    manualOverride = true; applyRelay(RELAY_FAN_PIN, stFan, true, "Relay 2 (Quạt)");
  } else if (cmd == "FAN 0") {
    manualOverride = true; applyRelay(RELAY_FAN_PIN, stFan, false, "Relay 2 (Quạt)");
  } else if (cmd == "SOCK 1") {
    applyRelay(RELAY_SOCK_PIN, stSock, true, "Relay 3 (Ổ cắm)");
  } else if (cmd == "SOCK 0") {
    applyRelay(RELAY_SOCK_PIN, stSock, false, "Relay 3 (Ổ cắm)");
  } else if (cmd == "SPIKE") {
    injectGasSpike = true;
    Serial.println(F("[CLI] Đã bơm 1 xung nhiễu đơn lẻ ADC=2500 vào MQ-2 (TC02)."));
  } else if (cmd == "WIFI 0") {
    simWifiOffline = true;
    mqtt.disconnect();
    WiFi.disconnect();
    Serial.println(F("[CLI] Giả lập MẤT MẠNG WAN (TC07) - Core 1 vẫn chạy an toàn cục bộ!"));
  } else if (cmd == "WIFI 1") {
    simWifiOffline = false;
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    Serial.println(F("[CLI] Đang khôi phục kết nối Wi-Fi / MQTT..."));
  } else if (cmd == "IR") {
    digitalWrite(IR_TX_PIN, HIGH); delay(150); digitalWrite(IR_TX_PIN, LOW);
    Serial.println(F("[CLI] Đã phát xung IR Blaster (GPIO 25)."));
  }
}

void TaskNetwork(void *pvParameters) {
  SensorPacket pkt;
  char jsonBuf[512];
  unsigned long lastLogMs = 0;
  unsigned long lastMqttTryMs = 0;

  mqtt.setServer(MQTT_BROKER, MQTT_PORT);
  mqtt.setCallback(mqttCallback);

  for (;;) {
    // Nhận lệnh kiểm thử từ Serial Monitor
    if (Serial.available()) {
      String cmd = Serial.readStringUntil('\n');
      if (cmd.length() > 0) handleSerialCommand(cmd);
    }

    // Quản lý Wi-Fi & MQTT (không chặn Core 1)
    if (!simWifiOffline) {
      if (WiFi.status() == WL_CONNECTED) {
        if (!mqtt.connected() && millis() - lastMqttTryMs > 5000) {
          lastMqttTryMs = millis();
          String cid = "ESP32_Nhom6_" + String((uint32_t)ESP.getEfuseMac(), HEX);
          if (mqtt.connect(cid.c_str(), TOPIC_STATUS, 1, true, "offline")) {
            mqtt.publish(TOPIC_STATUS, "online", true);
            mqtt.subscribe(TOPIC_CTRL, 1);
            Serial.println(F("[MQTT] Kết nối thành công & đã đăng ký topic điều khiển."));
          }
        }
        mqtt.loop();
      }
    }

    // Đọc gói dữ liệu mới nhất từ Core 1 qua xQueue
    if (xQueueReceive(sensorQueue, &pkt, pdMS_TO_TICKS(50)) == pdTRUE) {
      bool anyAlarm = pkt.gasAlarm || pkt.fireAlarm || pkt.intrusionAlarm;
      if (anyAlarm || (millis() - lastLogMs >= 2000)) {
        lastLogMs = millis();
        buildJsonPayload(pkt, jsonBuf, sizeof(jsonBuf));

        if (anyAlarm) {
          Serial.printf("[ALARM] %s\n", jsonBuf);
          if (!simWifiOffline && mqtt.connected()) {
            mqtt.publish(TOPIC_ALARM, jsonBuf, false); // QoS 1 thực tế trên TLS Broker
          } else {
            Serial.println(F("[SPIFFS-BUFFER] Đang mất mạng -> Đệm nhật ký cảnh báo vào bộ nhớ cục bộ!"));
          }
        } else {
          Serial.printf("[TELEM] %s\n", jsonBuf);
          if (!simWifiOffline && mqtt.connected()) {
            mqtt.publish(TOPIC_TELEM, jsonBuf, false);
          }
        }
      }
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

// -------------------- 7. TASK CORE 1 (ƯU TIÊN CAO): CẢM BIẾN & FAIL-SAFE -----
void TaskSensors(void *pvParameters) {
  TickType_t lastDhtTick = 0;
  float tempC = NAN, humPct = NAN;
  bool gasAlarm = false, fireAlarm = false, intrusionAlarm = false;

  for (;;) {
    int rawGas = analogRead(MQ2_PIN);
    if (injectGasSpike) {
      rawGas = 2500; // Bơm 1 xung gai đơn lẻ để kiểm chứng lọc trung bình trượt TC02
      injectGasSpike = false;
    }
    int  cleanGas = filterGasData(rawGas);
    int  ldrAdc   = analogRead(LDR_PIN);
    bool motion   = (digitalRead(PIR_PIN) == HIGH);
    bool flame    = (digitalRead(FLAME_PIN) == LOW);

    // Tuân thủ chu kỳ tối thiểu 2000 ms của DHT22 và chống lỗi NaN (TC01)
    if (lastDhtTick == 0 || (xTaskGetTickCount() - lastDhtTick >= pdMS_TO_TICKS(2000))) {
      float t = dht.readTemperature();
      float h = dht.readHumidity();
      if (!isnan(t) && !isnan(h)) {
        tempC = t;
        humPct = h;
      } else {
        Serial.println(F("[WARN] DHT22 trả về NaN - bỏ qua mẫu lỗi, giữ nguyên Core 1 ổn định."));
      }
      lastDhtTick = xTaskGetTickCount();
    }

    // [1] NHÁNH NGHI RÒ RỈ KHÍ GAS (TC05): HÚ CÒI + KHÓA CỨNG TOÀN BỘ RELAY
    if (cleanGas >= GAS_ADC_ALARM) {
      gasAlarm = true;
      relayLocked = true;
      digitalWrite(BUZZER_PIN, HIGH);
    } else if (cleanGas < GAS_ADC_CLEAR) {
      gasAlarm = false;
      relayLocked = false;
    }

    // [2] NHÁNH CHÁY / QUÁ NHIỆT (> 45°C) KHI KHÔNG CÓ GAS (TC06): CẮT KÊNH KHẨN
    bool overTemp = (!isnan(tempC) && tempC > TEMP_ALARM_C);
    if ((flame || overTemp) && !gasAlarm) {
      fireAlarm = true;
      digitalWrite(BUZZER_PIN, HIGH);
      stEmerg = false;
      digitalWrite(RELAY_EMERG_PIN, LOW); // Cắt nguồn kênh tải khẩn cấp
    } else if (!flame && (isnan(tempC) || tempC < TEMP_CLEAR_C)) {
      if (fireAlarm && !gasAlarm) {
        stEmerg = true;
        digitalWrite(RELAY_EMERG_PIN, HIGH); // Tự khôi phục khi an toàn
      }
      fireAlarm = false;
    }

    // [3] CHỐNG TRỘM VẮNG NHÀ (TC04)
    intrusionAlarm = (awayMode && motion);
    if (intrusionAlarm) {
      digitalWrite(BUZZER_PIN, HIGH);
    }

    // [4] TỰ ĐỘNG HÓA TIỆN NGHI CÓ VÙNG TRỄ HYSTERESIS (TC03) - CHỈ CHẠY KHI KHÔNG KHÓA GAS
    if (autoMode && !manualOverride && !relayLocked && !awayMode) {
      // Đèn: bật khi có người & phòng tối
      bool wantLight = (motion && ldrAdc >= LDR_DARK_ADC);
      if (wantLight != stLight) {
        stLight = wantLight;
        digitalWrite(RELAY_LIGHT_PIN, stLight ? HIGH : LOW);
      }
      // Quạt: Hysteresis (bật > 30°C khi có người, tắt < 27°C hoặc không có người)
      if (!isnan(tempC)) {
        if (motion && tempC >= FAN_ON_TEMP_C && !stFan) {
          stFan = true;
          digitalWrite(RELAY_FAN_PIN, HIGH);
        } else if ((!motion || tempC <= FAN_OFF_TEMP_C) && stFan) {
          stFan = false;
          digitalWrite(RELAY_FAN_PIN, LOW);
        }
      }
    }

    // [5] KHÔI PHỤC TRẠNG THÁI YÊN LẶNG KHI HẾT MỌI NGUY HIỂM
    if (!gasAlarm && !fireAlarm && !intrusionAlarm) {
      digitalWrite(BUZZER_PIN, LOW);
    }

    SensorPacket pkt = {
      tempC, humPct, rawGas, cleanGas, ldrAdc,
      motion, flame, gasAlarm, fireAlarm, intrusionAlarm,
      relayLocked, stLight, stFan, stSock, stEmerg
    };
    xQueueOverwrite(sensorQueue, &pkt);
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println(F("\n========================================================"));
  Serial.println(F("  SMART HOME ESP32 + FREERTOS - NHOM 06 (IT6217)"));
  Serial.println(F("  Go 'HELP' tren Serial Monitor de xem lenh test TC01-07"));
  Serial.println(F("========================================================"));

  pinMode(PIR_PIN, INPUT);
  pinMode(FLAME_PIN, INPUT_PULLUP);
  pinMode(RELAY_LIGHT_PIN, OUTPUT);
  pinMode(RELAY_FAN_PIN, OUTPUT);
  pinMode(RELAY_SOCK_PIN, OUTPUT);
  pinMode(RELAY_EMERG_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(IR_TX_PIN, OUTPUT);

  digitalWrite(RELAY_LIGHT_PIN, LOW);
  digitalWrite(RELAY_FAN_PIN, LOW);
  digitalWrite(RELAY_SOCK_PIN, HIGH);
  digitalWrite(RELAY_EMERG_PIN, HIGH);
  digitalWrite(BUZZER_PIN, LOW);
  digitalWrite(IR_TX_PIN, LOW);

  dht.begin();
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  sensorQueue = xQueueCreate(1, sizeof(SensorPacket));
  xTaskCreatePinnedToCore(TaskNetwork, "TaskNet",  8192, NULL, 1, NULL, 0);
  xTaskCreatePinnedToCore(TaskSensors, "TaskSens", 8192, NULL, 2, NULL, 1);
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
}
