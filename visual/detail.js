import {bootTaskName} from "/boot.js";

const notes = {
  "boot.power_on": ["Đánh dấu reset. Trên Cortex-M, CPU đọc MSP ban đầu và Reset_Handler từ bảng vector boot."],
  "boot.copy_data": ["Nạp mẫu dữ liệu khởi tạo của image hiện hành từ flash sang .data trong RAM."],
  "boot.zero_bss": ["Đặt .bss về 0. Vùng .noinit nằm ngoài bước xóa này."],
  "boot.slot": ["Kiểm tra image có nằm tại base của slot được cấp hay không.", "hex"],
  "boot.vector": ["Kiểm tra bit Thumb, đích reset nằm trong slot và giá trị MSP nằm trong vùng SRAM cấp cho stack.", "hex"],
  "boot.mac": ["Tính lại HMAC-SHA-256 cho base, version và payload bằng primitive Csm của host."],
  "boot.verify": ["Tổng hợp chênh lệch giữa tag lưu sẵn và tag vừa tính. Giá trị 1 tương ứng hai tag trùng nhau."],
  "boot.attempts": ["Đọc số lần đã thử image B. Mốc 2 chặn lần boot thử tiếp theo.", "lượt"],
  "boot.maintenance": ["Giữ bootloader ở chế độ bảo trì theo yêu cầu lúc reset."],
  "boot.choose_b": ["Chọn image B hợp lệ, đủ mới và còn điều kiện boot."],
  "boot.choose_a": ["Chọn A. Phân biệt fallback do B lỗi với rollback do B hết lượt thử."],
  "boot.recovery": ["Không còn image có thể boot. Trả quyết định recovery."],
  "boot.stay": ["Kết thúc phiên mô phỏng tại bootloader. Application và OS chưa khởi động."],
  "boot.watchdog": ["Mô phỏng watchdog reset trước khi B được xác nhận. Bộ đếm thử vẫn được giữ trong BootStore."],
  "boot.handoff": ["Chuẩn bị bộ địa chỉ handoff sau khi đã chọn slot. ID 1 là A và ID 2 là B."],
  "boot.trial": ["Ghi nhận thêm một lượt thử trước khi chuyển quyền sang image chưa xác nhận.", "lượt"],
  "boot.vtor": ["Địa chỉ bảng vector của application được chọn.", "hex"],
  "boot.msp": ["Đọc word đầu của bảng vector làm MSP ban đầu của app.", "hex"],
  "boot.reset_vector": ["Đọc word thứ hai làm vector Reset_Handler. Bit thấp nhất mang trạng thái Thumb.", "hex"],
  "boot.confirm": ["Đánh dấu image đang chạy là confirmed và xóa bộ đếm thử sau khi health check đạt."],
  "app.reset_handler": ["Bắt đầu startup riêng của application với vùng .data và .bss của image app."],
  "app.init": ["InitTask gọi Autosar_Init, kích hoạt task nhận và cấu hình alarm trước khi kết thúc."],
  "app.can_irq": ["Mô phỏng CAN đã nhận frame. Đặt event để task nhận xử lý sau khi dispatcher chọn task."],
  "app.rx_task": ["RxTask đưa frame nhận vào Autosar_Receive rồi quay về chờ RX_EVENT."],
  "app.com_task": ["ComTask gọi Autosar_Tick để cập nhật deadline, duty và phát CAN định kỳ.", "ms"],
  "app.diag_irq": ["Chuẩn bị request F200 hoặc F201 rồi kích hoạt DiagTask. Giá trị là byte thấp của DID.", "hex"],
  "app.diag_task": ["DiagTask đưa request vào ECU để chuyển tới DCM và phát phản hồi.", "ms"],
  "app.health": ["Kiểm tra ECU đã init, COM đã nhận mẫu và đã có CAN TX trạng thái trước khi xác nhận image."],
  "os.start": ["Gắn bảng task từ cấu hình và khởi động task autostart.", "task"],
  "os.activate": ["Đưa activation vào READY nếu task đang SUSPENDED.", "task"],
  "os.set_event": ["Đặt bit event của EXTENDED task. Nếu mask khớp điều kiện chờ thì task có thể được đánh thức.", "hex"],
  "os.wake": ["Task WAITING chuyển sang READY khi đã có event đang chờ.", "task"],
  "os.wait": ["EXTENDED task chờ một trong các bit của mask. Trong lab, callback nhường quyền và được gọi lại khi thức.", "hex"],
  "os.get_event": ["Đọc event hiện có của EXTENDED task.", "task"],
  "os.clear": ["Xóa các bit event đã xử lý của task đang chạy.", "hex"],
  "os.terminate": ["Kết thúc activation. Task hiện hành trở về SUSPENDED.", "task"],
  "os.alarm_set": ["Đặt thời điểm đến hạn tương đối so với counter hiện tại.", "ms"],
  "os.run": ["Dispatcher gọi READY task có ưu tiên lớn nhất.", "task"],
  "os.alarm_fire": ["Alarm đến hạn. OS chuẩn bị action của alarm trước vòng dispatch. Giá trị là alarm ID."],
  "ecu.init": ["Khởi tạo trạng thái ECU và các mốc thời gian.", "ms"],
  "ecu.tick": ["Chạy tác vụ định kỳ tại mốc thời gian ảo.", "ms"],
  "ecu.receive": ["Xử lý frame nhận và cập nhật deadline trước khi định tuyến.", "ms"],
  "ecu.period": ["Kiểm tra đã đến chu kỳ phát 100 ms chưa. Tick đầu tiên phát ngay.", "ms"],
  "ecum.update": ["Cập nhật deadline COM, sự kiện DEM rồi chạy logic quạt qua RTE."],
  "can.validate": ["Kiểm tra frame và số byte trước khi xử lý CAN ID."],
  "can.route": ["Chọn tuyến lệnh quạt hoặc chẩn đoán từ CAN ID.", "hex"],
  "can.transmit": ["Gọi callback phát frame với CAN ID đầu ra.", "hex"],
  "pdur.com": ["Chuyển PDU lệnh quạt cho COM."],
  "pdur.dcm": ["Chuyển PDU chẩn đoán cho DCM."],
  "pdur.status": ["Đưa PDU trạng thái quạt lên CanIf."],
  "pdur.diagnostic": ["Đưa PDU phản hồi UDS lên CanIf."],
  "com.validate": ["Kiểm tra DLC bằng 2, nhiệt độ raw hợp lệ và các bit dự trữ bằng 0.", "byte"],
  "com.reject": ["Từ chối lệnh. Giá trị tín hiệu và mốc nhận hợp lệ vẫn giữ nguyên."],
  "com.decode": ["Giải mã nhiệt độ bằng cách lấy byte raw trừ 40.", "raw"],
  "com.refresh": ["Lưu mốc nhận lệnh hợp lệ mới và xóa cờ timeout của COM.", "ms"],
  "com.deadline": ["So thời gian từ lệnh hợp lệ gần nhất với deadline 300 ms.", "ms"],
  "com.expire": ["Đặt cờ timeout khi đã hết deadline."],
  "com.pack": ["Đóng gói duty và trạng thái tín hiệu vào payload CAN.", "%"],
  "dem.status": ["So trạng thái timeout mới với trạng thái đang lưu để phát hiện chuyển trạng thái.", "active"],
  "dem.count": ["Tăng bộ đếm đúng một lần khi lỗi chuyển từ không có sang có.", "lần"],
  "rte.select": ["Chọn WAITING, OK hoặc TIMEOUT từ trạng thái COM."],
  "rte.fan": ["Chuyển trạng thái tín hiệu và lệnh sang logic tính duty.", "state"],
  "fan.input": ["Kiểm điều kiện tín hiệu hợp lệ, bật quạt và ngưỡng nhiệt độ.", "°C"],
  "fan.off": ["Trả duty 0% khi quạt tắt, tín hiệu chưa hợp lệ hoặc nhiệt độ không vượt 25 °C."],
  "fan.full": ["Giới hạn duty 100% khi nhiệt độ từ 45 °C."],
  "fan.linear": ["Trong khoảng 25–45 °C, duty tăng 5 điểm phần trăm mỗi độ."],
  "dcm.single_frame": ["Kiểm tra ISO-TP Single Frame và độ dài payload.", "byte"],
  "dcm.sid": ["Đọc SID để chọn dịch vụ chẩn đoán.", "hex"],
  "dcm.length": ["Kiểm tra dữ liệu UDS 0x22 có đúng một SID và hai byte DID.", "byte"],
  "dcm.did": ["Đọc DID 16 bit và chọn dữ liệu phản hồi.", "hex"],
  "dcm.fan": ["Ghi duty và trạng thái RTE vào phản hồi F200.", "%"],
  "dcm.dem": ["Ghi cờ timeout và số lần ghi nhận DEM vào phản hồi F201.", "lần"],
  "dcm.nrc": ["Tạo phản hồi âm 0x7F với mã lỗi UDS.", "hex"],
  "driver.boot": ["Sinh dữ liệu phiên bằng job entropy trước khi tạo endpoint."],
  "driver.radio": ["Gửi gói qua radio, xử lý hàng đợi rồi lấy frame ở đầu nhận.", "byte"],
  "driver.bridge_can": ["Đưa lệnh giải mã vào bus CAN mô phỏng và đọc phản hồi."],
  "driver.nv_schedule": ["Tick memory driver cho đến khi job hoàn thành hoặc hết số lượt cho phép."],
  "driver.actuate": ["Khởi tạo board, chọn chân PWM rồi áp dụng duty.", "%"],
  "driver.reply": ["Mã hóa frame trạng thái và chuyển ngược về panel."],
  "secure.check": ["Kiểm tra địa chỉ, độ dài và buffer của packet nhận."],
  "secure.seal": ["Giữ số thứ tự Tx và gửi job AES-GCM seal.", "seq"],
  "secure.open": ["Yêu cầu xác thực và giải mã bằng job AES-GCM open.", "seq"],
  "secure.reject": ["Dừng xử lý khi xác thực thất bại hoặc backend gặp lỗi."],
  "secure.accept": ["Chỉ chép plaintext đã xác thực sang buffer caller.", "byte"],
  "crypto.channel": ["CryIf chuyển yêu cầu vào backend Crypto của host.", "kênh"],
  "crypto.job": ["Csm chọn primitive tương ứng với job ID.", "job ID"],
  "crypto.hash": ["Gọi Windows CNG để tính SHA-256 hoặc HMAC-SHA-256.", "byte"],
  "crypto.encrypt": ["Gọi BCryptEncrypt để mã hóa và sinh tag.", "byte"],
  "crypto.decrypt": ["Gọi BCryptDecrypt để xác thực tag và giải mã.", "byte"],
  "crypto.bad_tag": ["Ánh xạ tag sai thành HOST_CRYPTO_AUTH_FAILED."],
  "crypto.rng": ["Gọi CSPRNG của Windows để sinh dữ liệu phiên.", "byte"],
  "radio.node": ["Khởi tạo radio với địa chỉ mô phỏng.", "địa chỉ"],
  "radio.queue": ["Đưa gói vào hàng đợi Tx với địa chỉ nhận.", "đích"],
  "radio.deliver": ["Chép frame vào slot Rx của đầu nhận.", "slot"],
  "radio.receive": ["Lấy frame tại đầu hàng đợi Rx.", "slot"],
  "bus.send": ["Ghi frame hợp lệ vào hàng đợi của bus đích.", "hex"],
  "bus.read": ["Lấy frame CAN từ hàng đợi nhận.", "slot"],
  "nv.scan": ["Bắt đầu đọc và kiểm tra hai sector lưu bản ghi."],
  "nv.blank": ["Bỏ qua sector còn toàn byte đã xóa.", "offset"],
  "nv.hmac": ["Tạo hoặc kiểm HMAC của bản ghi lưu trữ."],
  "nv.pick": ["Giữ bản ghi mới nhất có HMAC hợp lệ.", "generation"],
  "nv.erase_slot": ["Ký bản ghi và yêu cầu xóa sector đích trước khi ghi.", "offset"],
  "nv.write": ["Submit job ghi ảnh bản ghi sau khi xóa xong."],
  "nv.verify": ["So sánh flash với buffer bản ghi sau khi ghi."],
  "nv.commit": ["Công nhận bản ghi và generation mới sau khi compare đạt."],
  "mem.format": ["Đặt toàn bộ ảnh flash thành 0xFF.", "byte"],
  "mem.rebind": ["Gắn lại driver với ảnh flash giữ trong tiến trình."],
  "mem.submit": ["Giữ yêu cầu memory và chuyển job sang PENDING.", "offset"],
  "mem.read": ["Đọc một khối dữ liệu đã giới hạn kích thước.", "byte"],
  "mem.write": ["Ghi một khối sau khi đã kiểm tra chuyển bit hợp lệ.", "byte"],
  "mem.erase": ["Đặt các byte được xóa thành 0xFF.", "byte"],
  "mem.compare": ["Đối chiếu khối flash với dữ liệu nguồn.", "byte"],
  "board.clock": ["Khởi tạo board với tần số clock mô phỏng.", "Hz"],
  "board.pin": ["Cấu hình mode cho chân I/O.", "pin"],
  "board.pwm": ["Đặt duty PWM với chu kỳ đã kiểm tra.", "%"],
};

function describe(call) {
  const [message, format] = notes[call.op] || [call.op];
  if (call.value === undefined) return message;
  const value = call.value;
  if (format === "hex") return `${message} · 0x${value.toString(16).toUpperCase()}`;
  if (format === "state") return `${message} · ${["WAITING", "OK", "TIMEOUT"][value] || value}`;
  if (format === "task") return `${message} · ${bootTaskName(value)}`;
  if (format === "active") return `${message} · ${value ? "Timeout" : "Không timeout"}`;
  return `${message} · ${value}${format ? ` ${format}` : ""}`;
}

function make(tag, css, text) {
  const item = document.createElement(tag);
  item.className = css;
  if (text !== undefined) item.textContent = text;
  return item;
}

function paintCode(element, code) {
  const tokens = /\/\/.*|"(?:\\.|[^"\\])*"|#[a-z]+|\b(?:if|else|return|switch|case|break|default|static|const|bool|unsigned|void|for|true|false)\b|\b(?:0x[0-9a-fA-F]+|\d+)[uU]?\b/g;
  let position = 0;
  for (const match of code.matchAll(tokens)) {
    const token = match[0];
    element.append(code.slice(position, match.index));
    const style = token.startsWith("//") ? "comment" : token.startsWith('"') ? "string"
      : /^[0-9]/.test(token) ? "number" : "key";
    element.append(make("span", `syntax-${style}`, token));
    position = match.index + token.length;
  }
  element.append(code.slice(position) || (position === 0 ? " " : ""));
}

export function flowInspector({pauseSimulation, continueMarker, onSelection}) {
  const get = (id) => document.getElementById(id);
  const detail = get("detail"), overview = get("overview"), list = get("call-list");
  const path = get("source-path"), pane = get("source-viewport"), count = get("call-count");
  const prev = get("call-previous"), next = get("call-next"), play = get("call-play");
  const expand = get("source-expand");
  const cache = new Map();
  let calls = [];
  let current = 0;
  let wholeFile = false;
  let live = false;
  let timer = null;
  let request = 0;

  function controls() {
    prev.disabled = current === 0;
    next.disabled = !calls.length || (!live && current + 1 >= calls.length);
    next.textContent = live && current + 1 === calls.length ? "Thực thi mốc" : "Mốc sau";
    play.disabled = live || calls.length < 2;
    play.textContent = timer === null ? "Phát luồng hàm" : "Dừng luồng hàm";
    play.setAttribute("aria-pressed", String(timer !== null));
  }

  function stop() {
    clearInterval(timer);
    timer = null;
    controls();
  }

  function load(file) {
    if (!cache.has(file)) {
      cache.set(file, fetch(`/api/source?${new URLSearchParams({file})}`).then(async (response) => {
        if (!response.ok) throw new Error("Không đọc được source của mốc này.");
        return response.json();
      }).catch((error) => {
        cache.delete(file);
        throw error;
      }));
    }
    return cache.get(file);
  }

  async function select(index, completed = false) {
    if (!calls[index]) return false;
    const serial = ++request;
    current = index;
    const call = calls[index];
    controls();
    [...list.children].forEach((row, position) => {
      if (position === index) row.firstElementChild.setAttribute("aria-current", "step");
      else row.firstElementChild.removeAttribute("aria-current");
    });
    const item = list.children[index];
    if (item.offsetTop - list.offsetTop < list.scrollTop) {
      list.scrollTop = item.offsetTop - list.offsetTop;
    } else if (item.offsetTop - list.offsetTop + item.offsetHeight > list.scrollTop + list.clientHeight) {
      list.scrollTop = item.offsetTop - list.offsetTop + item.offsetHeight - list.clientHeight;
    }
    count.textContent = `${index + 1} / ${calls.length}`;
    path.textContent = `${call.file}:${call.line}`;
    get("call-function").textContent = `${call.function}()`;
    get("call-description").textContent = describe(call) + (call.repeat > 1 ? ` · Lặp ${call.repeat} lần` : "");
    try {
      const source = await load(call.file);
      if (serial !== request) return false;
      path.textContent = `${source.path}:${call.line}`;
      const first = wholeFile ? 1 : Math.max(1, call.line - 4);
      const last = wholeFile ? source.lines.length : Math.min(source.lines.length, call.line + 11);
      const fragment = document.createDocumentFragment();
      let marked;
      for (let number = first; number <= last; number += 1) {
        const row = make("div", "source-line");
        row.append(make("span", "line-no", String(number)));
        const code = make("code", "line-code");
        paintCode(code, source.lines[number - 1]);
        row.append(code);
        if (number === call.line) {
          row.classList.add("marked");
          row.setAttribute("aria-current", "true");
          marked = row;
        }
        fragment.append(row);
      }
      pane.replaceChildren(fragment);
      pane.scrollTop = wholeFile && marked ? marked.offsetTop - pane.offsetTop - 56 : 0;
      pane.scrollLeft = 0;
      onSelection(calls, index, live, completed);
      return true;
    } catch (error) {
      if (serial === request) pane.replaceChildren(make("span", "source-message", error.message));
      return false;
    }
  }

  function showCalls(entries, options = {}) {
    stop();
    request += 1;
    const scroll = list.scrollTop;
    calls = entries;
    live = Boolean(options.live);
    current = options.index ?? 0;
    if (options.open) view(true, false);
    controls();
    get("detail-empty").hidden = calls.length > 0;
    get("detail-grid").hidden = calls.length === 0;
    if (!calls.length) return true;
    list.replaceChildren(...calls.map((call, index) => {
      const item = make("li", "");
      const button = make("button", "call-button");
      button.type = "button";
      const explanation = make("span", "call-operation", notes[call.op]?.[0] || call.op);
      explanation.title = describe(call);
      button.append(make("span", "call-name mono", call.function),
        explanation,
        make("span", "call-location mono", `${call.file}:${call.line}${call.repeat > 1 ? ` · ×${call.repeat}` : ""}`));
      button.addEventListener("click", () => { pauseSimulation(); stop(); select(index); });
      item.append(button);
      return item;
    }));
    list.scrollTop = live ? scroll : 0;
    if (!detail.hidden) return select(current, options.completed);
    onSelection(calls, current, live, options.completed);
    return true;
  }

  function view(showDetail, render = true) {
    overview.hidden = showDetail;
    detail.hidden = !showDetail;
    get("detail-tab").classList.toggle("current", showDetail);
    get("overview-tab").classList.toggle("current", !showDetail);
    get("detail-tab").setAttribute("aria-pressed", String(showDetail));
    get("overview-tab").setAttribute("aria-pressed", String(!showDetail));
    if (showDetail && render) select(current);
    else stop();
  }

  get("detail-tab").addEventListener("click", () => view(true));
  get("overview-tab").addEventListener("click", () => view(false));
  prev.addEventListener("click", () => { pauseSimulation(); stop(); select(current - 1); });
  next.addEventListener("click", () => {
    pauseSimulation();
    stop();
    if (current + 1 < calls.length) select(current + 1);
    else if (live) continueMarker();
  });
  expand.addEventListener("click", () => {
    wholeFile = !wholeFile;
    expand.textContent = wholeFile ? "Đoạn đang chạy" : "Cả tệp";
    expand.setAttribute("aria-pressed", String(wholeFile));
    select(current);
  });
  play.addEventListener("click", () => {
    if (timer !== null) {
      stop();
      return;
    }
    pauseSimulation();
    if (current === calls.length - 1) select(0);
    timer = setInterval(() => {
      select(current + 1);
      if (current === calls.length - 1) stop();
    }, 550);
    controls();
  });
  return showCalls;
}
