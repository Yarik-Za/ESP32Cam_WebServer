#!/usr/bin/env python3
"""
Автоматическая проверка ESP32-CAM по сети: замена ручного QA.

Запуск:
    python3 tools/qa_device.py 192.168.31.242
    python3 tools/qa_device.py 192.168.31.242 --quick          # без ожидания автоостановки (~1 мин)
    python3 tools/qa_device.py 192.168.31.242 --with-scan      # + сканирование Wi-Fi
    python3 tools/qa_device.py 192.168.31.242 --serial /dev/cu.usbserial-110

Только стандартная библиотека Python 3.8+. Для --serial нужен pyserial
(есть в окружении PlatformIO, иначе: pip install pyserial). Монитор порта
(pio device monitor) и вкладка с панелью управления на время проверки
должны быть закрыты.

Скрипт не трогает настройки Wi-Fi и в конце возвращает вспышку, качество,
разрешение, зеркало и переворот к исходным значениям. Код возврата 0,
если всё прошло, иначе 1.
"""

import argparse
import json
import re
import socket
import sys
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

RESULTS = []
STATUS_KEYS = ["connected", "cameraReady", "streaming", "flash", "quality",
               "frameSize", "hmirror", "vflip"]


def record(name, ok, detail=""):
    RESULTS.append((name, ok, detail))
    mark = "PASS" if ok else "FAIL"
    print(f"  [{mark}] {name}" + (f" - {detail}" if detail else ""), flush=True)
    return ok


class Device:
    def __init__(self, host, http_port, stream_port):
        self.host = host
        self.http_port = http_port
        self.stream_port = stream_port

    def request(self, method, path, data=None, timeout=15):
        """Возвращает (код, тело, мс). Код None при сетевой ошибке."""
        url = f"http://{self.host}:{self.http_port}{path}"
        body = None
        if method == "POST":
            body = urllib.parse.urlencode(data or {}).encode()
        req = urllib.request.Request(url, data=body, method=method)
        started = time.monotonic()
        try:
            with urllib.request.urlopen(req, timeout=timeout) as response:
                code, payload = response.status, response.read()
        except urllib.error.HTTPError as error:
            code, payload = error.code, error.read()
        except (urllib.error.URLError, socket.timeout, OSError) as error:
            return None, str(error).encode(), (time.monotonic() - started) * 1000
        return code, payload, (time.monotonic() - started) * 1000

    def json(self, method, path, data=None, timeout=15):
        code, payload, ms = self.request(method, path, data, timeout)
        try:
            return code, json.loads(payload.decode("utf-8", "replace")), ms
        except ValueError:
            return code, None, ms

    def status(self):
        code, obj, _ = self.json("GET", "/api/status")
        return obj if code == 200 else None


class StreamReader(threading.Thread):
    """Подключается к потоку, разбирает MJPEG и проверяет каждый кадр."""

    def __init__(self, host, port, timeout=60):
        super().__init__(daemon=True)
        self.host, self.port, self.timeout = host, port, timeout
        self.frames = []          # (время, размер)
        self.bad_frames = 0
        self.header = ""
        self.error = None
        self.closed_by_server = False
        self._stop = threading.Event()

    def stop(self):
        self._stop.set()

    def wait_frames(self, count, timeout):
        end = time.monotonic() + timeout
        while time.monotonic() < end and len(self.frames) < count:
            if self.closed_by_server or self.error:
                break
            time.sleep(0.05)
        return len(self.frames) >= count

    def run(self):
        sock = None
        try:
            sock = socket.create_connection((self.host, self.port), timeout=5)
            sock.settimeout(2)
            sock.sendall((f"GET /stream?t={int(time.time() * 1000)} HTTP/1.1\r\n"
                          f"Host: {self.host}:{self.port}\r\n\r\n").encode())
            buf, header_done = b"", False
            deadline = time.monotonic() + self.timeout
            while not self._stop.is_set() and time.monotonic() < deadline:
                try:
                    chunk = sock.recv(65536)
                except socket.timeout:
                    continue
                except OSError:
                    self.closed_by_server = True
                    break
                if not chunk:
                    self.closed_by_server = True
                    break
                buf += chunk
                if not header_done:
                    end = buf.find(b"\r\n\r\n")
                    if end < 0:
                        continue
                    self.header = buf[:end].decode("latin1")
                    buf, header_done = buf[end + 4:], True
                while True:
                    match = re.search(rb"Content-Length:\s*(\d+)\r\n\r\n", buf)
                    if not match:
                        break
                    size, start = int(match.group(1)), match.end()
                    if len(buf) < start + size:
                        break
                    jpeg, buf = buf[start:start + size], buf[start + size:]
                    if jpeg[:2] == b"\xff\xd8" and jpeg[-2:] == b"\xff\xd9":
                        self.frames.append((time.monotonic(), size))
                    else:
                        self.bad_frames += 1
        except OSError as error:
            self.error = str(error)
        finally:
            if sock:
                sock.close()


class SerialWatcher:
    """Читает Serial параллельно и ищет признаки сбоев."""

    BAD = re.compile(r"Guru Meditation|Backtrace:|abort\(\)|assert failed|FB-OVF|"
                     r"FB-SIZE|Brownout|rst:0x|ESP32-CAM STARTUP|"
                     r"Too many frame failures|initialization failed|Failed to initialize",
                     re.I)
    IGNORE = re.compile(r"gpio_install_isr_service|core dump|i2c\.master", re.I)

    def __init__(self, port):
        import serial  # pyserial
        self.lines = []
        self._stop = threading.Event()
        self.ser = serial.Serial()
        self.ser.port, self.ser.baudrate, self.ser.timeout = port, 115200, 0.5
        self.ser.dtr = False   # не перезагружать плату при открытии порта
        self.ser.rts = False
        self.ser.open()
        self.thread = threading.Thread(target=self._read, daemon=True)
        self.thread.start()

    def _read(self):
        while not self._stop.is_set():
            try:
                raw = self.ser.readline()
            except Exception:
                break
            if raw:
                self.lines.append(raw.decode("utf-8", "replace").rstrip())

    def settle(self):
        """Если открытие порта перезагрузило плату, ждём конца загрузки."""
        time.sleep(3)
        if any("STARTUP" in line or "rst:0x" in line for line in self.lines):
            print("  (плата перезагрузилась при открытии порта, жду конца загрузки)")
            end = time.monotonic() + 45
            while time.monotonic() < end:
                if any("Startup sequence completed" in line for line in self.lines):
                    break
                time.sleep(0.5)
            time.sleep(2)
        self.mark = len(self.lines)

    def close(self):
        self._stop.set()
        self.thread.join(timeout=2)
        self.ser.close()

    def analyze(self):
        lines = self.lines[self.mark:]
        bad = [l for l in lines if self.BAD.search(l) and not self.IGNORE.search(l)]
        errors = [l for l in lines if re.match(r"\s*E \(\d+\)", l)
                  and not self.IGNORE.search(l) and l not in bad]
        record("Serial: нет перезагрузок, паник и ошибок камеры", not bad,
               f"{len(lines)} строк проверено" + (f"; найдено: {bad[:5]}" if bad else ""))
        if errors:
            print(f"  [WARN] Serial: прочие строки с ошибками ({len(errors)}): {errors[:5]}")


def run_check(function, *args):
    try:
        return function(*args)
    except Exception as error:  # проверка сама упала - это тоже провал
        record(function.__name__, False, f"исключение: {error!r}")
        return None


# ------------------------------------------------------------------ проверки

def check_basics(dev):
    print("\nБазовые проверки")
    code, body, ms = dev.request("GET", "/")
    page = body.decode("utf-8", "replace")
    record("главная страница отдаётся из LittleFS",
           code == 200 and "<html" in page.lower() and "uploadfs" not in page,
           f"HTTP {code}, {len(body)} байт, {ms:.0f} мс")
    assets = re.findall(r'(?:src|href)="(/(?:js|css)/[^"]+)"', page)
    broken = []
    for path in assets:
        asset_code, asset_body, _ = dev.request("GET", path)
        if asset_code != 200 or not asset_body:
            broken.append(f"{path} ({asset_code})")
    record("все скрипты и стили страницы загружаются", code == 200 and not broken,
           f"файлов: {len(assets)}" + (f", не загрузились: {broken}" if broken else ""))
    code, obj, ms = dev.json("GET", "/api/status")
    ok = code == 200 and obj is not None and all(k in obj for k in STATUS_KEYS)
    record("/api/status отдаёт JSON со всеми полями", ok, f"{ms:.0f} мс")
    if not ok:
        return None
    print(f"    ssid={obj.get('ssid')}  ip={obj.get('ip')}  температура={obj.get('temperature')}")
    return obj


def check_flash(dev):
    print("\nВспышка (лимит 50)")
    cases = [("0", 200), ("25", 200), ("50", 200), ("51", 400), ("-1", 400),
             ("abc", 400), ("", 400)]
    for value, expected in cases:
        code, _, _ = dev.request("POST", "/api/flash", {"brightness": value})
        record(f"brightness={value!r} -> {expected}", code == expected, f"получен {code}")
    code, _, _ = dev.request("POST", "/api/flash")
    record("запрос без brightness -> 400", code == 400, f"получен {code}")
    dev.request("POST", "/api/flash", {"brightness": "25"})
    state = dev.status() or {}
    record("значение вспышки отражается в статусе", state.get("flash") == 25,
           f"flash={state.get('flash')}")
    dev.request("POST", "/api/flash", {"brightness": "0"})


def check_settings(dev, initial):
    print("\nНастройки камеры")
    before = dev.status()
    invalid = [("quality", "3"), ("quality", "64"), ("quality", "x"),
               ("frame_size", "99"), ("frame_size", "-1"),
               ("hmirror", "2"), ("vflip", "5"), ("ssid", "")]
    for key, value in invalid:
        code, _, _ = dev.request("POST", "/api/settings", {key: value})
        record(f"{key}={value!r} отклоняется (400)", code == 400, f"получен {code}")
    after = dev.status()
    keys = ["quality", "frameSize", "hmirror", "vflip"]
    same = all(before and after and before[k] == after[k] for k in keys)
    record("после отклонённых запросов настройки не изменились", same)

    new_quality = 20 if initial["quality"] != 20 else 21
    new_size = 6 if initial["frameSize"] != 6 else 10
    code, _, _ = dev.request("POST", "/api/settings", {
        "quality": new_quality, "frame_size": new_size,
        "hmirror": 0 if initial["hmirror"] else 1,
        "vflip": 0 if initial["vflip"] else 1})
    state = dev.status() or {}
    ok = (code == 200 and state.get("quality") == new_quality
          and state.get("frameSize") == new_size
          and state.get("hmirror") != initial["hmirror"]
          and state.get("vflip") != initial["vflip"])
    record("настройки применяются и видны в статусе", ok, f"HTTP {code}")
    restore_settings(dev, initial)


def restore_settings(dev, initial):
    dev.request("POST", "/api/settings", {
        "quality": initial["quality"], "frame_size": initial["frameSize"],
        "hmirror": int(initial["hmirror"]), "vflip": int(initial["vflip"])})


def check_stream(dev, frames_wanted):
    print(f"\nПоток ({frames_wanted} кадров)")
    code, obj, ms = dev.json("POST", "/api/start")
    record("/api/start запускает камеру", code == 200 and obj and obj.get("streaming"),
           f"HTTP {code}, {ms:.0f} мс")
    reader = StreamReader(dev.host, dev.stream_port)
    reader.start()
    got = reader.wait_frames(frames_wanted, 45)
    times = [t for t, _ in reader.frames]
    gaps = [b - a for a, b in zip(times, times[1:])]
    fps = (len(times) - 1) / (times[-1] - times[0]) if len(times) > 1 else 0
    record(f"получено {frames_wanted} кадров", got,
           f"{len(times)} шт, {fps:.1f} кадр/с, макс. пауза {max(gaps, default=0):.2f} с")
    record("все кадры - целые JPEG", reader.bad_frames == 0 and "multipart" in reader.header,
           f"битых: {reader.bad_frames}")
    record("нет длинных пауз в потоке (< 3 с)", max(gaps, default=0) < 3.0)

    latencies, codes = [], []
    for _ in range(6):
        code, _, ms = dev.request("GET", "/api/status")
        latencies.append(ms)
        codes.append(code)
        time.sleep(0.4)
    record("панель отвечает во время потока", all(c == 200 for c in codes) and max(latencies) < 2500,
           f"макс. {max(latencies):.0f} мс")

    # смена настроек на лету, как это делает интерфейс
    count = len(reader.frames)
    code, _, _ = dev.request("POST", "/api/settings", {"quality": 25})
    alive = reader.wait_frames(count + 5, 15)
    record("смена качества во время потока: поток продолжается", code == 200 and alive)
    count = len(reader.frames)
    code, _, _ = dev.request("POST", "/api/settings", {"frame_size": 6})
    alive = reader.wait_frames(count + 5, 20)
    record("смена разрешения во время потока: поток продолжается", code == 200 and alive)

    dev.request("POST", "/api/flash", {"brightness": "10"})
    state = dev.status() or {}
    record("вспышка работает во время потока", state.get("flash") == 10)
    dev.request("POST", "/api/flash", {"brightness": "0"})

    code, _, _ = dev.request("POST", "/api/stop")
    end = time.monotonic() + 4
    while time.monotonic() < end and not reader.closed_by_server:
        time.sleep(0.1)
    state = dev.status() or {}
    record("после /api/stop причина остановки manual", state.get("stopReason") == "manual",
           f"stopReason={state.get('stopReason')}")
    record("/api/stop закрывает поток и выключает камеру",
           code == 200 and reader.closed_by_server and state.get("streaming") is False)
    reader.stop()


def check_restart_cycles(dev, cycles=5):
    print(f"\nПовторные запуски камеры ({cycles} циклов)")
    failures = []
    for i in range(1, cycles + 1):
        code, obj, _ = dev.json("POST", "/api/start")
        reader = StreamReader(dev.host, dev.stream_port)
        reader.start()
        ok = code == 200 and reader.wait_frames(3, 12)
        reader.stop()
        dev.request("POST", "/api/stop")
        time.sleep(0.5)
        if not ok:
            failures.append(i)
    record("камера стабильно стартует и останавливается", not failures,
           f"сбои в циклах: {failures}" if failures else "все циклы успешны")


def check_bad_clients(dev):
    print("\nЗащита порта потока")
    dev.request("POST", "/api/stop")

    sock = socket.create_connection((dev.host, dev.stream_port), timeout=5)
    opened = time.monotonic()
    time.sleep(0.2)
    code, _, ms = dev.request("GET", "/api/status")
    record("панель отвечает, пока на порт потока висит молчащее соединение",
           code == 200 and ms < 3000, f"{ms:.0f} мс")
    sock.settimeout(5)
    try:
        sock.recv(1024)
        closed = True
    except (socket.timeout, OSError):
        closed = False
    elapsed = time.monotonic() - opened
    sock.close()
    record("сервер сам закрывает молчащее соединение (не дольше 3 с)",
           closed and elapsed < 3.5, f"{elapsed:.1f} с")

    for name, payload in [("слишком длинная строка запроса", b"A" * 3000 + b"\r\n\r\n"),
                          ("чужой путь /nope", b"GET /nope HTTP/1.1\r\nHost: x\r\n\r\n")]:
        sock = socket.create_connection((dev.host, dev.stream_port), timeout=5)
        sock.settimeout(4)
        started = time.monotonic()
        try:
            sock.sendall(payload)
            data = sock.recv(1024)
            closed = True
        except (socket.timeout, OSError):
            data, closed = b"", False
        sock.close()
        record(f"{name}: отказ без зависания", closed and time.monotonic() - started < 3.5)
    code, _, _ = dev.request("GET", "/api/status")
    record("устройство живо после всех плохих клиентов", code == 200)


def check_idle_stop(dev, idle_timeout):
    print(f"\nАвтоостановка камеры без зрителя (ждём около {idle_timeout} с)")
    dev.request("POST", "/api/stop")
    code, _, _ = dev.json("POST", "/api/start")
    started = time.monotonic()
    stopped_after = None
    while time.monotonic() - started < idle_timeout + 25:
        time.sleep(2)
        state = dev.status()
        if state is not None and state.get("streaming") is False:
            stopped_after = time.monotonic() - started
            break
    ok = (code == 200 and stopped_after is not None
          and idle_timeout - 8 <= stopped_after <= idle_timeout + 12)
    reason = (dev.status() or {}).get("stopReason")
    record("причина автоостановки idle", reason == "idle", f"stopReason={reason}")
    record("камера выключилась сама", ok,
           "не выключилась" if stopped_after is None else f"через {stopped_after:.0f} с")


def check_scan(dev):
    print("\nСканирование Wi-Fi")
    dev.request("POST", "/api/stop")
    code, obj, ms = dev.json("GET", "/api/scan", timeout=30)
    record("/api/scan возвращает список сетей", code == 200 and obj is not None,
           f"HTTP {code}, {ms:.0f} мс")


def check_no_reboot(dev, initial, elapsed):
    if "uptime" not in initial:
        return
    print("\nСтабильность")
    state = dev.status() or {}
    ok = state.get("uptime", -1) >= initial["uptime"] + elapsed - 10
    record("плата не перезагружалась во время проверки", ok,
           f"uptime={state.get('uptime')} с, причина последнего запуска: {state.get('resetReason')}")


# --------------------------------------------------------------------- запуск

def firmware_idle_timeout():
    """Берёт STREAM_IDLE_TIMEOUT_MS из исходника рядом со скриптом."""
    source = Path(__file__).resolve().parent.parent / "src" / "web_server.cpp"
    try:
        match = re.search(r"STREAM_IDLE_TIMEOUT_MS\s*=\s*(\d+)",
                          source.read_text(encoding="utf-8"))
        return int(match.group(1)) // 1000 if match else 60
    except OSError:
        return 60


def main():
    parser = argparse.ArgumentParser(description="Автопроверка ESP32-CAM по сети")
    parser.add_argument("host", help="IP-адрес платы")
    parser.add_argument("--http-port", type=int, default=80)
    parser.add_argument("--stream-port", type=int, default=81)
    parser.add_argument("--serial", help="порт Serial, например /dev/cu.usbserial-110")
    parser.add_argument("--quick", action="store_true", help="пропустить проверку автоостановки")
    parser.add_argument("--with-scan", action="store_true", help="проверить сканирование Wi-Fi")
    parser.add_argument("--idle-timeout", type=int, default=firmware_idle_timeout(),
                        help="ожидаемый таймаут простоя в прошивке, с (STREAM_IDLE_TIMEOUT_MS)")
    parser.add_argument("--frames", type=int, default=30)
    args = parser.parse_args()

    dev = Device(args.host, args.http_port, args.stream_port)
    watcher = None
    if args.serial:
        try:
            watcher = SerialWatcher(args.serial)
            watcher.settle()
        except Exception as error:
            print(f"Serial недоступен ({error}), продолжаю без него")
            watcher = None

    initial = check_basics(dev)
    if initial is None:
        print("\nПлата не отвечает как ожидается, остальные проверки пропущены.")
        sys.exit(1)
    dev.request("POST", "/api/stop")
    test_started = time.monotonic()

    try:
        run_check(check_flash, dev)
        run_check(check_settings, dev, initial)
        run_check(check_stream, dev, args.frames)
        run_check(check_restart_cycles, dev)
        run_check(check_bad_clients, dev)
        if args.with_scan:
            run_check(check_scan, dev)
        if not args.quick:
            run_check(check_idle_stop, dev, args.idle_timeout)
    finally:
        dev.request("POST", "/api/stop")
        dev.request("POST", "/api/flash", {"brightness": str(initial["flash"])})
        restore_settings(dev, initial)

    check_no_reboot(dev, initial, time.monotonic() - test_started)

    if watcher:
        print("\nSerial")
        watcher.analyze()
        watcher.close()

    failed = [name for name, ok, _ in RESULTS if not ok]
    print(f"\nИтого: {len(RESULTS) - len(failed)} из {len(RESULTS)} проверок пройдено")
    for name in failed:
        print(f"  ПРОВАЛ: {name}")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
