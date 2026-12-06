# AUTOSAR Classic · Cabin Fan ECU

Cabin Fan ECU là dự án mô phỏng bằng **C11** để thực hành kiến trúc **AUTOSAR Classic R22-11** trên PC. ECU nhận nhiệt độ và lệnh bật quạt, tính duty PWM, phát trạng thái định kỳ và trả dữ liệu chẩn đoán. Dự án có hai demo để quan sát đường đi của dữ liệu, thử lỗi và đối chiếu kết quả với trace.

## Mục tiêu

- Theo dõi tín hiệu CAN đi qua CanIf, PduR, COM và RTE đến runnable ứng dụng, rồi quay lại bus dưới dạng frame trạng thái.
- Quan sát cách COM phát hiện mất tín hiệu, DEM ghi nhận timeout và DCM trả trạng thái qua UDS ReadDataByIdentifier.
- Thử một vòng tích hợp có Crypto, wireless, flash và PWM, từ khi panel gửi lệnh đến khi panel giải mã được phản hồi của ECU.

## Luồng hoạt động

### Demo CAN và UDS

| Giao diện | Hành vi |
| --- | --- |
| CAN Rx `0x321` | Nhận nhiệt độ và cờ bật quạt. Lệnh hợp lệ làm mới deadline. |
| CAN Tx `0x322` | Phát duty 0–100% và trạng thái WAITING, OK hoặc TIMEOUT theo chu kỳ 100 ms. |
| Timeout 300 ms | Đưa duty về 0%, ghi nhận sự kiện trong DEM và phục hồi khi có lệnh hợp lệ mới. |
| UDS `0x22` | DID `0xF200` trả duty và trạng thái tín hiệu. DID `0xF201` trả cờ timeout và số lần ghi nhận. |

Ví dụ, lệnh CAN `321 46 01` tương ứng 30 °C và bật quạt. ECU phát `322 19 01` với duty 25% và trạng thái OK. Kịch bản mẫu cũng kiểm tra frame sai, timeout, truy vấn DID và phục hồi. [Kịch bản CAN/UDS](../scenarios/demo.trace)

### Demo tích hợp driver

```mermaid
flowchart LR
    Panel["Panel"] --> Seal["Csm → CryIf → AES-GCM"]
    Seal --> Radio["Radio FIFO"]
    Radio --> Open["ECU xác thực và giải mã"]
    Open --> Fan["CAN → COM → RTE → CabinFan"]
    Fan --> Flash["Journal flash và đọc lại"]
    Flash --> Pwm["PWM host"]
    Pwm --> Reply["Mã hóa và gửi phản hồi"]
    Reply --> Panel
```

Demo thử một gói sai tag trước khi xử lý lệnh hợp lệ. Với đầu vào 40 °C và enable 1, ECU tính duty 75%, ghi và đọc lại bản ghi flash, cấu hình PWM rồi gửi trạng thái về panel. Crypto dùng **Windows CNG** cho SHA‑256, HMAC‑SHA‑256, AES‑128‑GCM và sinh số ngẫu nhiên. Journal dùng hai sector và HMAC để xác minh bản ghi khi đọc lại. [Trace mặc định ở 30 °C](../scenarios/drivers.expected)

## Bố cục source

| Vị trí | Nội dung |
| --- | --- |
| [src](../src/) và [include](../include/) | ECU runtime, logic SWC và giao diện C. |
| [src/host](../src/host/) | Crypto, flash/EEPROM, radio, các profile bus, timing MCU, I/O và CDD tachometer. |
| [sim/driver_demo.c](../sim/driver_demo.c) | Điểm vào và thứ tự gọi API của vòng tích hợp driver. |
| [CabinFan.arxml](../config/CabinFan.arxml) và [CabinFan.dbc](../config/CabinFan.dbc) | Mô hình SWC và định nghĩa tín hiệu CAN. |
| [scenarios](../scenarios/) và [tests](../tests/) | Dữ liệu demo, trace kỳ vọng và kiểm thử C. |

## Chạy và kiểm thử

Mở PowerShell trong thư mục `autosar`. Cần Python 3.9 trở lên và trình biên dịch C11. Demo tích hợp driver dùng Windows CNG.

```powershell
python tools/project.py demo
python tools/project.py drivers 40 1
python tools/project.py test
```

Bộ test kiểm tra 7 nhóm hành vi ECU và 10 nhóm hành vi driver, gồm vector Crypto, khôi phục sau ghi flash bị gián đoạn, radio đầy hàng đợi và timing I/O. Lệnh `test` còn đối chiếu hai trace với kết quả kỳ vọng và kiểm tra tham chiếu ARXML. [Hướng dẫn build](../README.md)

## Phạm vi hiện tại

Đây là mô hình học tập chạy trên PC với CAN và radio mô phỏng. Flash image được giữ trong tiến trình để kiểm tra phục hồi sau khi khởi tạo lại driver. Danh mục trong PDF đối chiếu 109 mục AUTOSAR BSW với phần source tương ứng. Những mục ghi **Tham chiếu** đang ở mức tài liệu. Triển khai lên ECU thật cần chọn MCU, phần cứng giao tiếp và bộ MCAL/BSW đích.

[PDF đặc tả luồng và API](AUTOSAR_Classic_R22-11_Luong_va_API.pdf) · [Kiến trúc CAN và UDS](architecture.md)

Run thêm virtualize thì sẽ dùng: 
python tools/project.py serve --port 8765