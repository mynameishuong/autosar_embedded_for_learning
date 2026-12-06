# AUTOSAR Classic · Cabin Fan ECU

Dự án mẫu bằng C11 để học AUTOSAR Classic qua một ECU quạt cabin. ECU nhận nhiệt độ và lệnh bật qua CAN, tính mức quạt, phát trạng thái định kỳ và trả lời truy vấn UDS. Bộ mô phỏng chạy bằng thời gian ảo trên PC. Bạn có thể sửa một tệp trace để thử mất tín hiệu, frame lỗi và phục hồi.

## Chạy trên Windows

Mở PowerShell trong thư mục `autosar`. Script dùng Python 3.9 trở lên và một trình biên dịch C11. Script tự tìm trình biên dịch trong PATH hoặc Zig qua gói Python `ziglang`. Máy dùng để xây dựng dự án đã có Python và Zig.

```powershell
python tools/project.py demo
python tools/project.py test
```

`demo` biên dịch và phát lại [kịch bản mẫu](scenarios/demo.trace). `test` chạy kiểm thử ECU, so sánh toàn bộ trace với [kết quả kỳ vọng](scenarios/demo.expected) và kiểm tra tham chiếu ARXML. File thực thi nằm trong `build/host/`. Dùng `python tools/project.py build` để chỉ biên dịch hoặc `python tools/project.py run scenarios/demo.trace` để chạy một tệp do bạn chọn.

## Xem từng bước trên trình duyệt

```powershell
python tools/project.py serve --port 8765
```

Mở [AUTOSAR Lab](http://127.0.0.1:8765/). Chọn **CAN / UDS** để xem frame Rx/Tx, duty và timeout tại từng tick. Chọn **Vòng driver** để thử nhiệt độ và cờ bật quạt trên Windows.

Chọn **Bootloader / OSEK** rồi **Bấm nguồn** để xem reset, kiểm tra image A/B, chuẩn bị VTOR/MSP/reset vector, khởi tạo application và chạy task. **Bản đồ nhớ và task** hiển thị địa chỉ Flash/RAM, giá trị sau startup, alarm và trạng thái task. Kịch bản có boot thử, fallback, rollback qua hai lần watchdog reset, bảo trì và recovery. [Hướng dẫn Bootloader, OSEK và memory mapping](docs/bootloader-osek.md).

- **Chạy một bước** thực thi một sự kiện C, lần lượt hiển thị các mốc source bên trong sự kiện. **Chạy tự động** tiếp tục các sự kiện theo tốc độ đã chọn.
- Tiến trình C chờ trước mỗi mốc được ghi. Block sáng theo đúng mốc đang xem và chỉ chuyển khi C báo mốc kế tiếp. Khi tạm dừng, nút **Thực thi mốc** cho C chạy đến điểm dừng tiếp theo.
- Đồ thị duty lấy từ output của sự kiện đã hoàn tất. Quạt minh họa thay đổi theo duty và mốc CAN tính theo thời gian ảo của kịch bản.
- **Lùi** hoặc chọn một sự kiện đã chạy để xem dữ liệu lịch sử. **Chạy lại** mở phiên C mới. **Chạy bộ test** thực thi suite hiện tại và hiển thị log.
- **Chi tiết luồng** hiển thị mốc xử lý đã ghi từ tiến trình C. Chọn một mốc để xem hàm, dữ liệu quan sát được và dòng source được tô sáng. **Phát luồng hàm** đọc lần lượt các mốc đã ghi của sự kiện đang xem.

Server chỉ lắng nghe trên loopback. Khi chạy từ terminal, nhấn `Ctrl+C` để dừng.

## Build bằng CMake

Nếu dùng CMake 3.20 trở lên với một trình biên dịch đã cấu hình, có thể build và chạy bộ kiểm thử theo cách này.

```powershell
cmake -S . -B build/cmake
cmake --build build/cmake --config Debug
ctest --test-dir build/cmake -C Debug --output-on-failure
```

## Thử một luồng CAN

Trong trace, mỗi dòng là `<ms> tick` hoặc `<ms> rx <CAN ID hex> <payload hex>`. Thời gian bắt đầu từ lúc ECU khởi động và tăng dần. Các dòng cùng thời điểm chạy theo thứ tự trong tệp. Dùng `-` cho payload rỗng và `#` cho chú thích. Đặt `tick` tại những thời điểm muốn chạy tác vụ định kỳ.

```text
0 tick
20 rx 321 4601
100 tick
320 rx 7E0 0322F201
400 tick
```

`46 01` tương ứng 30 °C và bật quạt. Tại 100 ms, ECU phát `19 01`, tức duty 25% và trạng thái OK. Tại 320 ms, UDS trả về `05 62 F2 01 01 01 00 00`, tức timeout đang hiện hữu và đã xuất hiện một lần. Tại 400 ms, ECU phát `00 02`, tức duty 0% và trạng thái TIMEOUT. Dòng `RX_REJECT` trong trace đánh dấu frame CAN bị ECU từ chối.

## Chạy vòng driver trên Windows

```powershell
python tools/project.py drivers
python tools/project.py drivers 40 1
python tools/project.py test
```

Lệnh `drivers` đưa nhiệt độ và enable qua radio mô phỏng, AES‑GCM, CAN/COM, journal flash và PWM. Panel giải mã phản hồi ở cuối vòng. Giá trị mặc định 30 °C và enable 1 cho duty 25%. Ví dụ 40 °C cho duty 75%. Các primitive Crypto dùng Windows CNG qua `bcrypt`. Flash image được giữ trong tiến trình để thử khởi tạo lại driver và phục hồi bản ghi.

Phần source host nằm ở [src/host](src/host/) và điểm vào ở [sim/driver_demo.c](sim/driver_demo.c). Bộ test Windows kiểm cả SHA‑256, HMAC‑SHA‑256, AES‑GCM, CSPRNG, job deferred, flash bị gián đoạn, radio FIFO, timing I/O và các profile bus.

Đọc [PDF đặc tả v2.1](docs/AUTOSAR_Classic_R22-11_Luong_va_API.pdf) từ trang 18 để theo dõi luồng driver và các đánh đổi, và từ trang 27 để tra danh mục module BSW R22-11. Chương Bootloader, OSEK và memory mapping bắt đầu ở trang 33. Hai trang 34–35 giải thích các phần của OSEK và tầng thực thi, trang 46–50 đi từ bản đồ Flash/RAM đến MemMap và linker script, trang 51 hướng dẫn đối chiếu trên web.

## Tệp để tra cứu

| Vị trí | Nội dung |
| --- | --- |
| [src](src/) và [include](include/) | Các module C và API để tích hợp ECU vào bộ mô phỏng khác |
| [config](config/) | Mô hình SWC ARXML R22-11 và DBC để xem định nghĩa dữ liệu và tín hiệu CAN |
| [scenarios](scenarios/) | Trace mẫu và kết quả kỳ vọng |
| [tests](tests/) | Kiểm thử hành vi ECU và kiểm thử trace |
| [docs/architecture.md](docs/architecture.md) | Kiến trúc, bản đồ CAN, DID và cách đưa mô hình vào quy trình tích hợp |
| [docs/bootloader-osek.md](docs/bootloader-osek.md) | Startup, quản lý image, Flash/RAM, linker, OSEK API và lịch chạy task |

Đây là mô hình học tập chạy trên PC. Runtime được viết tay với các module rút gọn. Để tích hợp lên ECU thật cần chọn MCU, toolchain và bộ AUTOSAR Classic phù hợp, sau đó cấu hình và sinh mã cho hệ thống đích.
# autosar_embedded_for_learning
