# Hướng Dẫn Chạy Mô Phỏng Wokwi & Chụp Bằng Chứng Kiểm Thử (`TC01–TC08`)

> Tài liệu hỗ trợ **Trần Nguyên Dũng** (phần cứng & kiểm thử Wokwi Mục 3.2) và **Trần Mạnh Dũng** (GitHub & Flowchart Mục 2.2.2).

## Bước 1: Mở dự án mô phỏng trên Wokwi (2 phút)

1. Mở trình duyệt vào https://wokwi.com/projects/new/esp32.
2. Mở file `firmware/smart_home_esp32.ino` → Copy toàn bộ dán đè vào tab **`sketch.ino`**.
3. Mở file `wokwi/diagram.json` → Copy toàn bộ dán đè vào tab **`diagram.json`**.
4. Mở tab **`Library Manager`** (hoặc tạo file `libraries.txt`) → thêm 3 thư viện trong `wokwi/libraries.txt`:
   - `DHT sensor library`
   - `Adafruit Unified Sensor`
   - `PubSubClient`
5. Nhấn nút **Play (tam giác xanh lá)** để biên dịch và khởi chạy.

---

## Bước 2: Chạy lần lượt các kịch bản ở Bảng 3.5 & Chụp ảnh màn hình

| Mã TC | Thao tác thực hiện trên Wokwi | Dấu hiệu ĐẠT cần chụp ảnh (Mạch + Serial Monitor) |
| :--- | :--- | :--- |
| **TC01** *(DHT22 & NaN)* | Nhấn vào cảm biến `DHT22` đặt `29°C`, `68%`. Quan sát Serial in `[TELEM]` mỗi 2 giây. | JSON hiển thị `"temp_c":29.0,"hum_pct":68.0`, không bị treo Core 1. |
| **TC02** *(Lọc nhiễu MQ-2)* | Để biến trở `mq2` ở mức thấp (`~10–20%`), gõ `SPIKE` vào ô nhập dưới Serial Monitor rồi nhấn Enter. | `gas_adc_raw` vọt `2500` nhưng `gas_adc_filtered` vẫn `< 1800`; còi không hú. |
| **TC03** *(Tự động & Hysteresis)* | Bấm `PIR` kích chuyển động; tăng `DHT22` lên `31°C` (LED Cyan `Relay2_Quat` sáng) → hạ còn `28.5°C` (vẫn sáng do vùng trễ) → hạ `26.5°C` (tắt). Thử gõ `FAN 1` / `FAN 0`. | Quạt bật ở `31°C`, giữ ở `28.5°C`, tắt ở `26.5°C`; lệnh Manual ghi đè Auto ngay. |
| **TC04** *(Chống trộm vắng nhà)* | Gõ `AWAY 1` vào Serial → bấm cảm biến `PIR` kích chuyển động. | Còi `bz1` kêu tức thời, Serial hiện `[ALARM]` với `"intrusion_alarm":true`. (Gõ `AWAY 0` để tắt). |
| **TC05** *(Fail-safe Rò Gas — QUAN TRỌNG NHẤT)* | Kéo biến trở `mq2` lên trên `60%` (chờ ~5 giây cho trung bình trượt `>= 1800`). Sau đó gõ `LIGHT 1` hoặc `FAN 1`. | Còi hú, `"relay_locked_by_gas":true`, Serial in `[FAIL-SAFE] CHẶN lệnh thay đổi...` — LED Relay giữ nguyên trạng thái! |
| **TC06** *(Fail-safe Cháy/Quá nhiệt)* | Kéo biến trở `mq2` về `0%` (tắt báo gas). Gạt công tắc `flame1` sang trái (hoặc tăng `DHT22 > 46°C`). | Còi hú, LED đỏ `Relay4_Khan` **TẮT** (`"emerg":false`), `"fire_alarm":true`. |
| **TC07** *(Mất Internet & LWT)* | Gõ `WIFI 0` vào Serial → gạt `flame1` kích cháy → sau đó gõ `WIFI 1`. | Khi mất mạng: còi & ngắt Relay 4 vẫn hoạt động tức thời, Serial in `[SPIFFS-BUFFER]`. Khi `WIFI 1`, ESP32 tự kết nối lại MQTT. |
| **TC08** *(Bảo mật MQTT TLS & ACL)* | Dùng công cụ `mosquitto_pub` hoặc MQTTX kết nối thử tới Broker thật cổng `1883` (không mật khẩu) và cổng `8883` (có TLS + user/pass). | Kết nối ẩn danh bị từ chối; kết nối đúng chứng thực TLS & đúng topic phòng mới được phép publish. |

---

## Bước 2B: Chạy đo kiểm định lượng tự động lặp `N = 10` lần (`BENCH`) cho Bảng 3.6

1. Khi mạch đang chạy trên Wokwi, gõ **`BENCH`** vào ô nhập lệnh bên dưới Serial Monitor rồi nhấn **Enter**.
2. Firmware sẽ tự động chạy lặp **10 lần (`N = 10`)**, đo bằng bộ đếm `micros()` và in ra bảng **Trung bình ± Độ lệch chuẩn (`TB ± ĐLC`)** cho 4 chỉ tiêu (`TC01` trễ `xQueue`, `TC02` lọc sạch `10/10` gai nhiễu, `TC05` trễ khóa Relay + bật còi Gas, `TC06` trễ ngắt kênh khẩn Relay 4).
3. Chụp ảnh màn hình bảng kết quả trên Serial Monitor và copy số liệu gửi cho Dương đổ thẳng vào **Bảng 3.6 (Mục 3.2)** và **Phụ lục C** của báo cáo!

---

## Bước 3: Xuất ảnh Flowchart thuật toán (30 giây)

1. Mở https://mermaid.live.
2. Copy toàn bộ nội dung file `docs/Flowchart_Thuat_Toan_Smart_Home.mmd` dán vào khung Code bên trái.
3. Bấm **Export PNG (High Resolution)** → gửi ảnh cho Dương để chèn làm **Hình 2.2** mới (hoặc phụ lục thuật toán Mục 2.2.2) vào Báo cáo!
