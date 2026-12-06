# Từ cấp nguồn đến Cabin Fan ECU

Bootloader chọn firmware để chạy. Startup chuẩn bị môi trường C của image. OS chọn task tiếp theo. Memory mapping quyết định mã và dữ liệu của cả ba phần nằm ở đâu. Chương này đi theo thứ tự CPU thực thi và đối chiếu mỗi phần với code của Cabin Fan ECU.

```mermaid
flowchart LR
    A["Reset MCU"] --> B["Bootloader"] --> C["App startup"] --> D["OSEK OS"] --> E["Task và CAN"]
```

| Câu hỏi | Phần nên đọc |
| --- | --- |
| OSEK OS, COM, NM và OIL làm gì? Ai gọi ai trên ECU? | OSEK/VDX và các tầng thực thi |
| Nhấn nguồn thì mã nào chạy trước? Khi nào app được chạy? | Reset, bàn giao image, quản lý firmware và app startup |
| Vì sao RxTask chờ? Vì sao ComTask chạy trước HealthTask? | OS port và ngắt, kernel, bảng API, counter, resource, cấu hình và trace |
| Tại sao `.data` có cả địa chỉ Flash lẫn RAM? `MemMap` làm gì? | Bản đồ địa chỉ, bảng vector, section, MemMap và linker |
| Mở web kiểm chứng và đưa thiết kế lên MCU như thế nào? | Quan sát source trực tiếp và kiểm thử trên ECU đích |

### Chạy thử ngay

Tại thư mục `autosar`, chạy server rồi mở [AUTOSAR Lab](http://127.0.0.1:8765/). Chọn **Bootloader / OSEK → Thử image mới tại B → Bấm nguồn**. Dùng **Tạm dừng → Thực thi mốc** để xem đến dòng C nào. Chọn **Bản đồ nhớ và task** để đối chiếu snapshot.

```powershell
python tools/project.py serve --port 8765
python tools/project.py boot trial
python tools/project.py boot rollback
python tools/project.py test
```

> Lab thực thi C trên Windows. Flash/RAM và bộ thanh ghi Cortex-M là giá trị mô phỏng. `HostOs` dùng counter ảo và callback C. Các ví dụ linker và OIL dành cho phần tích hợp ECU đích.

## OSEK/VDX và các phần của bộ chuẩn

OSEK/VDX cung cấp giao diện cho hệ thống nhúng ô tô. Khi nói “layer OSEK”, cần biết đang nói đến phần nào của bộ chuẩn và thành phần nào trên đường thực thi. Bảng này tra theo trách nhiệm của từng đặc tả. [ISO 17356-2](https://www.iso.org/standard/33007.html), [ISO 17356-6](https://www.iso.org/standard/40080.html).

| Phần | Là gì và dùng để làm gì | Liên hệ AUTOSAR Classic và lab |
| --- | --- | --- |
| **OS** | Đặc tả RTOS cho task, ưu tiên, event, resource, counter, alarm, ISR và hook. Chọn task nào được CPU và tại thời điểm nào. | AUTOSAR OS kế thừa các khái niệm OSEK. Lab diễn tập một phần qua `HostOs_*`. |
| **COM** | Đặc tả dịch vụ truyền thông hướng message, chuyển dữ liệu và thông báo ứng dụng. Có thể phối hợp OS để đánh thức xử lý. | Classic dùng AUTOSAR COM và tuyến cấu hình riêng qua PduR, CanIf, driver. `Com_RxIndication()` trong lab minh họa giải mã tín hiệu theo tuyến Classic. |
| **NM** | Đặc tả quản lý trạng thái mạng và sự phối hợp giữa các node, ví dụ khi mạng hoạt động hoặc chuẩn bị ngủ. | Classic có Nm, module NM theo bus và ComM cho điều phối chế độ. Boot demo chạy trên bus mô phỏng đang sẵn sàng. |
| **OIL** | OSEK Implementation Language. Mô tả task, cấu hình OS và đối tượng cần sinh code khi build. | AUTOSAR Classic thường cấu hình OS qua ECUC/ARXML. Lab dùng mảng `task_config[]` và khai báo alarm trong `InitTask`. |
| **Binding** | Quy định cách OS, COM và NM tương tác nhất quán ở giao diện. | Khi tích hợp Classic, đọc hợp đồng của module và cấu hình ECU đích để xác định context, notifier và ID. |

### Vì sao dùng kiểu OS này?

Priority, task, event và alarm được biết khi cấu hình, nên có thể lập ngân sách CPU và stack trước khi chạy. Dùng bare metal superloop giúp giảm chi phí OS, đổi lại vòng lặp phải tự điều phối deadline và công việc bất đồng bộ. Một RTOS tổng quát có thể cung cấp queue và thread linh hoạt, còn tích hợp theo OSEK/AUTOSAR có lợi khi dự án đã dùng generator, cấu hình tĩnh và hệ sinh thái BSW. [OSEK OS 2.2.3](https://www.osek-vdx.org/mirror/os223.pdf#page=13), [AUTOSAR OS R22-11](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_SWS_OS.pdf#page=18).

## Các tầng thực thi từ MCU đến SWC

Theo dõi một frame CAN đến ECU. Tầng dưới phát sinh interrupt và chuyển dữ liệu lên. OS cấp CPU cho task. BSW định tuyến và giải mã. RTE giao tín hiệu cho logic ứng dụng. Cấu hình build nối các tầng bằng vector, priority, PDU ID, signal ID và mapping runnable.

```mermaid
flowchart LR
    A["CAN và NVIC"] --> B["ISR và driver"] --> C["Task do OS lập lịch"] --> D["BSW và RTE"] --> E["Runnable quạt"]
```

| Tầng | Sở hữu gì và vì sao cần | Dấu vết trong project |
| --- | --- | --- |
| **MCU và ngoại vi** | CPU, clock, timer, CAN controller, NVIC và RAM. Thanh ghi mô tả nguồn ngắt, thời điểm và dữ liệu vào. | Frame giả lập và `HostOs_Advance()` thay nguồn CAN/timer. |
| **Startup và OS port** | Startup dựng vector, stack, dữ liệu C. Port liên kết kernel với interrupt, timer và cơ chế lưu/khôi phục context của CPU. | `Boot_InitRam()` và `Boot_PrepareHandoff()` mô hình hóa startup. Host gọi callback trên stack tiến trình. |
| **MCAL và driver** | Điều khiển thanh ghi và ngoại vi cụ thể. CAN Driver xử lý FIFO, cờ IRQ và gửi/nhận frame. | `app.can_irq` mô phỏng báo nhận từ driver. |
| **ECU Abstraction** | CanIf che chi tiết controller và tuyến phần cứng, cung cấp giao diện tới dịch vụ trên. | `CanIf_Receive()` kiểm frame mà task đưa vào. |
| **Kernel OS** | Quản lý task, priority, event, resource và thời gian. OS thuộc BSW System Services và lập lịch thực thi qua các tầng. | `HostOs_Dispatch()`, `HostOs_SetEvent()`, `HostOs_SetRelAlarm()`. |
| **BSW Services** | EcuM quản lý trạng thái ECU, BswM điều phối mode. PduR định tuyến, COM xử lý signal, DEM báo lỗi, DCM xử lý UDS. | `Autosar_Init()`, `PduR_*`, `Com_*`, `Dem_*`, `Dcm_*`. |
| **RTE** | Nối port và dữ liệu của SWC với môi trường thực thi. Generator ánh xạ runnable vào task theo cấu hình. | `Rte_RunCabinFan()` chọn dữ liệu cho thuật toán. |
| **SWC và runnable** | Runnable thực hiện thuật toán nghiệp vụ và đọc/ghi giao diện do RTE cung cấp. OS task có thể chạy nhiều runnable theo cấu hình. | `CabinFan_CalculateDuty()` tính duty từ nhiệt độ, enable và trạng thái tín hiệu. |

> **Task** là đơn vị lập lịch của OS. **Runnable** là đơn vị thực thi bên trong SWC. Một task `ComTask` có thể gọi BSW và dẫn đến runnable, nhưng các trạng thái `READY`, `RUNNING`, `WAITING` gắn với task.

Nguồn [AUTOSAR Layered Software Architecture R22-11](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_EXP_LayeredSoftwareArchitecture.pdf#page=39), [RTE](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_SWS_RTE.pdf), [EcuM](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_SWS_ECUStateManager.pdf). Code [sim/boot_demo.c](../sim/boot_demo.c), [src/ecum.c](../src/ecum.c).

## Reset, bootloader và bàn giao image

Bootloader là firmware chạy sớm để thiết lập điều kiện tối thiểu, kiểm tra tính hợp lệ của image và quyết định tiếp tục boot hay giữ chế độ bảo trì. Trên Cortex-M, MCU quyết định vùng Flash/ROM nào xuất hiện ở địa chỉ vector lúc reset. [Arm CMSIS Startup](https://arm-software.github.io/CMSIS_6/latest/Core/startup_c_pg.html).

| Thứ tự | ECU đích cần xử lý | Mốc C trong lab |
| --- | --- | --- |
| **1. Cấp nguồn hoặc reset** | CPU đọc word MSP ban đầu và địa chỉ reset handler từ bảng vector boot. Ghi nhận reset cause để xử lý power-on, watchdog, warm reset hoặc brownout. | `run()` phát `boot.power_on`. |
| **2. Boot C runtime** | Chuẩn bị stack và vùng RAM/ECC theo MCU. Khởi tạo clock/watchdog cần thiết, nạp `.data`, zero `.bss`. Thứ tự `SystemInit()` và runtime theo startup của SDK. | `Boot_InitRam()` ghi `.data = 0xB001`, `.bss = 0`. |
| **3. Kiểm tra image** | Đọc metadata trong vùng cố định. Kiểm tra ranh giới trước khi dùng offset, vector, version và cơ chế xác thực. Xét yêu cầu bảo trì và chính sách trial. | `Boot_CheckImage()` kiểm tra slot, MSP, reset vector và HMAC. `Boot_Select()` trả slot và lý do. |
| **4. Chuẩn bị bàn giao** | Chốt lượt trial trong metadata. Hai image cần hợp đồng về clock, watchdog, interrupt mask, DMA, pending IRQ, privilege và MPU/cache. Dừng nguồn hoạt động chưa bàn giao. | `Boot_PrepareHandoff()` tăng lượt B và trả giá trị VTOR, MSP, reset vector. |
| **5. Chuyển quyền** | Với lõi có VTOR, cập nhật vector base theo yêu cầu căn chỉnh. Dùng đoạn thấp tầng của SDK để nạp MSP và chuyển tới App Reset_Handler, tuân thủ barrier và trạng thái CPU theo port. | `application()` phát `app.reset_handler`; app C runtime ghi `.data = 0xCAFE`, `.bss = 0`. |

### Hợp đồng handoff cần xác nhận

- **Đầu vào app** gồm slot đang chạy, trạng thái reset, vị trí vector và vùng RAM/stack. Định nghĩa rõ bên nào sở hữu mỗi ngoại vi sau bàn giao.
- **CPU và IRQ** cần vector hợp lệ trước khi bật nguồn ngắt. Sau khi thay MSP, đoạn nhảy không được còn phụ thuộc C stack frame của bootloader. Chuyển quyền qua hàm thấp tầng của port hoặc startup vendor.
- **Watchdog** cần biết ai refresh và giới hạn thời gian trong suốt boot. Lỗi xác thực, số lượt thử hết và yêu cầu bảo trì là ba lý do khác nhau để thay đổi đường chạy.

Nguồn [Arm CMSIS NVIC và vector](https://arm-software.github.io/CMSIS_6/latest/Core/group__NVIC__gr.html), [Arm CMSIS Core Registers](https://arm-software.github.io/CMSIS_6/latest/Core/group__Core__Register__gr.html). Code [src/host/boot_model.c](../src/host/boot_model.c).

## Quản lý firmware, bảo trì và khôi phục

A/B giữ hai firmware có thể boot. Bản mới ở slot ứng viên. Sau khi xác thực, bootloader cho chạy thử với số lượt giới hạn. Application chỉ xác nhận khi đủ điều kiện health. Metadata giúp lần reset tiếp theo biết image đang ở giai đoạn nào.

```mermaid
flowchart LR
    A["Staging vào slot rảnh"] --> B["Verify và đánh dấu candidate"] --> C["Boot thử và ghi lượt"] --> D["Health check"] --> E["Confirmed hoặc rollback"]
```

| Kịch bản | Diễn biến và điểm quan sát trong lab |
| --- | --- |
| `trial` | B hợp lệ. Tăng `attemptsB` từ 0 lên 1 trước handoff. Tại 100 ms, `HealthTask` thấy ECU đã init, COM có mẫu và CAN đã phát `0x322`, rồi xác nhận B và xóa bộ đếm. |
| `fallback` | Payload B thay đổi nên kiểm tra HMAC thất bại. A hợp lệ và đã xác nhận được chọn ngay. |
| `rollback` | B xác thực thành công ở cả hai lượt, watchdog reset được mô phỏng trước khi xác nhận. `BootStore` giữ số lần 1 rồi 2. Lần chọn kế tiếp chạy A. |
| `maintenance` | Yêu cầu bảo trì được xét trước tìm image. Tiến trình giữ quyền tại bootloader. |
| `recovery` | A và B đều lỗi xác thực. Không có handoff, VTOR app và task chưa được khởi tạo. |

### Thiết kế cơ chế cập nhật

| Quyết định | Lợi ích và chi phí |
| --- | --- |
| A/B chạy trực tiếp | Quay về nhanh và giữ image active khi cập nhật. Cần hai slot và chiến lược link đúng địa chỉ. |
| Slot cố định + staging/swap | Giữ một địa chỉ link cho app. Bổ sung thời gian ghi và logic recover khi mất nguồn giữa swap. |
| Một slot + recovery riêng | Tiết kiệm Flash cho app. Khi cài đặt thất bại, cần nạp lại qua recovery trước khi trở về vận hành. |
| CRC, HMAC hoặc chữ ký | CRC bắt lỗi ngẫu nhiên. HMAC dùng khóa đối xứng được bảo vệ. Chữ ký cho phép ECU xác minh bằng trust anchor, còn private key nằm phía phát hành. |

Ngân sách thử và version floor cần được phối hợp để ECU còn đường khôi phục được tin cậy. Giữ metadata theo giao thức chịu mất nguồn, chẳng hạn hai bản có generation và dấu commit. Kiểm thử cắt nguồn ở lúc erase, program, verify, commit và confirm. Lab dùng khóa fixture HMAC-SHA-256 qua CNG và giữ metadata trong RAM của phiên. **Bấm nguồn** trên web tạo fixture mới. Code [Boot_Select và Boot_Confirm](../src/host/boot_model.c).

## Khởi tạo application trước task đầu tiên

App bắt đầu ở reset handler của image vừa chọn. Thiết lập điều kiện theo dependency, rồi mới cho ngoại vi và task xử lý dữ liệu. Một ECU đích có thể sắp xếp các pha khác nhau theo EcuM, OS, MCAL và cấu hình generator. [AUTOSAR EcuM R22-11](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_SWS_ECUStateManager.pdf).

| Pha | Phải sẵn sàng gì | Khi thiếu dễ thấy gì |
| --- | --- | --- |
| **App startup C** | Vector và stack hợp lệ. `.data` đã copy, `.bss` đã zero, vùng giữ qua reset xử lý theo reset cause. | Lỗi trước `main`, global có dữ liệu rác, nhảy sai vector. |
| **Tài nguyên nền** | Clock, pin, watchdog, nguồn timer, cấu hình RAM/MPU/ECC và interrupt theo vendor. Giữ output ở trạng thái an toàn cho đến khi đủ điều kiện. | Timer sai chu kỳ, IRQ chạy quá sớm, CAN controller không ở mode thích hợp. |
| **`StartOS(AppMode)`** | Cấu hình OS đã link. AppMode chọn các đối tượng autostart. OS port đã có vector/counter phù hợp. | OS không cấp CPU cho task mong muốn hoặc chạy nhầm tập autostart. |
| **Task autostart và dịch vụ** | Khởi tạo module, callback, queue, route, mode, RTE và BSW theo dependency. Chỉ mở nhận dữ liệu khi consumer và buffer sẵn sàng. | Mất frame đầu, thông báo sai object, buffer còn rỗng. |
| **Vận hành và health** | Event/alarm đã được thiết lập. Đủ input, truyền trạng thái được và kiểm tra các điều kiện health của ECU. | Ảnh thử khởi động nhưng chưa đủ điều kiện confirm. |

### Trình tự `InitTask` trong lab

```c
Autosar_Init(&demo->ecu, os->now_ms, receive_tx, demo);
demo->ecu_ready = true;
demo->ok = HostOs_ActivateTask(os, RX) == HOST_OS_OK &&
           HostOs_SetRelAlarm(os, 0, COM, 100, 100, 0) == HOST_OS_OK &&
           HostOs_SetRelAlarm(os, 1, HEALTH, 100, 0, 0) == HOST_OS_OK;
(void)HostOs_TerminateTask(os);
```

`Autosar_Init()` đặt cấu trúc `AutosarEcu` về 0, gắn callback TX và chốt thời điểm bắt đầu. `HostOs_Start()` kích hoạt `InitTask`, task này tạo `RxTask` và hai alarm. Sau khi `InitTask` terminate, `RxTask` chạy một lượt, thấy mask rỗng và chuyển WAITING. Code [init_task và application](../sim/boot_demo.c), [Autosar_Init](../src/ecum.c).

## OS port và ngắt

OS port là phần phụ thuộc CPU của kernel. Nó thiết lập cơ chế vào/ra interrupt, nguồn tick, lưu context và khôi phục stack khi scheduler đổi task. Driver quản lý thanh ghi ngoại vi, đọc dữ liệu và báo việc cần xử lý. Các ưu tiên do NVIC áp dụng cho IRQ và priority do scheduler áp dụng cho task thuộc hai miền cấu hình. [Arm CMSIS NVIC](https://arm-software.github.io/CMSIS_6/latest/Core/group__NVIC__gr.html).

| Context | Vai trò và API cần nhớ |
| --- | --- |
| **ISR Category 1** | Xử lý nhanh ở mức phần cứng. Không dùng API quản lý task/event của OS. Các API điều khiển ngắt có ngoại lệ theo ma trận call level. |
| **ISR Category 2** | Đi qua wrapper OS. Có thể gọi dịch vụ được phép như `ActivateTask` hoặc `SetEvent`. Khi ISR kết thúc, OS xét dispatch nếu context và chính sách cho phép. |
| **Task context** | Giải mã, điều phối và chạy thuật toán. EXTENDED task có thể `WaitEvent`. Công việc tốn thời gian nên được chuyển khỏi ISR. |

### CAN RX từ ngắt đến runnable

```mermaid
flowchart LR
    A["CAN IRQ"] --> B["Đọc FIFO và báo RX"] --> C["SetEvent cho RxTask"] --> D["OS dispatch"] --> E["Xử lý frame trong task"]
```

1. Đăng ký ISR và ưu tiên theo cấu hình. ISR đọc frame hoặc ghi descriptor vào một hàng đợi, xử lý cờ ngắt theo yêu cầu của controller rồi báo event cho task.
2. `SetEvent` đưa task WAITING về READY khi mask khớp. Event là tập bit nên nhiều frame có thể cùng báo một bit. Hàng đợi lưu riêng từng payload, DLC, CAN ID và thời điểm.
3. Task lấy dữ liệu, xóa bit và kiểm tra lại queue theo bước đồng bộ đã thiết kế để lần nhận chen giữa thao tác đọc và clear vẫn được xử lý. Theo dõi queue overflow và độ trễ bằng timestamp.

> Trong host, `application()` gán một `AutosarFrame`, phát `app.can_irq`, gọi `HostOs_SetEvent()` rồi `HostOs_Dispatch()`. Đây là nơi đối chiếu logic wakeup. Context ISR và queue ngoại vi thuộc phần tích hợp đích.

Nguồn [OSEK OS 2.2.3, Interrupt processing](https://www.osek-vdx.org/mirror/os223.pdf#page=25), [OSEK OS 2.2.3, ma trận API](https://www.osek-vdx.org/mirror/os223.pdf#page=45). Code [sim/boot_demo.c](../sim/boot_demo.c).

## Kernel, loại task và lập lịch

Kernel quản lý vòng đời activation. Mỗi lần activate tạo một lượt công việc. READY là có thể chạy, RUNNING là đang có CPU, WAITING là đang chờ event, SUSPENDED là hiện chưa có activation. Scheduler xét độ ưu tiên và trạng thái thay vì thứ tự viết hàm trong source. [OSEK OS 2.2.3, Task management](https://www.osek-vdx.org/mirror/os223.pdf#page=16).

```mermaid
stateDiagram-v2
    SUSPENDED --> READY: ActivateTask
    READY --> RUNNING: Dispatch theo ưu tiên
    RUNNING --> WAITING: WaitEvent khi chưa có mask
    WAITING --> READY: SetEvent khớp mask
    RUNNING --> SUSPENDED: TerminateTask
    RUNNING --> READY: Bị preempt trên OS đích
```

| Loại task | Cơ chế | Dùng khi nào và đánh đổi |
| --- | --- | --- |
| **BASIC** | Một activation chạy tới terminate hoặc chain. OS vẫn có thể preempt nếu cấu hình cho phép. | Hợp với xử lý ngắn theo alarm hoặc request. Một số lớp OSEK cho phép nhiều activation chờ của BASIC task. |
| **EXTENDED** | Có event mask và trạng thái WAITING. OS chuẩn giữ context để resume sau lời gọi chờ. | Hợp với luồng xử lý theo event, như RxTask. Phải dự trù stack và phối hợp event với buffer dữ liệu. |

| Chính sách | Ý nghĩa khi có task priority cao chuyển READY |
| --- | --- |
| **Full-preemptive** | OS có thể chuyển CPU ở scheduling point. Độ trễ task ưu tiên cao thấp hơn, cần tính context switch và dùng resource để bảo vệ dữ liệu. |
| **Non-preemptive** | Task hiện hành giữ CPU đến điểm nhường thích hợp như terminate, chờ hoặc `Schedule`. Task dài kéo dài thời gian chờ của các task READY. IRQ vẫn theo chính sách ngắt. |
| **Mixed** | Mỗi task có thuộc tính preemptability. Hữu ích khi cần cả task ngắn chạy liền và task đáp ứng sự kiện nhanh. Phân tích timing cần xét cả hai. |

Lab quét bảng task để tìm `READY` có priority số lớn nhất. `HostOs_Dispatch()` đánh dấu `RUNNING`, gọi callback C rồi chọn tiếp ở ranh giới callback. Khi chờ, `RxTask` thoát callback. Lúc thức, callback vào lại từ đầu và đọc event. Cơ chế này mô phỏng state machine và thứ tự chạy. OSEK OS đích lưu context của activation đang chờ. [OSEK OS 2.2.3, Scheduling](https://www.osek-vdx.org/mirror/os223.pdf#page=23), [host_osek.c](../src/host/host_osek.c).

## Tra API task, event và call context

Đọc ba thứ trước khi gọi API. Xác định context đang gọi, trạng thái object đích và tác dụng lên scheduler. Quyền gọi từ các hook và ISR phụ thuộc ma trận của chuẩn và cấu hình OS. [OSEK OS 2.2.3, ma trận API](https://www.osek-vdx.org/mirror/os223.pdf#page=45).

| API OSEK | Khi dùng và hiệu ứng | Code của lab |
| --- | --- | --- |
| `StartOS(Mode)` | Khởi động OS với application mode đã cấu hình. Gọi ở bộ xử lý startup trước chạy task. | `HostOs_Start()` nhận bảng task và ID autostart. |
| `GetActiveApplicationMode()` | Tra application mode đang chọn, ví dụ trong init. | Kịch bản truyền cấu hình trực tiếp. |
| `ActivateTask(TaskID)` | Tạo activation và đưa task vào READY khi được phép. Task hoặc ISR2 có thể gọi. Vượt activation limit báo `E_OS_LIMIT`. | `HostOs_ActivateTask()` nhận 1 activation mỗi task. |
| `TerminateTask()` | Task kết thúc activation hiện tại. OSEK chuẩn chuyển scheduler khi thành công, lời gọi không tiếp tục. | `HostOs_TerminateTask()` đặt SUSPENDED. Callback C sau đó return. |
| `ChainTask(TaskID)` | Kết thúc task gọi và kích hoạt task đích theo ngữ nghĩa dịch vụ. Dùng khi chuyển giao việc theo nhánh xác định. | Kịch bản dùng activation và dispatch riêng. |
| `Schedule()` | Task yêu cầu đánh giá lại việc cấp CPU tại điểm nhường được phép. | Điểm dispatch nằm trong `HostOs_Dispatch()`. |
| `GetTaskID()`, `GetTaskState()` | Kiểm tra task hiện hành hoặc snapshot trạng thái task đích. State có thể đổi sau khi đọc. | `os->running` và JSON `tasks[]`. |
| `SetEvent(TaskID, Mask)` | Đặt bit của EXTENDED task đã active. Event khớp đánh thức WAITING về READY. Task hoặc ISR2 gọi được. | `HostOs_SetEvent()` nhận `RX_EVENT`. |
| `WaitEvent(Mask)` | EXTENDED task chờ nếu chưa có bit yêu cầu. Khi task thức, bit vẫn cần xử lý và clear. | `HostOs_WaitEvent()`, rồi callback kết thúc lượt dispatch. |
| `GetEvent(TaskID, &mask)` | Lấy mask hiện có của EXTENDED task hợp lệ đã active. | `HostOs_GetEvent(os, RX, &events)`. |
| `ClearEvent(Mask)` | EXTENDED task đang chạy xóa bit của chính mình sau khi nhận trách nhiệm xử lý. | `HostOs_ClearEvent(os, RX_EVENT)`. |

Khi debug, phân biệt ID sai, task đang SUSPENDED, mask chưa set và task READY nhưng chưa được cấp CPU. Mã `HOST_OS_*` trong lab là kết quả rút gọn. Tham số, trạng thái và call level cụ thể của ECU đích phải đối chiếu header do generator cấp. [OSEK OS 2.2.3, Task services](https://www.osek-vdx.org/mirror/os223.pdf#page=51), [Event services](https://www.osek-vdx.org/mirror/os223.pdf#page=59).

## Counter, alarm và thứ tự ở 100 ms

Counter đếm số tick từ một nguồn, thường là timer phần cứng hoặc nguồn sự kiện được cấu hình. Alarm gắn với counter và một hành động khi đến hạn. Chu kỳ timer, prescaler và giá trị tick quyết định thời gian thực tương ứng. Lab chọn 1 tick = 1 ms ảo. [OSEK OS 2.2.3, Alarms](https://www.osek-vdx.org/mirror/os223.pdf#page=36).

```mermaid
flowchart LR
    A["Nguồn tick"] --> B["Counter tăng"] --> C["Alarm đến hạn"] --> D["ActivateTask hoặc SetEvent"] --> E["Dispatch task READY"]
```

| Đối tượng hoặc API | Cách đọc và dùng |
| --- | --- |
| Counter | `MAXALLOWEDVALUE` là giới hạn đếm với vòng lặp counter đích, `MINCYCLE` là chu kỳ tối thiểu của alarm lặp, `TICKSPERBASE` mô tả đặc tính tick theo cấu hình nguồn. |
| `SetRelAlarm(id, increment, cycle)` | Đặt lần hết hạn sau `increment` tick kể từ giờ hiện tại. `cycle = 0` cho một lần. Lab dùng `HostOs_SetRelAlarm()` và truyền rõ target. |
| `SetAbsAlarm(id, start, cycle)` | Chọn giá trị counter tuyệt đối để hết hạn. Đọc theo vòng đếm của counter, cùng các giới hạn `start` và `cycle`. |
| `GetAlarmBase(id, &info)` | Tra thông số counter dùng làm cơ sở cho alarm, gồm giới hạn giá trị, tick và chu kỳ nhỏ nhất. |
| `GetAlarm(id, &ticks)`, `CancelAlarm(id)` | Đọc số tick còn lại hoặc hủy một alarm đang hoạt động. Lab đưa `due`, `cycle` và `armed` ra JSON. |
| Hành động | OS dùng `ActivateTask`, `SetEvent`, hoặc callback theo cấu hình và chuẩn được chọn. Callback giữ ngắn và tuân thủ call context. |

### Ví dụ hai alarm hết hạn cùng tick

`InitTask` đăng ký alarm 0 cho `ComTask` ở 100 ms, lặp 100 ms, và alarm 1 cho `HealthTask` ở 100 ms, chỉ một lần. `HostOs_Advance()` tăng `now_ms`, xét cả hai alarm, đặt Com deadline tiếp theo là 200 ms và tắt Health alarm. Cả hai task cùng READY. `highest_ready()` chọn ComTask priority 3 trước HealthTask priority 1. Sau khi ComTask phát `0x322 19 01` và terminate, HealthTask kiểm tra kết quả rồi confirm B.

> `AUTOSAR_STATUS_PERIOD_MS` là chính sách chu kỳ phát trong ECU. Alarm 100 ms là nhịp cấp lượt cho `ComTask`. Nếu đổi một trong hai, kiểm lại mốc phát CAN và thứ tự health check. Lab xét họ alarm trước dispatch và không gán hiệu ứng đó cho mọi port.

Nguồn [OSEK OS 2.2.3, Counter và alarm](https://www.osek-vdx.org/mirror/os223.pdf#page=36). Code [HostOs_Advance](../src/host/host_osek.c), [Autosar_Tick](../src/ecum.c).

## Resource, hook và bảo vệ hệ thống

Resource điều phối truy cập dữ liệu hoặc ngoại vi dùng chung. OSEK dùng priority ceiling. Khi task lấy resource, priority hiệu lực được nâng tới trần đã cấu hình nếu trần cao hơn. Khi release, OS khôi phục priority hiệu lực phù hợp với resource còn giữ. [OSEK OS 2.2.3, Resource management](https://www.osek-vdx.org/mirror/os223.pdf#page=29).

### Ví dụ một vùng buffer được chia sẻ

Nếu một task priority 2 và một task priority 4 đều cập nhật cùng buffer, đặt trần resource theo tập người dùng hợp lệ. Khi task 2 giữ resource có trần 4, task priority 3 không chen vào và kéo dài thời gian chặn task priority 4. Ở vùng tới hạn chỉ cập nhật dữ liệu cần thiết rồi release.

| Cơ chế | Dùng khi nào và cần kiểm gì |
| --- | --- |
| `GetResource`, `ReleaseResource` | Cặp lấy/trả có cấu hình owner và trần. Release theo LIFO nếu giữ nhiều resource. Kiểm tra các nhánh lỗi luôn release. |
| Điểm chờ/nhường | Giải phóng resource trước `WaitEvent`, `Schedule`, `TerminateTask` hoặc `ChainTask`. ISR cũng phải trả resource trước khi kết thúc. |
| `StartupHook`, `ShutdownHook` | Dùng cho công việc startup/shutdown thuộc OS, giới hạn thời lượng và API theo hook context. |
| `PreTaskHook`, `PostTaskHook` | Dùng để quan sát biên task, đo thời gian hoặc trace. Tính overhead của hook vào ngân sách thời gian. |
| `ErrorHook` và status | Ghi service ID, tham số và trạng thái khi OS báo lỗi theo cấu hình. `EXTENDED` hỗ trợ kiểm tra ngữ cảnh/đối số bổ sung. Không dùng retry vô hạn trong hook. |
| Mở rộng AUTOSAR OS | `OS-Application` quản lý nhóm object và access. Tùy cấu hình có memory/timing protection, `ProtectionHook`, ScheduleTable và IOC. Vùng linker và cấu hình MPU phải khớp quyền của code/data và stack. |

Lab chạy callback tuần tự trên một tiến trình nên không có resource lock, hook vendor hay MPU. Khi đưa lên ECU, quyết định đối tượng nào sở hữu mỗi buffer, API nào gọi từ ISR, và đối tượng OS thuộc application nào trước khi cấu hình priority và quyền.

### OS dùng những vùng nhớ nào?

- Cấu hình tĩnh như bảng task, priority và địa chỉ entry có thể nằm trong Flash. Trạng thái động như mask event, counter, ready queue và cấu trúc quản lý task nằm trong RAM.
- OS port dùng stack để lưu thanh ghi và context bị ngắt. Linker và cấu hình OS phải thống nhất ranh giới stack của task/ISR, phạm vi dùng chung và guard nếu có.
- Với memory protection, đặt code, biến và stack vào vùng đúng quyền của từng `OS-Application`. Kiểm thử cả truy cập hợp lệ và tình huống lỗi quyền trên ECU đích.

Nguồn [OSEK OS 2.2.3, Hook routines](https://www.osek-vdx.org/mirror/os223.pdf#page=38), [AUTOSAR OS R22-11, OS objects](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_SWS_OS.pdf#page=18), [ScheduleTable](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_SWS_OS.pdf#page=48).

## OIL, ECUC và ánh xạ task

OIL khai báo object và quan hệ tĩnh để công cụ sinh OS. Ở AUTOSAR Classic, ECUC/ARXML mô tả cấu hình OS và RTE generator ánh xạ sự kiện runnable vào task. Đối chiếu task ID sinh, mode autostart, event mask, alarm target và port ISR khi ghép application. [ISO 17356-6](https://www.iso.org/standard/40080.html), [AUTOSAR OS R22-11](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_SWS_OS.pdf#page=18).

| Task của lab | Loại, priority, trigger | Hàm C và hành vi |
| --- | --- | --- |
| `InitTask` | BASIC, 5, autostart | `init_task()` chuẩn bị ECU, task RX và 2 alarm. |
| `RxTask` | EXTENDED, 4, `RX_EVENT` | `rx_task()` đọc/clear event, xử lý CAN và quay về WAITING. |
| `ComTask` | BASIC, 3, alarm 100 ms lặp | `com_task()` gọi `Autosar_Tick()`, rồi kết thúc. |
| `DiagTask` | BASIC, 2, request UDS | `diag_task()` đưa request vào ECU, response qua CAN. |
| `HealthTask` | BASIC, 1, alarm 100 ms một lần | `health_task()` kiểm tra kết quả chạy rồi xác nhận image. |

Ví dụ fragment OIL minh họa `RxTask` bên trong cấu hình CPU của vendor. Event được gán cho task để task có dịch vụ chờ tương ứng.

```text
EVENT RxEvent { MASK = AUTO; };
TASK RxTask {
    PRIORITY = 4;
    ACTIVATION = 1;
    SCHEDULE = NON;
    AUTOSTART = FALSE;
    EVENT = RxEvent;
};
```

**Conformance class OSEK.** `BCC1` dùng BASIC task, một activation và một task trên mỗi priority. `BCC2` thêm tùy chọn nhiều BASIC activation và task cùng priority. `ECC1` thêm EXTENDED task trên nền `BCC1`. `ECC2` thêm EXTENDED task trên nền `BCC2`, vẫn chỉ đa activation cho BASIC task. Chọn theo yêu cầu hệ thống và khả năng port. Lab có BASIC và EXTENDED, giới hạn một activation, cấu hình priority khác nhau. [OSEK OS 2.2.3, Conformance classes](https://www.osek-vdx.org/mirror/os223.pdf#page=14).

**Đưa vào Classic.** Xác định cấu hình `OsTask`, `OsEvent`, `OsCounter`, `OsAlarm` và `OsAppMode` trong ECUC. Cấu hình autostart cho InitTask, ánh xạ RxEvent và nguồn tick, rồi nối runnable với task. Cấu hình `config/CabinFan.arxml` hiện mô tả mô hình SWC. Bảng host `task_config[]` nằm ở [sim/boot_demo.c](../sim/boot_demo.c).

Ví dụ task phía OS đích. `DrainRxQueue()` xử lý queue đã đồng bộ với ISR.

```c
TASK(RxTask) {
    for (;;) {
        (void)WaitEvent(RxEvent);
        (void)ClearEvent(RxEvent);
        DrainRxQueue();
    }
}
```

## Trace C từ task đến CAN, DEM và UDS

Mốc thời gian bên dưới lấy từ `boot trial`. Năm giai đoạn reset, boot C runtime, chọn image, handoff và app C runtime được ghi ở `0 ms`. Đây là thời gian ảo, nên con số cũng dùng được khi trình duyệt đang tạm dừng.

| Mốc | Đường thực thi | Kết quả mẫu |
| --- | --- | --- |
| **0 ms · StartOS** | `HostOs_Start` → `InitTask` → `Autosar_Init` → kích hoạt RxTask và arm alarm. RxTask chạy rồi chờ. | `RxTask = WAITING`, lượt chạy 1. Chưa có giá trị COM hợp lệ. |
| **20 ms · CAN RX** | `app.can_irq` → `SetEvent` → `RxTask` → `Autosar_Receive` → CanIf → PduR → COM → RTE. | CAN `0x321 46 01` là `70 − 40 = 30 °C`, enable `1`. Duty `25%`, RxTask lại WAITING, lượt 2. |
| **100 ms · 2 alarm** | OS đưa hai task READY. `ComTask` cập nhật deadline và phát trạng thái. `HealthTask` xác nhận sau đó. | CAN `0x322 19 01`. B confirmed, `attemptsB = 0`. |
| **110 ms · F200** | `DiagTask` → CanIf → PduR → DCM → snapshot RTE → CanIf Tx. | `0x7E8 05 62 F2 00 19 01 00 00`. `0x19 = 25`, `01 = OK`. |
| **200 và 300 ms** | Alarm lặp chạy `ComTask`. Tại 300 ms, tuổi mẫu vẫn là 280 ms. | CAN `0x322 19 01`. |
| **320 ms · F201** | Trước khi định tuyến UDS, `Autosar_Receive()` gọi `EcuM_RunApplication()`. COM hết hạn ở `320 − 20 = 300 ms`, DEM ghi lỗi rồi DCM đọc kết quả. | `0x7E8 05 62 F2 01 01 01 00 00`. Timeout active `01`, số lần `01`. |
| **400 ms · CAN TX** | `ComTask` phát trạng thái sau timeout. | `0x322 00 02`. Duty 0%, trạng thái TIMEOUT. |

### Mở đúng hàm từ symptom

- **Duty bằng 0 khi đã nhận frame.** Kiểm dữ liệu đầu vào ở `Com_RxIndication()`, trạng thái hợp lệ ở `Rte_RunCabinFan()`, rồi các ngưỡng trong `CabinFan_CalculateDuty()`.
- **DID F201 trả timeout sai thời điểm.** Kiểm `last_input_ms`, thứ tự `Com_MainFunction()` → `Dem_SetInputTimeout()`, và dữ liệu của nhánh F201 tại `Dcm_ReadDataByIdentifier()`.
- **B chưa confirm tại 100 ms.** Kiểm hai dấu `os.alarm_fire`, priority, callback `receive_tx()` và cờ healthy trong `health_task()`.

Code [sim/boot_demo.c](../sim/boot_demo.c), [src/ecum.c](../src/ecum.c), [src/com.c](../src/com.c), [src/dcm.c](../src/dcm.c).

## Bản đồ Flash và RAM của lab

Memory map phần cứng trả lời địa chỉ nào đi tới Flash, SRAM hoặc thanh ghi ngoại vi. Layout chương trình chia từng vùng thành các partition hoặc section với chủ sở hữu và giới hạn. Lab minh họa 512 KiB Flash và 128 KiB SRAM. Địa chỉ cuối trong bảng là byte cuối thuộc vùng.

### Flash (không mất nội dung khi mất nguồn trên ECU đích)

| Vùng | Địa chỉ đầu | Địa chỉ cuối | Dung lượng | Vai trò |
| --- | --- | --- | --- | --- |
| Bootloader | `0x08000000` | `0x0800FFFF` | 64 KiB | Vector và code boot. |
| Boot metadata | `0x08010000` | `0x08011FFF` | 8 KiB | Dự kiến đặt candidate, lượt thử, xác nhận và thông tin kiểm chứng. |
| Application A | `0x08012000` | `0x08041FFF` | 192 KiB | Image A đã được xác nhận trong fixture. |
| Application B | `0x08042000` | `0x08071FFF` | 192 KiB | Image B đang được xét cho trial. |
| Flash dự trữ | `0x08072000` | `0x0807FFFF` | 56 KiB | Dự phòng khi chốt MCU, erase sector và image format. |

### SRAM (dữ liệu làm việc khi cấp nguồn)

| Vùng | Địa chỉ đầu | Địa chỉ cuối | Dung lượng | Quy tắc dùng |
| --- | --- | --- | --- | --- |
| `.data` | `0x20000000` | `0x200007FF` | 2 KiB | Copy giá trị khởi tạo của image vào RAM. |
| `.bss` | `0x20000800` | `0x20001FFF` | 6 KiB | Zero ở startup cho biến tĩnh theo chính sách. |
| `.noinit` | `0x20002000` | `0x200020FF` | 256 B | Startup copy/zero bỏ qua. Kiểm reset cause và retention trước khi đọc. |
| RAM dự trữ | `0x20002100` | `0x2001BFFF` | 103,75 KiB | Dải chưa cấp vùng cụ thể cho lab. |
| MSP / OS stacks | `0x2001C000` | `0x2001FFFF` | 16 KiB | Ngân sách stack. MSP ban đầu `0x20020000`, stack phát triển xuống. |

**Kiểm tra kích thước.** Dùng `length = cuối − đầu + 1`. Ví dụ slot B có `0x30000` byte. Đọc vùng stack theo khoảng `[0x2001C000, 0x20020000)` và phân bổ stack task/ISR theo cấu hình port đích.

Địa chỉ đến từ [include/boot_model.h](../include/boot_model.h). `print_layout()` xuất các vùng đã mô hình hóa cho UI từ [sim/boot_demo.c](../sim/boot_demo.c). `BootStore` và `BootRam` là cấu trúc host, dùng để quan sát quyết định và giá trị mẫu thay cho thao tác ghi vùng nhớ vật lý.

## Bảng vector và giá trị handoff

Bảng vector của Cortex-M chứa MSP ban đầu ở word 0, reset vector ở word 1, sau đó là các exception và interrupt vector. Khi bootloader bàn giao cho app, code port cần phân biệt nơi chứa bảng vector, giá trị stack và địa chỉ mã thực thi. [Arm CMSIS Startup](https://arm-software.github.io/CMSIS_6/latest/Core/startup_c_pg.html), [Arm CMSIS Core Registers](https://arm-software.github.io/CMSIS_6/latest/Core/group__Core__Register__gr.html).

| Đối tượng ở slot B | Giá trị mẫu | Cách đọc |
| --- | --- | --- |
| Giá trị `VTOR` | `0x08042000` | Base của vector table app B. Mức căn chỉnh và sự có mặt của VTOR theo lõi. |
| Word tại `0x08042000` | `0x20020000` | Byte little-endian `00 00 02 20`. MSP bắt đầu bên trên byte SRAM cuối cùng. Lab yêu cầu căn 8 byte và có khoảng trống trong vùng stack. |
| Word tại `0x08042004` | `0x08042009` | Byte little-endian `09 20 04 08`. Bit thấp là Thumb. Địa chỉ lệnh tương ứng `0x08042008`. |
| Thumb entry và image bounds | `0x08042008` | `Boot_CheckImage()` kiểm tra địa chỉ lệnh nằm trong payload 32 byte đã ký, sau hai word vector minh họa. |

```mermaid
flowchart LR
    A["VTOR trỏ tới base B"] --> B["Đọc word 0 làm MSP"] --> C["Đọc word 1 làm reset vector"] --> D["Chạy app startup"]
```

### Dùng các số này để debug

- **Ở slot A**, VTOR phải là `0x08012000` và raw reset vector fixture là `0x08012009`. Hai slot dùng cùng MSP ban đầu trong mô hình.
- **Trong trạng thái recovery**, các trường handoff app vẫn trống. Kiểm tra lý do và kết quả xác thực trước khi xem cấu hình `StartOS`.
- **Trên MCU**, nếu app chạy startup nhưng lỗi ngay khi bật timer hoặc CAN IRQ, đọc VTOR và địa chỉ handler được CPU dùng. Đối chiếu vector trong ELF, lựa chọn bảo vệ flash, độ dài table và thứ tự enable IRQ theo port.

Nguồn [Arm CMSIS Vector Remap](https://arm-software.github.io/CMSIS_5/5.9.0/Core/html/using_VTOR_pg.html). Code [Boot_CheckImage và Boot_PrepareHandoff](../src/host/boot_model.c).

## Sections, LMA và VMA

Section là nhóm code hoặc dữ liệu trong object/ELF. Linker gom input section và cấp địa chỉ output section. **VMA** là địa chỉ dùng khi chạy. **LMA** là địa chỉ nơi dữ liệu được nạp. Với chương trình chạy code trực tiếp từ Flash, `.text` thường có cùng VMA và LMA. Biến `.data` sửa được có VMA trong RAM và initializer tại LMA trong Flash. [GNU ld, Output Section LMA](https://sourceware.org/binutils/docs/ld/Output-Section-LMA.html).

| Section | Nằm ở đâu khi chạy | Cách có dữ liệu đúng |
| --- | --- | --- |
| `.isr_vector` | Base image trong Flash, hoặc bảng đã relocation trên target phù hợp | Linker giữ bằng `KEEP` và cố định base/căn chỉnh theo MCU. |
| `.text`, `.rodata` | Thường ở Flash | Đóng gói vào image, đọc lệnh và hằng số tại địa chỉ đã link. |
| `.data` | RAM | Startup copy đúng số byte từ Flash LMA tới RAM VMA. |
| `.bss` | RAM | Startup zero theo ranh giới linker. Firmware không cần lưu cả dải byte 0 trong image. |
| `.noinit` | RAM phù hợp retention | Linker dựng vùng riêng, startup loại khỏi copy/zero. Kiểm tra magic, version, CRC và reset cause trước khi dùng dữ liệu giữ lại. |
| `.ramfunc` | RAM | Linker cấp VMA RAM và LMA Flash. Startup copy trước khi gọi, bảo đảm quyền thực thi và tính nhất quán cache theo MCU. |
| Stack và heap | RAM | Stack chứa context/local data. Heap dành cấp phát động nếu có. Cần ngân sách riêng và kiểm stack watermark trên ECU đích. |

### Một phép copy nhìn theo byte

Với bản link Cortex-M4 tối thiểu của script mẫu, initializer 32 bit `0x0000CAFE` có LMA `0x0804200C` và VMA `0x20000000`. Trước khi gọi C của application, startup đọc `FE CA 00 00` từ Flash rồi ghi đúng 4 byte vào RAM. Mã ứng dụng đọc và sửa biến tại địa chỉ RAM. File `.map` của mỗi bản build cho địa chỉ LMA tương ứng với kích thước code đã link.

> `NOLOAD` là thuộc tính của output section trong linker. Startup vẫn phải dùng đúng copy/zero table. Khi chạy lại app, `.data` và `.bss` của app được dựng theo chính image đó. Phương án giữ dữ liệu qua reset phải tính đến mất nguồn, ECC và BIST.

Nguồn [GNU ld, Basic Script Concepts](https://sourceware.org/binutils/docs/ld/Basic-Script-Concepts.html), [AUTOSAR Memory Mapping R22-11, Init Policy](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_SWS_MemoryMapping.pdf#page=28). Code [Boot_InitRam](../src/host/boot_model.c).

## AUTOSAR MemMap từ source tới linker

MemMap giúp BSW và SWC yêu cầu loại vùng nhớ cho code hoặc dữ liệu theo cấu hình. Ví dụ chọn vùng code, biến zero, biến khởi tạo khác 0 hoặc vùng giữ qua reset. Các section do compiler phát ra được linker đưa về địa chỉ đích. [AUTOSAR Memory Mapping R22-11](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_SWS_MemoryMapping.pdf#page=27).

```mermaid
flowchart LR
    A["SwAddrMethod và cấu hình"] --> B["START_SEC / STOP_SEC"] --> C["Compiler tạo input section"] --> D["Linker đặt VMA và LMA"] --> E["Startup copy hoặc clear"]
```

| Bước | Trách nhiệm |
| --- | --- |
| **1. Mô hình và cấu hình** | `SwAddrMethod` mô tả cách nhóm code/data. Chọn alignment, chính sách init và vùng memory phù hợp. OS/RTE có thể sinh section theo cấu hình ứng dụng và runnable. |
| **2. Source và header** | Cặp macro `START_SEC`/`STOP_SEC` bao quanh khai báo/định nghĩa. Header mapping được include lặp để mở và đóng trạng thái section. Dùng tên và keyword do vendor/generator cấp. |
| **3. Compiler** | Header ánh xạ macro thành pragma hoặc cơ chế section do compiler hỗ trợ. Object file nhận tên input section. |
| **4. Linker** | Gom input section vào output section. Cấp Flash/RAM, VMA/LMA, alignment, ranh giới và kiểm giới hạn vùng. |
| **5. Startup và bảo vệ** | Copy/clear theo nhóm init, rồi cấu hình quyền MPU từ layout trên ECU có bảo vệ. Kiểm kết quả ở ELF và file `.map`. |

```c
#define CABINFAN_START_SEC_VAR_CLEARED_UNSPECIFIED
#include "CabinFan_MemMap.h"
static uint32_t rx_count;
#define CABINFAN_STOP_SEC_VAR_CLEARED_UNSPECIFIED
#include "CabinFan_MemMap.h"
```

**Ví dụ tích hợp.** Header vendor có thể đưa `rx_count` vào `.bss.cabinfan`. Linker gom input này vào `.bss` ở RAM. Startup zero biến trước khi task dùng. R22-11 phân biệt `CLEARED`, `INIT` và `POWER_ON_CLEARED`. Các tên lịch sử `NO_INIT` và `POWER_ON_INIT` thuộc nhóm đã deprecate trong bản này. `.noinit` là tên section thường gặp ở toolchain, hành vi thực tế do linker và startup xác định. [AUTOSAR Memory Mapping R22-11, Init Policy](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_SWS_MemoryMapping.pdf#page=27).

**Phân biệt giao diện.** Memory Drivers, MemIf và NvM phục vụ thao tác đọc/ghi/xóa dữ liệu khi runtime. MemMap và linker đặt code/dữ liệu ở build time. MPU áp quyền truy cập khi runtime. Cả ba cùng dùng memory layout đã thống nhất.

## Linker script slot B và cách đọc file .map

Ví dụ GNU ld rút gọn cho Cortex-M slot B. Tên symbol phải khớp startup SDK. Mở rộng script với các section, alignment, vector và vùng ứng dụng của toolchain đích. [GNU ld, Linker Scripts](https://sourceware.org/binutils/docs/ld/Scripts.html).

```ld
ENTRY(Reset_Handler)
MEMORY {
    APP_FLASH (rx) : ORIGIN = 0x08042000, LENGTH = 192K
    RAM_DATA  (rw) : ORIGIN = 0x20000000, LENGTH = 2K
    RAM_BSS   (rw) : ORIGIN = 0x20000800, LENGTH = 6K
    RAM_KEEP  (rw) : ORIGIN = 0x20002000, LENGTH = 256
    RAM_STACK (rw) : ORIGIN = 0x2001C000, LENGTH = 16K
}
SECTIONS {
    .isr_vector : { KEEP(*(.isr_vector)) } > APP_FLASH
    .text : { *(.text .text.*) *(.rodata .rodata.*) } > APP_FLASH
    .ARM.exidx : { *(.ARM.exidx .ARM.exidx.*) } > APP_FLASH
    .data : ALIGN(4) {
        __data_start__ = .; *(.data .data.*)
        . = ALIGN(4); __data_end__ = .;
    } > RAM_DATA AT > APP_FLASH
    __data_load__ = LOADADDR(.data);
    .bss (NOLOAD) : {
        __bss_start__ = .; *(.bss .bss.*) *(COMMON)
        . = ALIGN(4); __bss_end__ = .;
    } > RAM_BSS
    .noinit (NOLOAD) : { KEEP(*(.noinit .noinit.*)) } > RAM_KEEP
    .stack (NOLOAD) : {
        __StackLimit = .; . += LENGTH(RAM_STACK); __StackTop = .;
    } > RAM_STACK
    ASSERT(ADDR(.isr_vector) == ORIGIN(APP_FLASH), "Wrong vector base")
    ASSERT(LOADADDR(.data) + SIZEOF(.data) <= ORIGIN(APP_FLASH) +
           LENGTH(APP_FLASH), "Image exceeds slot B")
}
```

1. Dùng `.map` và `readelf -S -l` để kiểm `.isr_vector` khớp base slot và `.data` có VMA tại RAM, LMA trong Flash của cùng image. `ALIGN(4)` căn nhóm dữ liệu cho ví dụ startup copy theo word 32 bit.
2. Từ `__data_load__`, startup copy đến `__data_start__` cho đến `__data_end__`. Zero khoảng `__bss_start__` đến `__bss_end__`. Hai địa chỉ `end` là cận trên chưa thuộc vùng.
3. Xác nhận `.noinit`, stack, metadata và các section của OS/application không chồng nhau. So dung lượng dùng với giới hạn slot và stack. Kiểm thêm bảng copy/zero của bản build thực tế.

## Đọc luồng trên web và kiểm chứng

1. Mở **Bootloader / OSEK**, chọn **Thử image mới tại B** rồi nhấn **Bấm nguồn**. Khi tới **Chuyển quyền sang application**, đối chiếu VTOR, MSP và reset vector trong **Bản đồ nhớ và task**.
2. Trong **Chi tiết luồng**, chọn **Tạm dừng → Thực thi mốc**. Tiến trình C chờ sau `@CALL` trước câu lệnh đang tô. Khi gửi mốc kế tiếp, web đọc source và cập nhật block cùng mốc.
3. Tại 100 ms, theo `os.alarm_fire` → `os.run` rồi xem `com_task()` phát `0x322`. Lượt `os.run` sau mở `HostOs_Dispatch()` với HealthTask. Qua `app.health` và `boot.confirm` để thấy lúc B được xác nhận.

![AUTOSAR Lab tại 100 ms, OS đang dispatch HealthTask ở dòng gọi callback C](images/boot-osek-dispatch-100ms.png)

Ảnh trace `trial` ở mốc 100 ms. Block **OSEK OS** và dòng gọi `os->config[task].entry(os, os->context)` cùng được tô. Các bảng task/RAM là snapshot sau giai đoạn đã hoàn tất. Khi source đang chạy, xem thêm dòng **OS đang chạy** để biết task tại checkpoint hiện tại.

| Thử tiếp | Kết quả mong đợi |
| --- | --- |
| Chọn `rollback` | Hai lượt B không xác nhận, bộ đếm 1 rồi 2, lần chọn sau đi vào slot A. |
| Chọn `maintenance` hoặc `recovery` | Kết thúc tại bootloader, chưa có bảng task đang hoạt động. |
| Chạy **Chạy bộ test** hoặc `python tools/project.py test` | Kiểm tra ECU, driver, trace, tham chiếu ARXML và 5 kịch bản boot. |

Luồng source [sim/lab_trace.c](../sim/lab_trace.c), [tools/live_run.py](../tools/live_run.py), [tools/lab.py](../tools/lab.py).

## Tích hợp ECU đích và đối chiếu kết quả

1. **Chốt MCU và boot contract.** Chọn startup SDK, linker, Flash sector và quyền bảo vệ. Xác định reset cause, watchdog, vector, MPU, stack và nguồn ngắt thuộc về boot hay app.
2. **Thiết kế image và metadata.** Chốt partition, định dạng manifest, cơ chế xác thực, lượt trial, rollback, xác nhận và phục hồi sau mất nguồn. Đo thời gian verify và giới hạn watchdog.
3. **Sinh cấu hình OS/RTE.** Khai báo task, priority, activation, mode, event, alarm, resource và queue. Nối ISR và runnable, kiểm quyền/call level, rồi đo WCET, độ trễ task và stack watermark.
4. **Kiểm tra theo từng giai đoạn.** Dùng debugger đọc MSP/VTOR và linker map. Dùng trace hoặc CAN capture để kiểm thứ tự init, event, alarm và output. Lặp các trường hợp reset và cập nhật trên phần cứng.

| Điều cần kiểm | Bằng chứng mong đợi |
| --- | --- |
| Power-on, software và watchdog reset | MSP/VTOR đúng image, `.data` được copy, `.bss` bằng 0, vùng giữ dữ liệu theo reset cause. |
| Lỗi vector, sai tag và mất nguồn lúc cập nhật | Chọn slot đúng chính sách, metadata còn đọc được, bộ đếm thử và trạng thái confirm nhất quán. |
| CAN tới sớm, RX burst và trùng hạn alarm | Task và buffer sẵn sàng trước enable, queue có xử lý overflow, không mất wakeup, thứ tự và độ trễ đạt yêu cầu. |
| Diagnostic và COM deadline | So CAN RX/TX, DID F200/F201, thời điểm báo DEM và duty với trace. |
| Stack, MPU và resource | Đo watermark, xét đường IRQ lồng nhau, vùng quyền đích khớp ELF, resource được release trên mọi nhánh. |

### Tài liệu kỹ thuật gốc

- [OSEK/VDX OS 2.2.3](https://www.osek-vdx.org/mirror/os223.pdf#page=45) và [ISO 17356 về OS, COM, NM và OIL](https://www.iso.org/ics/43.040.15/x/).
- [AUTOSAR OS R22-11](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_SWS_OS.pdf#page=18), [RTE](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_SWS_RTE.pdf) và [EcuM](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_SWS_ECUStateManager.pdf).
- [AUTOSAR Memory Mapping R22-11](https://www.autosar.org/fileadmin/standards/R22-11/CP/AUTOSAR_SWS_MemoryMapping.pdf), [Arm CMSIS Cortex-M Startup](https://arm-software.github.io/CMSIS_6/latest/Core/startup_c_pg.html) và [GNU ld Linker Scripts](https://sourceware.org/binutils/docs/ld/Scripts.html).
