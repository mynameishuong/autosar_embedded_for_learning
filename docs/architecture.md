# Kiến trúc và giao tiếp ECU quạt cabin

AUTOSAR Classic chia phần mềm ECU thành Application, Runtime Environment (RTE) và Basic Software (BSW). SWC xử lý logic ứng dụng, RTE làm lớp giao tiếp, còn BSW đảm nhiệm các dịch vụ và truy cập phần cứng. AUTOSAR Adaptive dùng kiến trúc hướng dịch vụ với các functional cluster cho hệ thống vi xử lý. Dự án này triển khai luồng tín hiệu của Classic. [AUTOSAR Classic Platform](https://www.autosar.org/standards/classic-platform/) · [AUTOSAR Adaptive Platform](https://www.autosar.org/standards/adaptive-platform/)

```mermaid
flowchart LR
    Bus["CAN ảo trên PC"] <--> CanIf
    CanIf <--> PduR
    PduR <--> Com
    Com <--> Rte
    Rte <--> Fan["CabinFan SWC"]
    PduR <--> Dcm
    Dcm --> Dem
    Dcm --> Rte
    EcuM --> Com
    EcuM --> Dem
    EcuM --> Rte
```

| Module | Vai trò trong demo |
| --- | --- |
| EcuM | Khởi tạo trạng thái, xử lý thời gian ảo và phát status theo chu kỳ |
| CanIf và PduR | Kiểm tra frame CAN cổ điển rồi định tuyến dữ liệu giữa CAN, Com và Dcm |
| Com | Giải mã lệnh, kiểm tra deadline và đóng gói status |
| Rte | Cập nhật giá trị mô phỏng trao đổi giữa SWC và Com |
| CabinFan SWC | Tính duty dựa trên nhiệt độ, lệnh bật và chất lượng tín hiệu |
| Dem | Lưu trạng thái timeout hiện tại và đếm số lần ghi nhận, bão hòa ở 255 |
| Dcm | Xử lý UDS ReadDataByIdentifier qua ISO-TP Single Frame |

## CAN

Hai frame ứng dụng dùng CAN cổ điển 11 bit. Có thể import [CabinFan.dbc](../config/CabinFan.dbc) vào công cụ CAN hỗ trợ DBC.

| ID | Hướng so với ECU | DLC | Byte 0 | Byte 1 |
| --- | --- | --- | --- | --- |
| `0x321` | RX | 2 | Giá trị raw 0–165, nhiệt độ °C = raw − 40 | Bit 0 bật quạt, bit 1–7 bằng 0 |
| `0x322` | TX | 2 | Duty từ 0 đến 100% | `0` WAITING, `1` OK, `2` TIMEOUT |

Khi lệnh hợp lệ và quạt được bật, duty bằng 0% ở 25 °C trở xuống, 100% ở 45 °C trở lên và tăng 5 điểm phần trăm mỗi °C trong khoảng giữa. Duty bằng 0% nếu quạt bị tắt, đang chờ lệnh hoặc đã timeout.

Deadline xảy ra sau 300 ms kể từ lệnh hợp lệ gần nhất, tính từ lúc khởi động nếu ECU vẫn đang chờ lệnh. Frame sai không làm mới deadline. Một lệnh hợp lệ khôi phục trạng thái OK và bộ đếm timeout vẫn giữ các lần đã ghi nhận trong phiên mô phỏng. Nếu lệnh đến đúng deadline, ECU ghi nhận timeout trước rồi xử lý lệnh.

Status được phát ở tick đầu tiên và sau đó theo các mốc 100 ms tính từ lúc khởi tạo. Khi bỏ qua nhiều mốc tick, bộ mô phỏng phát một status hiện tại ở lần tick kế tiếp. Truy vấn chẩn đoán áp dụng deadline tại thời điểm nhận truy vấn.

## Chẩn đoán UDS

CAN ID yêu cầu là `0x7E0` và ID phản hồi là `0x7E8`. ISO-TP Single Frame dùng byte đầu để chỉ độ dài payload. Frame phản hồi có 8 byte và đệm 0.

| SID/DID | Payload CAN ví dụ | Dữ liệu trả về |
| --- | --- | --- |
| `22 F2 00` | `03 22 F2 00` | Duty và trạng thái tín hiệu |
| `22 F2 01` | `03 22 F2 01` | Cờ timeout 0/1 và số lần timeout |

Phản hồi dương dùng SID `0x62`. Phản hồi âm có dạng `7F <SID> <NRC>`. NRC là `0x11` nếu SID ngoài phạm vi demo, `0x13` nếu độ dài UDS sai hoặc `0x31` nếu DID chưa được hỗ trợ. ECU bỏ qua ISO-TP có header hoặc độ dài sai. Số đếm trong Dem nằm trong RAM và được khởi tạo lại khi ECU reset.

## Mô hình SWC

[CabinFan.arxml](../config/CabinFan.arxml) mô tả kiểu dữ liệu, port sender-receiver và runnable của SWC theo AUTOSAR R22-11. SWC nhận nhiệt độ đã giải mã, lệnh bật quạt và trạng thái input rồi cung cấp duty. TimingEvent gọi runnable mẫu `CabinFan_Run` mỗi 100 ms trong mô hình. Runtime trên PC dùng `Rte_RunCabinFan` và `CabinFan_CalculateDuty` để cập nhật giá trị tại tick hoặc khi nhận dữ liệu.

Dùng `python tools/check_arxml.py` để kiểm tra đường dẫn tham chiếu và kiểu đích trong mô hình. Để kiểm tra XSD trên Windows, tải gói schema R22-11 và giải nén `AUTOSAR_00051.xsd` với `xml.xsd` vào cùng thư mục. [Gói XML Schema R22-11](https://www.autosar.org/fileadmin/standards/R22-11/FO/AUTOSAR_MMOD_XMLSchema.zip) · [Software Component Template R22-11](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_TPS_SoftwareComponentTemplate.pdf)

```powershell
powershell -NoProfile -ExecutionPolicy RemoteSigned -File .\tools\Check-ArxmlSchema.ps1 -SchemaDirectory 'C:\path\to\schema'
```

## Tích hợp lên ECU

1. Xác định MCU, CAN controller, bộ AUTOSAR Classic và phiên bản ARXML mà bộ công cụ đích hỗ trợ.
2. Dùng mô hình SWC để thiết kế interface và kết nối tín hiệu hệ thống. Tạo ECU Extract với mapping từ SWC sang ECU, tín hiệu CAN và cấu hình PDU của thiết bị.
3. Cấu hình OS, RTE và BSW theo ECU Extract. Sinh mã và tích hợp driver CAN, CanTp, Dem và Dcm của bộ công cụ đã chọn.
4. Tích hợp logic quạt từ `cabin_fan.c` vào runnable đã sinh. Ánh xạ ngõ ra duty sang thiết bị đích nếu hệ thống có phần cứng điều khiển quạt.
5. Chạy lại kịch bản CAN với mô hình SIL hoặc HIL. Đối chiếu thời gian thực, timeout, phản hồi UDS và cơ chế lưu lỗi trên thiết bị.

Luồng này dựa trên quy trình cấu hình và sinh mã của Classic Platform. [AUTOSAR Classic Platform Workflow](https://www.autosar.org/standards/classic-platform/)
