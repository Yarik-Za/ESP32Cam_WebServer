// Запросы идут строго по очереди: ESP32 обслуживает их в одном цикле.
const api = (() => {
  let base = window.APP_CONFIG.apiBase;

  function setBase(ip) {
    if (ip) base = `http://${ip}`;
  }
  let queue = Promise.resolve();
  let pending = 0;

  async function send(path, body, timeout) {
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), timeout);
    try {
      const response = await fetch(base + path, {
        method: body ? "POST" : "GET",
        body: body ? new URLSearchParams(body) : undefined,
        cache: "no-store",
        signal: controller.signal
      });
      const data = await response.json();
      if (!response.ok || data.success === false) throw new Error(data.error || "HTTP " + response.status);
      return data;
    } catch (error) {
      if (error.name === "AbortError") throw new Error("Камера не ответила вовремя");
      if (error instanceof TypeError || error instanceof SyntaxError) throw new Error("Нет связи с камерой");
      throw error;
    } finally {
      clearTimeout(timer);
    }
  }

  function request(path, body, timeout = 10000) {
    pending++;
    const result = queue.then(() => send(path, body, timeout)).finally(() => pending--);
    queue = result.catch(() => {});
    return result;
  }

  return {
    setBase,
    busy: () => pending > 0,
    status: () => request("/api/status"),
    start: () => request("/api/start", {}),
    stop: () => request("/api/stop", {}),
    flash: brightness => request("/api/flash", { brightness }),
    settings: values => request("/api/settings", values),
    wifi: (ssid, password) => request("/api/settings", { ssid, password }, 25000),
    hostname: hostname => request("/api/hostname", { hostname }),
    scan: () => request("/api/scan", null, 20000),
    streamUrl: () => base + "/stream?t=" + Date.now()
  };
})();
