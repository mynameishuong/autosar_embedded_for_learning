"use strict";

import {flowInspector} from "/detail.js";
import {bootPlan, bootReadyMetrics, bootStep, showBootExecution, showBootSnapshot} from "/boot.js";

const el = (id) => document.getElementById(id);
const stateNames = ["WAITING", "OK", "TIMEOUT"];
const elements = {
  workspace: el("workspace"), notice: el("notice"), events: el("events"),
  previous: el("previous"), next: el("next"), play: el("play"), reset: el("reset"), speed: el("speed"),
  can: el("can-mode"), drivers: el("driver-mode"), form: el("driver-form"),
  boot: el("boot-mode"), bootForm: el("boot-form"), bootPanel: el("boot-panel"),
  dialog: el("test-dialog"), retry: el("retry-tests"),
};

let steps = [];
let schedule = [];
let driverLog = [];
let activeIndex = -1;
let liveId = null;
let mode = "can";
let bootLayout = [];
let stepPending = false;
let failed = false;
let playing = false;
let eventOnly = false;
let pendingCalls = [];
let visibleLiveCursor = -1;
let playbackTimer = null;
let playbackRound = 0;
let fanAnimation;
let requestSerial = 0;
let testing = false;
const reducedMotion = matchMedia("(prefers-reduced-motion: reduce)");
const showCallTrace = flowInspector({
  pauseSimulation: stopPlayback,
  continueMarker: advance,
  onSelection: renderFlow,
});

function node(tag, className, text) {
  const item = document.createElement(tag);
  if (className) item.className = className;
  if (text !== undefined) item.textContent = text;
  return item;
}

async function getJson(path, options) {
  const response = await fetch(path, options);
  const data = await response.json();
  if (!response.ok) throw new Error(data.error || `HTTP ${response.status}`);
  return data;
}

function post(path, data = {}) {
  return getJson(`${path}?${new URLSearchParams(data)}`, { method: "POST" });
}

function bytes(hex) {
  return hex.match(/../g)?.join(" ") || "(rỗng)";
}

function frameSummary(frame) {
  return `${frame.id}  ${bytes(frame.data)}`;
}

function describeFrame(frame) {
  if (frame.id === "322" && frame.data.length === 4) {
    const duty = parseInt(frame.data.slice(0, 2), 16);
    const state = stateNames[parseInt(frame.data.slice(2, 4), 16)];
    return `Duty ${duty}% · ${state}`;
  }
  if (frame.id === "7E8") {
    if (frame.data.slice(2, 4) === "7F") {
      return `UDS negative response · NRC 0x${frame.data.slice(6, 8)}`;
    }
    if (frame.data.slice(4, 8) === "F200") {
      const duty = parseInt(frame.data.slice(8, 10), 16);
      return `DID F200 · duty ${duty}% · ${stateNames[parseInt(frame.data.slice(10, 12), 16)]}`;
    }
    if (frame.data.slice(4, 8) === "F201") {
      const active = frame.data.slice(8, 10) === "01";
      return `DID F201 · timeout ${active ? "đang có" : "đã xóa"} · ${parseInt(frame.data.slice(10, 12), 16)} lần`;
    }
  }
  return "";
}

function canStep(step, calls) {
  const input = step.input;
  const marker = `${step.ms} ms`;
  const summary = input ? frameSummary(input) : step.tx.map(frameSummary).join(" · ") || "Tick";
  const title = !input ? "Phát trạng thái quạt"
    : input.id === "7E0" ? "Truy vấn UDS"
    : step.accepted ? "Nhận lệnh quạt" : "Từ chối frame CAN";
  const result = {
    marker, title, summary, input, tx: step.tx, accepted: step.accepted,
    x: step.ms, duty: step.duty, fault: step.state === 2, calls,
  };
  const timeout = step.state === 2;
  result.metrics = [
    {label: "Duty PWM", value: `${step.duty}%`, meter: step.duty},
    {label: "Trạng thái COM", value: stateNames[step.state], tone: timeout ? "warn" : step.state === 1 ? "ok" : ""},
    {label: "Mẫu gần nhất", value: step.temperature === null ? "—" : `${step.temperature} °C`,
      sub: step.enabled === null ? "Chưa có lệnh" : `Quạt ${step.enabled ? "bật" : "tắt"} · ${step.lastInputMs} ms`},
    {label: "Timeout DEM", value: `${step.timeoutCount} lần`, sub: timeout ? "Đang timeout" : "Không có lỗi hiện tại", tone: timeout ? "warn" : ""},
  ];

  if (!input) {
    const published = step.tx.length > 0;
    result.title = published ? title : "Chạy tick ECU";
    result.badge = published ? "CAN TX" : "TICK";
    result.tone = timeout ? "warn" : "ok";
    result.detail = published
      ? `ECU chạy tác vụ định kỳ và phát frame 0x322 với duty ${step.duty}% và trạng thái ${stateNames[step.state]}.`
      : "ECU cập nhật thời gian và trạng thái. Chưa đến mốc phát CAN tiếp theo.";
  } else if (!step.accepted) {
    result.badge = "RX REJECT";
    result.tone = "warn";
    result.detail = "ECU từ chối frame. Mốc nhận lệnh hợp lệ không thay đổi.";
  } else if (input.id === "7E0") {
    const response = step.tx[0];
    const did = input.data.slice(4, 8);
    const nrc = response?.data.slice(2, 4) === "7F";
    result.title = nrc ? "Phản hồi UDS âm" : `Đọc DID ${did}`;
    result.badge = nrc ? `NRC 0x${response.data.slice(6, 8)}` : "UDS 0x22";
    result.tone = nrc ? "warn" : "ok";
    result.detail = nrc
      ? "DCM nhận được yêu cầu và trả mã lỗi UDS."
      : did === "F201"
        ? "DCM trả cờ timeout và số lần ghi nhận từ DEM tại thời điểm truy vấn."
        : "DCM trả duty và trạng thái tín hiệu mà RTE đang giữ.";
  } else {
    result.badge = "RX OK";
    result.tone = "ok";
    result.detail = `COM nhận ${step.temperature} °C và cờ ${step.enabled ? "bật" : "tắt"} quạt. CabinFan cập nhật duty ${step.duty}% trước lần phát trạng thái kế tiếp.`;
  }
  return result;
}

const driverStages = [
  ["BOOT ", "Khởi tạo phiên", "BOOT", "", "Khởi tạo hai endpoint radio, sinh key phiên bằng CNG và chuẩn bị ảnh flash."],
  ["RX rejected ", "Từ chối gói sai tag", "AUTH REJECT", "warn", "AES-GCM xác minh tag thất bại. Lệnh không được đưa vào CAN/COM."],
  ["RX authenticated ", "Xác thực lệnh hợp lệ", "AUTH OK", "ok", "ECU xác thực, giải mã lệnh và tiếp nhận sequence hợp lệ."],
  ["CAN ", "Xử lý lệnh qua CAN", "CAN TX", "ok", "Lệnh quạt đi qua CAN/COM và CabinFan tính duty. ECU phát payload trạng thái trên 0x322."],
  ["FLASH ", "Ghi và kiểm tra flash", "FLASH OK", "ok", "Journal ký HMAC, xóa sector đích, ghi dữ liệu và so sánh bản đọc lại."],
  ["RESTART ", "Phục hồi bản ghi", "READBACK OK", "ok", "Khởi tạo lại driver và đọc bản ghi hợp lệ từ ảnh flash đang giữ trong tiến trình."],
  ["PWM ", "Áp dụng duty PWM", "PWM OK", "ok", "Driver I/O cấu hình đầu ra PWM mô phỏng dựa trên duty vừa đọc lại."],
  ["TX decrypted ", "Panel giải mã phản hồi", "ROUND TRIP OK", "ok", "ECU mã hóa trạng thái theo chiều trả về. Panel xác thực và đọc duty cùng trạng thái."],
];

function driverSteps(entries) {
  let temperature = "—";
  let enable = "";
  let duty = null;
  let appliedDuty = null;
  let flash = "Chờ ghi";
  let reply = "Đang chờ";
  return entries.map(({event: line, calls}, index) => {
    const stage = driverStages.find((entry) => line.startsWith(entry[0])) ||
      ["", "Log driver", "LOG", "", "Dòng log do C simulator trả về."];
    const [, title, badge, tone, detail] = stage;
    const command = line.match(/^RX authenticated (-?\d+) C enable=([01])$/);
    if (command) {
      temperature = `${command[1]} °C`;
      enable = command[2] === "1" ? "Quạt bật" : "Quạt tắt";
    }
    const frame = line.match(/-> 322 ([0-9A-F]{2})[0-9A-F]{2}$/);
    if (frame) duty = parseInt(frame[1], 16);
    const pwm = line.match(/^PWM configured duty=(\d+) period=/);
    if (pwm) appliedDuty = Number(pwm[1]);
    if (line.startsWith("FLASH ")) flash = "Đã ghi";
    if (line.startsWith("RESTART ")) flash = "Đã phục hồi";
    if (line.startsWith("TX decrypted ")) reply = "Đã giải mã";
    return {
      marker: `Bước ${index + 1}`, title, badge, tone, detail, log: line, summary: badge,
      x: index + 1, duty, appliedDuty, calls,
      metrics: [
        {label: "Lệnh hợp lệ", value: temperature, sub: enable},
        {label: "Duty lệnh", value: duty === null ? "—" : `${duty}%`, meter: duty},
        {label: "Flash", value: flash, tone: flash === "Chờ ghi" ? "" : "ok"},
        {label: "Phản hồi", value: reply, tone: reply === "Đã giải mã" ? "ok" : ""},
      ],
    };
  });
}

function plannedStep(command, index) {
  if (mode === "boot") return bootPlan(command);
  if (mode === "drivers") {
    return {
      marker: `Bước ${index + 1}`,
      title: driverStages[index]?.[1] || "Driver",
      summary: "Chờ chạy",
    };
  }
  const [ms, action, id, data] = command.split(/\s+/);
  return {
    marker: `${ms} ms`,
    title: action === "tick" ? "Tick ECU" : id === "7E0" ? "Truy vấn UDS" : "Nhận frame CAN",
    summary: action === "tick" ? "Chờ chạy" : `RX ${id}  ${bytes(data)}`,
  };
}

function renderTimeline() {
  el("event-count").textContent = `${steps.length} / ${schedule.length} đã chạy`;
  const scroll = elements.events.scrollTop;
  elements.events.replaceChildren(...schedule.map((command, index) => {
    const executed = steps[index];
    const step = executed || plannedStep(command, index);
    const item = node("li");
    const button = node("button", "event-button");
    button.type = "button";
    button.disabled = !executed;
    button.append(node("span", "event-label", step.title), node("span", "event-time", step.marker),
      node("span", "event-summary mono", step.summary));
    button.addEventListener("click", () => {
      if (pendingCalls.length || stepPending) return;
      stopPlayback();
      selectStep(index);
    });
    item.append(button);
    return item;
  }));
  elements.events.scrollTop = scroll;
}

function markActiveEvent(index) {
  const item = elements.events.children[index];
  if (!item || item.firstElementChild.hasAttribute("aria-current")) return;
  elements.events.querySelector("[aria-current]")?.removeAttribute("aria-current");
  item.firstElementChild.setAttribute("aria-current", "step");
  const active = item.getBoundingClientRect();
  const list = elements.events.getBoundingClientRect();
  if (active.top < list.top) elements.events.scrollTop += active.top - list.top - 5;
  if (active.bottom > list.bottom) elements.events.scrollTop += active.bottom - list.bottom + 5;
}

function renderMetrics(step) {
  el("metrics").replaceChildren(...step.metrics.map((metric) => {
    const card = node("div", "metric");
    card.append(node("div", "metric-label", metric.label), node("div", `metric-value ${metric.tone || ""}`, metric.value));
    if (metric.sub) card.append(node("div", "metric-sub", metric.sub));
    if (metric.meter !== undefined && metric.meter !== null) {
      const meter = node("meter");
      meter.max = 100;
      meter.value = metric.meter;
      meter.setAttribute("aria-label", metric.label);
      card.append(meter);
    }
    return card;
  }));
}

function frameCard(title, frames, empty, decode = false) {
  const card = node("section", "io-card");
  card.append(node("h3", "", title));
  if (!frames.length) card.append(node("p", "io-detail", empty));
  for (const frame of frames) {
    const row = node("div", "frame mono");
    row.append(node("span", "frame-id", `0x${frame.id}`), node("span", "frame-data", bytes(frame.data)));
    card.append(row);
    const detail = decode ? describeFrame(frame) : "";
    if (detail) card.append(node("p", "io-detail", detail));
  }
  return card;
}

function renderIO(step) {
  const io = el("io");
  io.classList.toggle("single", step.log !== undefined);
  if (step.log !== undefined) {
    const card = node("section", "io-card");
    card.append(node("h3", "", "Log C simulator"), node("pre", "console", step.log));
    io.replaceChildren(card);
    return;
  }
  const inputTitle = step.input ? step.accepted ? "CAN RX · Đã nhận" : "CAN RX · Từ chối" : "Sự kiện đầu vào";
  io.replaceChildren(frameCard(inputTitle, step.input ? [step.input] : [], "Scheduler tick"),
    frameCard("CAN TX", step.tx, "Không phát frame ở bước này.", true));
}

const moduleNames = {
  "ecum.c": "EcuM", "can_if.c": "CanIf", "pdu_r.c": "PduR", "com.c": "COM",
  "dcm.c": "DCM", "dem.c": "DEM", "rte.c": "RTE", "cabin_fan.c": "CabinFan",
  "driver_demo.c": "Driver demo", "radio.c": "Radio", "secure.c": "Secure",
  "crypto_service.c": "Csm", "crypto_cng.c": "Crypto CNG", "bus.c": "CAN bus",
  "nv_record.c": "NvM", "mem.c": "Mem", "board.c": "PWM / I/O",
  "boot_model.c": "Bootloader", "host_osek.c": "OSEK OS", "boot_demo.c": "Reset / boot",
};

function moduleFor(call) {
  if (call.function.startsWith("HostCryIf_")) return "CryIf";
  if (call.op === "can.transmit") return "CanIf TX";
  if (call.op === "boot.copy_data" || call.op === "boot.zero_bss") return "C runtime";
  if (call.file === "boot_demo.c" && call.op.startsWith("app.")) return "Application";
  return moduleNames[call.file] || call.file;
}

function renderFlow(calls, selected = -1, live = false, allDone = false) {
  visibleLiveCursor = live ? selected : -1;
  if (live) markActiveEvent(steps.length);
  showBootExecution(calls, selected, live && mode === "boot");
  const flow = el("event-flow");
  const blocks = [];
  for (const [index, call] of calls.entries()) {
    const label = moduleFor(call);
    if (blocks.at(-1)?.label === label) blocks.at(-1).end = index;
    else blocks.push({label, start: index, end: index});
  }
  let active;
  flow.replaceChildren(...blocks.flatMap((block, index) => {
    const here = !allDone && selected >= block.start && selected <= block.end;
    const done = allDone || block.end < selected;
    const chip = node("span", `flow-node${here ? " active" : done ? " visited" : ""}`, block.label);
    if (here) {
      active = chip;
      chip.setAttribute("aria-current", "step");
    }
    const arrow = node("span", `flow-link${here || done ? " visited" : ""}`, "→");
    arrow.setAttribute("aria-hidden", "true");
    return index === 0 ? [chip] : [arrow, chip];
  }));
  const checkpoint = calls[selected];
  el("flow-caption").textContent = checkpoint
    ? `${allDone ? "Đã hoàn tất" : live && selected === calls.length - 1 ? "Mốc đang chờ" : "Đang xem"} · ${moduleFor(checkpoint)} · ${checkpoint.function}()`
    : "";
  if (active) {
    const pane = flow.getBoundingClientRect();
    const target = active.getBoundingClientRect();
    if (target.right > pane.right) {
      flow.scrollLeft += target.right - pane.right + 4;
    } else if (target.left < pane.left) {
      flow.scrollLeft -= pane.left - target.left + 4;
    }
  }
}

function updateFan(duty, caption) {
  const shell = el("fan-shell");
  if (fanAnimation) fanAnimation.cancel();
  shell.classList.toggle("rotating", duty > 0);
  el("fan-caption").textContent = caption || (duty > 0 ? `PWM ${duty}%` : "Đang dừng");
  if (duty > 0 && !reducedMotion.matches) {
    fanAnimation = shell.firstElementChild.animate(
      [{transform: "rotate(0deg)"}, {transform: "rotate(360deg)"}],
      {duration: 1800 - 13 * duty, iterations: Infinity}
    );
  }
}

function drawChart() {
  const canvas = el("duty-chart");
  const width = canvas.clientWidth;
  const height = canvas.clientHeight;
  if (!width || !height) return;
  const ratio = window.devicePixelRatio || 1;
  canvas.width = Math.round(width * ratio);
  canvas.height = Math.round(height * ratio);
  const ctx = canvas.getContext("2d");
  ctx.scale(ratio, ratio);
  const left = 29, right = width - 22, top = 12, bottom = height - 24;
  const stepAxis = mode !== "can";
  const start = stepAxis ? 1 : 0;
  const finalCommand = schedule.at(-1);
  const finish = stepAxis ? schedule.length : Number(finalCommand?.split(/\s+/)[0]);
  const x = (time) => left + (time - start) * (right - left) / Math.max(1, (finish || 0) - start);
  const y = (percent) => bottom - percent * (bottom - top) / 100;
  ctx.font = "11px Consolas, monospace";
  ctx.fillStyle = "#9aafbd";
  ctx.strokeStyle = "#2a3c49";
  for (const tick of [0, 50, 100]) {
    ctx.beginPath();
    ctx.moveTo(left, y(tick));
    ctx.lineTo(right, y(tick));
    ctx.stroke();
    ctx.fillText(String(tick), 1, y(tick) + 4);
  }
  if (finish > start) {
    ctx.textAlign = "center";
    for (const fraction of [0, 1 / 3, 2 / 3, 1]) {
      const tick = Math.round(start + (finish - start) * fraction);
      ctx.fillText(String(tick), x(tick), height - 7);
    }
    ctx.textAlign = "start";
  }

  const series = steps.slice(0, activeIndex + 1).filter((point) => point.duty !== null);
  if (!series.length) {
    ctx.textAlign = "center";
    ctx.fillText("Chưa có mẫu PWM", (left + right) / 2, y(65));
    canvas.setAttribute("aria-label", "Chưa có mẫu PWM");
    return;
  }
  const first = series[0];
  const last = series.at(-1);
  ctx.beginPath();
  ctx.moveTo(x(first.x), y(first.duty));
  let previous = first;
  for (const point of series.slice(1)) {
    ctx.lineTo(x(point.x), y(previous.duty));
    ctx.lineTo(x(point.x), y(point.duty));
    previous = point;
  }
  ctx.strokeStyle = "#69e5cc";
  ctx.lineWidth = 2;
  ctx.stroke();
  ctx.beginPath();
  ctx.arc(x(last.x), y(last.duty), 4, 0, 2 * Math.PI);
  ctx.fillStyle = last.fault ? "#ffca80" : "#69e5cc";
  ctx.fill();
  canvas.setAttribute("aria-label", `Đồ thị PWM có ${series.length} mẫu, duty tại bước đang xem là ${last.duty}%`);
}

function updateControls() {
  const history = activeIndex < steps.length - 1;
  const complete = schedule.length > 0 && steps.length === schedule.length;
  const status = el("run-state");
  status.className = "run-state";
  if (failed) {
    status.classList.add("warn");
    status.textContent = "Phiên bị lỗi";
  } else if (playing || stepPending) {
    status.classList.add("live");
    status.textContent = playing ? eventOnly ? "Đang chạy một bước" : "Đang chạy tự động" : "Đang thực thi mốc";
  } else if (pendingCalls.length) {
    status.textContent = "Đang dừng tại mốc code";
  } else if (history) {
    status.classList.add("history");
    status.textContent = "Đang xem lịch sử";
  } else {
    status.textContent = complete ? "Đã hoàn tất" : !liveId ? "Đang mở phiên" : steps.length ? "Đang dừng" : "Sẵn sàng";
  }
  elements.play.textContent = playing ? "Tạm dừng" : "Chạy tự động";
  elements.play.setAttribute("aria-pressed", String(playing));
  elements.play.disabled = !playing && (!liveId || stepPending || failed || (complete && !history));
  elements.next.disabled = !liveId || playing || stepPending || (!history && (complete || failed));
  elements.next.textContent = history ? "Bước tiếp" : pendingCalls.length ? "Chạy hết bước" : "Chạy một bước";
  elements.previous.disabled = activeIndex < 1 || stepPending || pendingCalls.length > 0;
  el("step-count").textContent = `${pendingCalls.length ? steps.length + 1 : activeIndex + 1} / ${schedule.length}`;
}

function selectStep(index, last = false) {
  activeIndex = Math.max(0, Math.min(steps.length - 1, index));
  const step = steps[activeIndex];
  if (!step) return;
  updateControls();
  el("event-marker").textContent = step.marker;
  el("event-title").textContent = step.title;
  el("event-detail").textContent = step.detail;
  const badge = el("event-badge");
  badge.className = `badge ${step.tone}`;
  badge.textContent = step.badge;
  renderFlow(step.calls || [], last ? (step.calls?.length || 0) - 1 : 0, false, last);
  renderMetrics(step);
  renderIO(step);
  if (step.boot) showBootSnapshot(step.boot, bootLayout);
  const calls = step.calls || [];
  const source = showCallTrace(calls, {index: last && calls.length ? calls.length - 1 : 0, completed: last});
  const fanDuty = mode === "drivers" ? step.appliedDuty : step.duty;
  updateFan(fanDuty, fanDuty === null ? "Chờ cấu hình PWM" : "");
  drawChart();

  markActiveEvent(activeIndex);
  return source;
}

function showReady() {
  el("event-marker").textContent = "Trước bước đầu tiên";
  el("event-title").textContent = mode === "boot" ? "ECU đang chờ cấp nguồn" : "Bắt đầu mô phỏng";
  el("event-detail").textContent = mode === "boot"
    ? "Chọn kịch bản và Bấm nguồn để xem trọn luồng. Chạy một bước nếu muốn quan sát từng giai đoạn."
    : "Chạy một bước để theo dõi từng mốc của một sự kiện. Có thể tạm dừng trước bất kỳ mốc nào.";
  const badge = el("event-badge");
  badge.className = "badge";
  badge.textContent = "ĐANG CHỜ";
  renderFlow([]);
  renderMetrics({metrics: mode === "boot" ? bootReadyMetrics : (mode === "drivers"
    ? ["Lệnh hợp lệ", "Duty lệnh", "Flash", "Phản hồi"]
    : ["Duty PWM", "Trạng thái COM", "Mẫu gần nhất", "Timeout DEM"]).map((label) => ({label, value: "—"}))});
  el("io").replaceChildren();
  showCallTrace([]);
  if (mode === "boot") showBootSnapshot(null, bootLayout);
  updateFan(0, "Chờ bước đầu tiên");
  drawChart();
  updateControls();
}

function stopPlayback() {
  clearTimeout(playbackTimer);
  playing = false;
  playbackRound += 1;
  updateControls();
}

function showError(error) {
  elements.notice.hidden = false;
  elements.notice.classList.add("error");
  elements.notice.textContent = error.message;
}

async function advance() {
  if (!pendingCalls.length && activeIndex < steps.length - 1) {
    await selectStep(activeIndex + 1);
    return "event";
  }
  if (!liveId || stepPending || failed || steps.length === schedule.length) return false;
  const serial = requestSerial;
  const index = steps.length;
  stepPending = true;
  updateControls();
  try {
    const latest = pendingCalls.length - 1;
    if (latest >= 0 && (visibleLiveCursor !== latest || el("detail").hidden)) {
      const shown = await showCallTrace(pendingCalls, {live: true, open: true, index: latest});
      if (!shown) {
        stopPlayback();
        showError(new Error("Chưa hiển thị được dòng source. Tiến trình đang dừng tại mốc này."));
        return false;
      }
      return "mark";
    }
    const result = await post("/api/live/mark", {id: liveId, index, cursor: pendingCalls.length});
    if (serial !== requestSerial) return false;
    if (result.index !== index) throw new Error("Kết quả trả về sai thứ tự bước.");
    if (result.call) {
      if (result.cursor !== pendingCalls.length) throw new Error("Mốc source trả về sai thứ tự.");
      if (!pendingCalls.length) {
        const planned = plannedStep(schedule[index], index);
        el("event-marker").textContent = planned.marker;
        el("event-title").textContent = planned.title;
        el("event-detail").textContent = planned.detail || "Tiến trình C dừng trước dòng đang tô. Chọn Thực thi mốc hoặc tiếp tục chạy để sang mốc kế tiếp.";
        el("event-badge").className = "badge";
        el("event-badge").textContent = "ĐANG XỬ LÝ";
        el("io").replaceChildren();
      }
      pendingCalls.push(result.call);
      const shown = await showCallTrace(pendingCalls, {live: true, open: true, index: result.cursor});
      if (!shown && playing && serial === requestSerial) {
        stopPlayback();
        showError(new Error("Chưa hiển thị được dòng source. Tiến trình đang dừng tại mốc này."));
      }
      return "mark";
    }
    if (mode === "boot") {
      steps.push(bootStep(result.event, result.calls, index));
    } else if (mode === "drivers") {
      driverLog.push(result);
      steps = driverSteps(driverLog);
    } else {
      steps.push(canStep(result.event, result.calls));
    }
    pendingCalls = [];
    renderTimeline();
    await selectStep(index, true);
    return "event";
  } catch (error) {
    if (serial === requestSerial) {
      failed = true;
      stopPlayback();
      showError(error);
    }
    return false;
  } finally {
    if (serial === requestSerial) {
      stepPending = false;
      updateControls();
    }
  }
}

async function runNext(round) {
  const advanced = await advance();
  if (!playing || round !== playbackRound) return;
  if (advanced && !(eventOnly && advanced === "event") && activeIndex + 1 < schedule.length) {
    const delay = Number(elements.speed.value) / (advanced === "mark" ? 4 : 2);
    playbackTimer = setTimeout(() => runNext(round), delay);
  } else {
    stopPlayback();
  }
}

function startPlayback(oneEvent = false) {
  if (playing) {
    stopPlayback();
    return;
  }
  playing = true;
  eventOnly = oneEvent;
  updateControls();
  runNext(++playbackRound);
}

function closeRun(id) {
  if (id) post("/api/live/close", {id}).catch(() => {});
}

async function loadScenario(selectedMode, runOnLoad = false) {
  stopPlayback();
  const position = ++requestSerial;
  closeRun(liveId);
  liveId = null;
  mode = selectedMode;
  const isBoot = mode === "boot";
  const isDriver = mode === "drivers";
  steps = [];
  schedule = [];
  driverLog = [];
  pendingCalls = [];
  activeIndex = -1;
  stepPending = false;
  failed = false;
  for (const [button, active] of [[elements.can, mode === "can"], [elements.drivers, isDriver], [elements.boot, isBoot]]) {
    button.classList.toggle("current", active);
    button.setAttribute("aria-pressed", String(active));
  }
  elements.form.hidden = !isDriver;
  elements.bootForm.hidden = !isBoot;
  elements.bootPanel.hidden = !isBoot;
  elements.reset.hidden = isDriver;
  el("scenario-source").textContent = isBoot ? "boot_demo.c" : isDriver ? "driver_demo.c" : "demo.trace";
  el("chart-title").textContent = isBoot ? "Duty PWM theo giai đoạn boot" : isDriver ? "Duty lệnh theo bước" : "Duty theo thời gian (ms)";
  elements.workspace.hidden = true;
  elements.notice.hidden = false;
  elements.notice.classList.remove("error");
  elements.notice.textContent = "Đang mở tiến trình mô phỏng C…";
  updateFan(0, "Chờ bước đầu tiên");
  updateControls();
  try {
    const query = {
      temperature: el("temperature").value, enabled: el("fan-enable").checked ? "1" : "0",
    };
    if (isBoot && !bootLayout.length) bootLayout = await getJson("/api/boot/layout");
    if (position !== requestSerial) return;
    const payload = await post(`/api/live/${selectedMode}`, isBoot ? {scenario: el("boot-scenario").value} : isDriver ? query : {});
    if (position !== requestSerial) {
      closeRun(payload.id);
      return;
    }
    liveId = payload.id;
    schedule = payload.schedule;
    if (!schedule.length) throw new Error("Kịch bản không có sự kiện.");
    elements.notice.hidden = true;
    elements.workspace.hidden = false;
    renderTimeline();
    showReady();
    if (runOnLoad) startPlayback();
  } catch (error) {
    if (position === requestSerial) {
      failed = true;
      updateControls();
      showError(error);
    }
  }
}

async function runTests() {
  if (testing) return;
  testing = true;
  elements.retry.disabled = true;
  const status = el("test-status");
  const log = el("test-log");
  const checks = el("test-checks");
  checks.hidden = true;
  status.className = "badge";
  status.textContent = "Đang kiểm thử";
  log.textContent = "Đang build và chạy bộ test C, đối chiếu trace và kiểm tra ARXML…";
  try {
    const result = await getJson("/api/tests", {method: "POST"});
    const ok = result.exitCode === 0;
    status.className = `badge ${ok ? "ok" : "warn"}`;
    status.textContent = ok ? "Tất cả kiểm thử đạt" : `Kiểm thử lỗi · exit ${result.exitCode}`;
    log.textContent = result.log.trim() || "(Không có log)";
    const passes = result.log.split(/\r?\n/).filter((line) => /^(Passed |PASS |ARXML checks passed:)/.test(line));
    checks.replaceChildren(...passes.map((line) => node("li", "", line)));
    checks.hidden = passes.length === 0;
  } catch (error) {
    status.className = "badge warn";
    status.textContent = "Không chạy được test";
    log.textContent = error.message;
  } finally {
    testing = false;
    elements.retry.disabled = false;
  }
}

elements.can.addEventListener("click", () => loadScenario("can"));
elements.drivers.addEventListener("click", () => loadScenario("drivers"));
elements.boot.addEventListener("click", () => loadScenario("boot"));
elements.form.addEventListener("submit", (event) => { event.preventDefault(); loadScenario("drivers"); });
elements.bootForm.addEventListener("submit", (event) => { event.preventDefault(); loadScenario("boot", true); });
el("boot-scenario").addEventListener("change", () => loadScenario("boot"));
elements.previous.addEventListener("click", () => { stopPlayback(); selectStep(activeIndex - 1); });
elements.next.addEventListener("click", () => startPlayback(true));
elements.play.addEventListener("click", () => startPlayback());
elements.reset.addEventListener("click", () => loadScenario(mode));
new ResizeObserver(drawChart).observe(el("duty-chart"));
el("open-tests").addEventListener("click", () => { stopPlayback(); elements.dialog.showModal(); runTests(); });
elements.retry.addEventListener("click", runTests);
window.addEventListener("pagehide", (event) => {
  if (liveId && !event.persisted) {
    navigator.sendBeacon(`/api/live/close?${new URLSearchParams({id: liveId})}`);
  }
});

el("local-address").textContent = location.host;
getJson("/api/info").then((info) => {
  elements.drivers.disabled = !info.drivers;
  elements.boot.disabled = !info.boot;
  if (!info.drivers) elements.drivers.title = "Demo driver cần Windows CNG";
  if (!info.boot) elements.boot.title = "Demo boot cần Windows CNG";
}).catch(() => { /* The scenario request displays server errors. */ });
loadScenario("can");
