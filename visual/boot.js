const stages = {
  power: [0, "Bấm nguồn / reset", "RESET", "CPU lấy MSP ban đầu và địa chỉ Reset_Handler từ bảng vector boot. Bộ mô phỏng đánh dấu điểm bắt đầu của chuỗi này."],
  boot_crt: [0, "Khởi tạo RAM bootloader", "BOOT CRT", "Startup nạp mẫu .data từ flash, đặt .bss về 0 và giữ giá trị .noinit đã tạo trong kịch bản."],
  attempt1: [0, "Boot thử B lần thứ nhất", "TRIAL 1", "Xác thực B và ghi nhận lượt thử thứ nhất trước khi chuẩn bị handoff."],
  watchdog1: [0, "Reset trước khi B xác nhận", "RESET 1", "Mô phỏng watchdog reset. Bootloader khởi tạo lại RAM và đọc bộ đếm thử còn giữ trong BootStore."],
  attempt2: [0, "Boot thử B lần thứ hai", "TRIAL 2", "B vẫn hợp lệ và còn một lượt thử. Bootloader tăng bộ đếm đến giới hạn 2."],
  watchdog2: [0, "Reset sau khi B hết lượt thử", "RESET 2", "Bootloader khởi tạo lại RAM. Image B vẫn hợp lệ và chưa được HealthTask xác nhận."],
  select: [0, "Xác thực và chọn image", "A/B", "Bootloader xét yêu cầu bảo trì, kiểm tra bảng vector và HMAC của từng slot, rồi áp dụng giới hạn thử boot."],
  handoff: [0, "Chuyển quyền sang application", "HANDOFF", "Ghi nhận VTOR, MSP và vector reset của slot đã chọn. Nếu slot chưa được xác nhận, tăng số lượt boot thử."],
  app_crt: [0, "Khởi tạo RAM application", "APP CRT", "Reset_Handler của application nạp .data và xóa .bss của riêng application trước khi khởi động OS."],
  start_os: [0, "StartOS và InitTask", "OSEK", "OS chạy InitTask. Task khởi tạo ECU, kích hoạt RxTask và đăng ký hai alarm. RxTask chuyển sang WAITING."],
  rx20: [20, "CAN RX đánh thức RxTask", "EVENT", "Nguồn nhận CAN đặt event. RxTask xử lý payload 46 01 qua CanIf, PduR và COM, rồi chờ event mới."],
  cycle100: [100, "ComTask và HealthTask", "ALARM", "Hai alarm cùng đến hạn. ComTask chạy trước theo ưu tiên và phát 0x322. HealthTask kiểm tra kết quả trước khi xác nhận image."],
  diag110: [110, "DiagTask đọc DID F200", "UDS", "DCM dùng snapshot của RTE để trả duty và trạng thái tín hiệu."],
  cycle200: [200, "ComTask phát định kỳ", "ALARM", "Alarm chu kỳ 100 ms kích hoạt ComTask để cập nhật trạng thái và phát 0x322."],
  cycle300: [300, "ComTask kiểm tra deadline", "ALARM", "Mẫu CAN đến lúc 20 ms. Tại 300 ms mới trôi qua 280 ms, nên tín hiệu vẫn hợp lệ."],
  diag320: [320, "DiagTask đọc DID F201", "UDS", "Đủ 300 ms từ mẫu hợp lệ cuối. COM báo timeout, DEM ghi sự kiện và DCM trả F201."],
  cycle400: [400, "ComTask phát trạng thái timeout", "ALARM", "ComTask phát 0x322 với duty 0% và trạng thái TIMEOUT."],
  recovery: [0, "Giữ quyền điều khiển tại bootloader", "BOOT ONLY", "Bootloader giữ trạng thái chờ bảo trì hoặc recovery. OS và application chưa khởi động."],
};

const policy = {
  selected: "B được chọn để boot thử.",
  fallback: "Image B lỗi xác thực hoặc vector. Chọn image A.",
  rollback: "Image B hợp lệ nhưng đã hết lượt thử. Quay về A.",
  maintenance: "Yêu cầu bảo trì có hiệu lực. Bỏ qua chọn image.",
  recovery: "Không tìm thấy image có thể boot. Giữ quyền tại bootloader.",
};

const signals = ["WAITING", "OK", "TIMEOUT"];
const taskStates = ["SUSPENDED", "READY", "RUNNING", "WAITING"];
const taskNames = ["InitTask", "RxTask", "ComTask", "DiagTask", "HealthTask"];
const metrics = ["Slot application", "Lượt thử B", "OSEK OS", "Duty PWM"];
const pending = "—";
const byId = (id) => document.getElementById(id);
const hex = (value) => `0x${value.toString(16).toUpperCase().padStart(8, "0")}`;
const beforeSelection = (stage) => ["power", "boot_crt", "watchdog1", "watchdog2"].includes(stage);

export function bootTaskName(id) {
  return taskNames[id] ?? String(id);
}

export function showBootExecution(calls, selected, live) {
  let task;
  if (live) {
    for (let index = 0; index <= selected; index += 1) {
      const call = calls[index];
      if (call.op === "os.run") task = call.value;
      if (index < selected && (call.op === "os.wait" || call.op === "os.terminate")) task = undefined;
    }
  }
  const label = byId("boot-execution");
  label.hidden = task === undefined;
  const prefix = selected === calls.length - 1 ? "OS đang chạy" : "Task tại mốc đang xem";
  label.textContent = task === undefined ? "" : `${prefix} ${bootTaskName(task)}`;
}

function element(tag, text) {
  const node = document.createElement(tag);
  if (text !== undefined) node.textContent = text;
  return node;
}

function tableRow(values) {
  const row = element("tr");
  row.append(...values.map((value) => element("td", value)));
  return row;
}

export function bootPlan(stage) {
  const [ms, title, summary, detail] = stages[stage];
  return {marker: `${ms} ms`, title, summary, detail};
}

export function bootStep(snapshot, calls, index) {
  const plan = bootPlan(snapshot.stage);
  const selected = snapshot.slot !== "-";
  const searching = beforeSelection(snapshot.stage);
  const warning = !searching && snapshot.reason !== "selected";
  const tx = snapshot.lastTx ? `0x${snapshot.lastTx.id}  ${snapshot.lastTx.data.match(/../g).join(" ")}` : pending;
  return {
    ...plan, badge: plan.summary, boot: snapshot, calls, x: index + 1,
    tone: warning ? "warn" : snapshot.osStarted ? "ok" : "",
    detail: snapshot.stage === "select" ? policy[snapshot.reason] : plan.detail,
    log: `Frame CAN TX gần nhất     ${tx}`,
    duty: snapshot.osStarted ? snapshot.duty : null,
    fault: snapshot.signal === 2,
    metrics: [
      {label: metrics[0], value: selected ? snapshot.slot : pending, tone: selected ? "ok" : ""},
      {label: metrics[1], value: snapshot.confirmedB ? "Đã xác nhận" : `${snapshot.attemptsB} / 2`},
      {label: metrics[2], value: snapshot.osStarted ? "Đã chạy" : "Chưa chạy", tone: snapshot.osStarted ? "ok" : ""},
      {label: metrics[3], value: snapshot.osStarted ? `${snapshot.duty}%` : pending,
        sub: snapshot.osStarted ? signals[snapshot.signal] : "", meter: snapshot.osStarted ? snapshot.duty : null},
    ],
  };
}

export const bootReadyMetrics = metrics.map((label) => ({label, value: pending}));

export function showBootSnapshot(snapshot, layout) {
  const selected = snapshot?.slot;
  const lookup = (value) => value ? hex(value) : pending;
  const registers = [["VTOR của app", snapshot?.vtor], ["MSP của app", snapshot?.msp], ["Reset vector của app", snapshot?.resetVector]];
  byId("boot-registers").replaceChildren(...registers.map(([label, value]) => {
    const pair = element("div");
    pair.append(element("dt", label), element("dd", lookup(value)));
    return pair;
  }));
  byId("boot-layout").replaceChildren(...layout.map(({name, kind, address, length}) => {
    const size = length % 1024 === 0 ? `${length / 1024} KiB` : `${length} B`;
    const row = tableRow([`${kind.toUpperCase()} · ${name}`, hex(address), hex(address + length - 1), size]);
    if (name === `Application slot ${selected}`) row.classList.add("boot-selected");
    return row;
  }));
  const checked = snapshot && !beforeSelection(snapshot.stage);
  const verification = (valid) => valid ? "hợp lệ" : "không hợp lệ";
  const decision = snapshot?.confirmedB ? "HealthTask đã xác nhận B." : policy[snapshot?.reason];
  byId("boot-policy").textContent = !checked ? "Chưa kiểm tra image."
    : snapshot.reason === "maintenance" ? policy.maintenance
    : `A ${verification(snapshot.validA)} · B ${verification(snapshot.validB)}. ${decision}`;
  const ram = (values) => `.data ${hex(values[0])} · .bss ${hex(values[1])} · .noinit ${hex(values[2])}`;
  byId("boot-ram").textContent = snapshot
    ? `Snapshot sau ${bootPlan(snapshot.stage).title}. Boot RAM ${ram(snapshot.bootRam)}. App RAM ${ram(snapshot.appRam)}.`
    : "Chưa chạy startup. Bản đồ địa chỉ lấy từ cấu hình của tiến trình C.";
  byId("boot-clock").textContent = snapshot?.osStarted ? `${snapshot.ms} ms` : "OS chưa chạy";
  byId("boot-alarm").textContent = snapshot?.alarms.length ? snapshot.alarms.map((alarm) => {
    const cadence = alarm.cycle ? `chu kỳ ${alarm.cycle} ms` : "một lần";
    const status = alarm.armed ? `đến hạn ${alarm.due} ms` : "đã tắt";
    return `${alarm.task} · ${cadence} · ${status}`;
  }).join(" | ") : "Chưa có alarm hoạt động.";
  byId("boot-tasks").replaceChildren(...(snapshot?.tasks ?? []).map((task) =>
    tableRow([task.name, task.extended ? "EXTENDED" : "BASIC", task.priority, taskStates[task.state], task.runs])
  ));
}
