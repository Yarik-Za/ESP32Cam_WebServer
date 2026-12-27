const $ = id => document.getElementById(id);
const tg = window.Telegram?.WebApp;
let status = null, watching = false, busy = false, nameEdited = false, dragging = false;

function message(text, error = false) {
  $("msg").textContent = text;
  $("msg").className = error ? "error" : "";
}

function video(on) {
  if (on) $("video").src = api.streamUrl();
  else $("video").removeAttribute("src");
  $("video").hidden = !on;
  $("stub").hidden = on;
}

function paintFlash() {
  $("flashOut").textContent = $("flash").value + " / 50";
  $("flash").style.setProperty("--p", $("flash").value * 2 + "%");
}

function online(ok) {
  document.body.classList.toggle("off", !ok);
  $("state").textContent = ok ? "В сети" : "Нет связи";
}

function render() {
  $("toggle").disabled = busy || !status;
  $("toggle").textContent = watching ? "■ Остановить" : "▶ Запустить";
  if (!status) return;
  const s = status;
  online(true);
  $("temp").textContent = typeof s.temperature === "number" ? s.temperature.toFixed(1).replace(".", ",") + " °C" : "—";
  $("link").textContent = s.connected ? "Подключено" : s.configMode ? "Точка доступа" : "Отключено";
  $("ip").textContent = s.ip || "—";
  $("uptime").textContent = `${Math.floor(s.uptime / 3600)} ч ${Math.floor(s.uptime / 60) % 60} мин`;
  $("ready").textContent = s.cameraReady ? "Готова" : "Недоступна";
  if (!dragging) { $("flash").value = s.flash; paintFlash(); }
  if (document.activeElement !== $("size")) $("size").value = s.frameSize;
  const level = s.quality <= 12 ? "8" : s.quality <= 24 ? "20" : "30";
  for (const b of $("quality").children) b.classList.toggle("on", b.dataset.v === level);
  $("hmirror").checked = s.hmirror;
  $("vflip").checked = s.vflip;
  if (!nameEdited) $("host").value = s.hostname;
}

async function refresh() {
  try {
    status = await api.status();
    api.setBase(status.ip);
    if (watching && !status.streaming && !busy) {
      if (status.stopReason === "manual") {
        watching = false;
        video(false);
        message("Трансляцию остановили с другого устройства");
      } else {
        await api.start();
        video(true);
      }
    }
    render();
  } catch (error) {
    online(false);
    message(error.message, true);
  }
}

async function action(task, done) {
  try {
    await task();
    message(done);
  } catch (error) {
    message(error.message, true);
  }
  await refresh();
}

$("toggle").onclick = async () => {
  const start = !watching;
  busy = true;
  render();
  await action(async () => {
    if (start) await api.start();
    else {
      watching = false;
      video(false);
      await api.stop();
    }
    watching = start;
    if (start) video(true);
  }, start ? "Запускаем видео…" : "Трансляция остановлена");
  busy = false;
  render();
};
$("video").onload = () => message("");
$("video").onerror = () => {
  if (!watching) return;
  message("Нет изображения, переподключаемся…", true);
  setTimeout(() => watching && !document.hidden && video(true), 3000);
};

$("flash").oninput = () => { dragging = true; paintFlash(); };
$("flash").onchange = () => action(() => api.flash($("flash").value), "")
  .then(() => dragging = false);
$("quality").onclick = e => {
  const quality = e.target.dataset.v;
  if (quality) action(() => api.settings({ quality }), "Качество изменено");
};
$("size").onchange = () => {
  const frame_size = $("size").value;
  $("size").blur();
  action(() => api.settings({ frame_size }), "Разрешение изменено");
};
for (const key of ["hmirror", "vflip"]) {
  $(key).onchange = () => action(() => api.settings({ [key]: $(key).checked ? 1 : 0 }), "Ориентация изменена");
}

$("host").oninput = () => { nameEdited = true; $("saveName").hidden = false; };
$("saveName").onclick = () => {
  const name = $("host").value.trim();
  if (!/^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$/i.test(name))
    return message("Имя: латиница, цифры и дефис не по краям", true);
  action(async () => {
    await api.hostname(name);
    nameEdited = false;
    $("saveName").hidden = true;
  }, "Имя сохранено");
};

async function scan() {
  if ($("scan").disabled) return;
  $("scan").disabled = true;
  $("scan").textContent = "Поиск…";
  await action(async () => {
    const { networks } = await api.scan();
    networks.sort((a, b) => b.rssi - a.rssi);
    const current = networks.find(n => n.ssid === status?.ssid);
    if (current) $("rssi").textContent = current.rssi + " dBm";
    $("networks").replaceChildren(...networks.map(n => {
      const item = document.createElement("button");
      item.textContent = `${n.secure ? "🔒" : "🔓"} ${n.ssid} (${n.rssi} dBm)`;
      item.onclick = () => {
        $("newSsid").value = n.ssid;
        $("password").value = "";
        $("password").disabled = !n.secure;
        $("connect").disabled = false;
      };
      return item;
    }));
  }, "Поиск завершён");
  $("scan").disabled = false;
  $("scan").textContent = "Найти сети";
}
$("scan").onclick = scan;
$("wifiBox").ontoggle = () => $("wifiBox").open && scan();

$("connect").onclick = () => {
  const ssid = $("newSsid").value, password = $("password").value;
  if (!$("password").disabled && !password) return message("Введите пароль сети", true);
  const run = ok => ok && action(() => api.wifi(ssid, password), "Камера подключилась к новой сети");
  const question = `Переключить камеру на «${ssid}»? Связь с ней может пропасть.`;
  if (tg?.initData && tg.isVersionAtLeast("6.2")) tg.showConfirm(question, run);
  else run(confirm(question));
};

if (tg?.initData) {
  tg.ready();
  tg.expand();
  if (tg.isVersionAtLeast("8.0")) tg.requestFullscreen();
  if (tg.isVersionAtLeast("6.1")) { tg.setHeaderColor("#12141c"); tg.setBackgroundColor("#12141c"); }
}

document.addEventListener("visibilitychange", () => {
  if (watching) video(!document.hidden);
  if (!document.hidden) refresh();
});
setInterval(() => !document.hidden && !busy && !api.busy() && refresh(), 5000);
paintFlash();
refresh();
