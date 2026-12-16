# IoT trong đời sống sinh viên — Mô hình Smart Home & Smart Campus (Nhóm 06 – IT6217)

Kho lưu trữ mã nguồn nguyên mẫu học tập, sơ đồ mô phỏng mạch trên **Wokwi**, sơ đồ thuật toán và tài liệu kiểm thử cho Bài tập lớn học phần **Nhập môn về kỹ thuật (`IT6217`)**.

- **Trường:** Trường Công nghệ Thông tin và Truyền thông – Đại học Công nghiệp Hà Nội (HaUI)
- **Lớp / Lớp học phần / Khóa:** `KHMT02` – `20261IT6217002` – Khóa `K21` – **Nhóm 06**
- **Thời gian bắt đầu:** `29/09/2026`
- **Giảng viên hướng dẫn:** Thầy Nhữ Văn Kiên
- **Thành viên:**
  1. Trần Mạnh Dũng *(Nhóm trưởng)*
  2. Vũ Thị Duyên
  3. Hoàng Tùng Dương
  4. Phạm Trường Giang
  5. Trần Nguyên Dũng

---

## 1. Cấu trúc kho lưu trữ

```text
github_smart_home_nhom6/
├── README.md                                  # Tổng quan dự án, bảng GPIO, BOM & hướng dẫn nhanh
├── firmware/
│   └── smart_home_esp32.ino                   # Mã nguồn ESP32 + FreeRTOS 2 nhân (khớp Hình 2.1 & Mục 2.2.2)
├── wokwi/
│   ├── diagram.json                           # Sơ đồ nối dây chuẩn Wokwi (11 chân GPIO không xung đột)
│   └── libraries.txt                          # Thư viện cần thiết cho Wokwi / Arduino IDE
└── docs/
    ├── Flowchart_Thuat_Toan_Smart_Home.mmd    # Mã nguồn sơ đồ khối thuật toán (Mermaid)
    └── Huong_dan_chay_Wokwi_va_Test_Cases.md  # Hướng dẫn chạy mô phỏng & chụp bằng chứng TC01–TC08
```

---

## 2. Phân bổ 11 chân GPIO trên ESP32 NodeMCU-32S (đồng bộ Hình 2.1)

| Chân ESP32 | Hướng / Kênh | Thiết bị / Cảm biến | Vai trò & Lưu ý an toàn |
| :--- | :--- | :--- | :--- |
| `GPIO 4` | Digital (1-Wire) | `DHT22` (AM2302) | Đo nhiệt độ, độ ẩm (chu kỳ `>= 2 giây`, lọc `NaN`) |
| `GPIO 13` | Digital IN | `PIR HC-SR501` | Phát hiện hiện diện (tự bật/tắt đèn & chống trộm vắng nhà) |
| `GPIO 27` | Digital IN (`INPUT_PULLUP`) | Cảm biến lửa hồng ngoại IR | Tích cực mức `LOW`, kết hợp quá nhiệt `> 45°C` |
| `GPIO 34` | `ADC1_CH6` | `MQ-2` Analog | Phát hiện rò khí gas/khói (qua cầu phân áp `5V -> 3.3V`, lọc trung bình trượt `N = 10`) |
| `GPIO 35` | `ADC1_CH7` | Quang trở `LDR` Analog | Đo mức sáng tương đối (chọn Analog để tránh xung đột `I2C GPIO 21/22`) |
| `GPIO 18` | Digital OUT | `Relay 1` (Đèn chiếu sáng) | Điều khiển tự động / thủ công |
| `GPIO 19` | Digital OUT | `Relay 2` (Quạt làm mát) | Điều khiển theo vùng trễ Hysteresis (`> 30°C` bật, `< 27°C` tắt) |
| `GPIO 21` | Digital OUT | `Relay 3` (Ổ cắm phụ trợ) | Điều khiển từ xa qua App/MQTT |
| `GPIO 22` | Digital OUT | `Relay 4` (Kênh ngắt khẩn) | Tự ngắt khi cháy/quá nhiệt **và KHÔNG có rò gas** |
| `GPIO 23` | Digital OUT | Còi Piezo 5V | Cảnh báo cục bộ độc lập hoàn toàn với Wi-Fi/Internet |
| `GPIO 25` | PWM / IR TX | `IR Blaster` (Tùy chọn) | Phát tín hiệu hồng ngoại điều khiển điều hòa |

---

## 3. Điểm nhấn kỹ thuật & An toàn Fail-safe

- **Kiến trúc đa nhiệm FreeRTOS 2 nhân:**
  - `Core 1` (ưu tiên cao): Đọc cảm biến, lọc nhiễu trung bình trượt (`N = 10`), thực thi luật an toàn cục bộ ngay cả khi mất Internet.
  - `Core 0`: Duy trì Wi-Fi, giao tiếp `MQTT` (`campus/v1/home/{room_id}/...`, `QoS 1` cho cảnh báo, `LWT` cho trạng thái sống/chết) thông qua hàng đợi `xQueueOverwrite`.
- **Tách biệt 2 nhánh sự cố an toàn (Fail-safe):**
  - **Nhánh [1] – Nghi rò rỉ khí Gas (`ADC >= 1800`):** Hú còi tại chỗ + **KHÓA CỨNG toàn bộ lệnh đóng/ngắt Relay** (`relayLocked = true`) để tránh phát sinh tia lửa điện tại tiếp điểm cơ khí.
  - **Nhánh [2] – Cháy / Quá nhiệt (`> 45°C` hoặc tia lửa) khi KHÔNG có Gas:** Hú còi tại chỗ + ngắt kênh tải khẩn cấp `Relay 4 (GPIO 22)` và đẩy cảnh báo `QoS 1`.
- **Dự toán chi phí nguyên mẫu (BOM):** ~`555.000 VNĐ` (công suất đỉnh ước tính `790 mA / 3,95 W`, nguồn Adapter `5V/2A = 10 W` dư tải `> 2` lần).

---

## 4. Hướng dẫn chạy mô phỏng nhanh trên Wokwi

1. Truy cập https://wokwi.com/projects/new/esp32.
2. Copy nội dung `firmware/smart_home_esp32.ino` dán vào tab **`sketch.ino`**.
3. Copy nội dung `wokwi/diagram.json` dán vào tab **`diagram.json`**.
4. Tạo tab **`libraries.txt`** (hoặc dùng Library Manager) và dán nội dung từ `wokwi/libraries.txt`.
5. Bấm nút **Play (màu xanh)** → xem chi tiết các bước chạy kiểm thử `TC01–TC08` tại [docs/Huong_dan_chay_Wokwi_va_Test_Cases.md](docs/Huong_dan_chay_Wokwi_va_Test_Cases.md).

> **Lưu ý an toàn:** Đây là nguyên mẫu học tập và mô phỏng trên nguồn DC thấp áp; mọi thử nghiệm với lưới điện xoay chiều 220 VAC cần thiết bị đóng cắt, bảo vệ đạt chuẩn và có sự giám sát chuyên môn.
