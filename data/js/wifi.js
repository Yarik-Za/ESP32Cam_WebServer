        function signalLabel(rssi) {
            if (rssi >= -55) return "Отличный";
            if (rssi >= -67) return "Хороший";
            if (rssi >= -75) return "Средний";
            return "Слабый";
        }


        async function scanNetworks() {
            if (scanInProgress) return;

            scanInProgress = true;
            selectedNetwork = null;

            const button = document.getElementById("scanButton");
            const list = document.getElementById("networkList");

            button.disabled = true;
            button.textContent = "Поиск...";
            document.getElementById("connectButton").disabled = true;
            document.getElementById("passwordBox").classList.remove("visible");

            list.innerHTML =
                '<div class="placeholder">Идёт поиск Wi-Fi сетей...</div>';

            showMessage("wifiMessage", "");

            try {
                const data = await apiRequest("/api/scan");

                if (!data.success) {
                    throw new Error(data.error || "Ошибка поиска");
                }

                list.innerHTML = "";

                const networks = (data.networks || [])
                    .filter(network => network.ssid);

                if (networks.length === 0) {
                    list.innerHTML =
                        '<div class="placeholder">Сети не найдены</div>';
                    return;
                }

                networks.sort((a, b) => b.rssi - a.rssi);

                networks.forEach(network => {
                    const item = document.createElement("div");
                    item.className = "network";

                    const name = document.createElement("div");
                    name.className = "network-name";
                    name.textContent = network.ssid;

                    const meta = document.createElement("div");
                    meta.className = "network-meta";
                    meta.textContent =
                        (network.secure ? "🔒 " : "🔓 ") +
                        network.rssi + " dBm · " +
                        signalLabel(network.rssi);

                    item.appendChild(name);
                    item.appendChild(meta);

                    item.addEventListener(
                        "click",
                        () => selectNetwork(network, item)
                    );

                    list.appendChild(item);
                });

                showMessage(
                    "wifiMessage",
                    "Найдено сетей: " + networks.length,
                    "success"
                );
            } catch (error) {
                list.innerHTML =
                    '<div class="placeholder">Не удалось найти сети</div>';

                showMessage("wifiMessage", error.message, "error");
            } finally {
                scanInProgress = false;
                button.disabled = false;
                button.textContent = "Найти сети";
            }
        }


        function selectNetwork(network, element) {
            selectedNetwork = network;

            document.querySelectorAll(".network").forEach(item => {
                item.classList.remove("selected");
            });

            element.classList.add("selected");

            const passwordBox = document.getElementById("passwordBox");
            const passwordInput = document.getElementById("wifiPassword");

            if (network.secure) {
                passwordBox.classList.add("visible");
                passwordInput.focus();
            } else {
                passwordBox.classList.remove("visible");
                passwordInput.value = "";
            }

            document.getElementById("connectButton").disabled = false;

            showMessage(
                "wifiMessage",
                "Выбрана сеть: " + network.ssid
            );
        }


        async function connectWiFi() {
            if (!selectedNetwork) return;

            const button = document.getElementById("connectButton");
            const password = document.getElementById("wifiPassword").value;

            if (selectedNetwork.secure && !password) {
                showMessage("wifiMessage", "Введи пароль сети", "error");
                return;
            }

            button.disabled = true;
            button.textContent = "Подключение...";

            showMessage(
                "wifiMessage",
                "Сохраняем настройки и подключаемся..."
            );

            try {
                const body = new URLSearchParams();
                body.set("ssid", selectedNetwork.ssid);
                body.set("password", password);

                const data = await apiRequest("/api/settings", {
                    method: "POST",
                    headers: {
                        "Content-Type": "application/x-www-form-urlencoded"
                    },
                    body
                });

                if (!data.success) {
                    throw new Error(data.error || "Не удалось подключиться");
                }

                showMessage(
                    "wifiMessage",
                    "Подключение выполнено. Подключись к домашней Wi-Fi сети " +
                    "и открой камеру по новому IP из Serial Monitor или Telegram.",
                    "success"
                );
            } catch (error) {
                if (
                    error instanceof TypeError ||
                    error instanceof SyntaxError
                ) {
                    showMessage(
                        "wifiMessage",
                        "Связь с точкой настройки оборвалась. Возможно, камера " +
                        "уже переключилась на домашнюю Wi-Fi сеть. Подключись к " +
                        "домашней сети и проверь IP в Serial Monitor или Telegram. " +
                        "Если камера не появилась, повтори настройку.",
                        "warning"
                    );
                } else {
                    showMessage("wifiMessage", error.message, "error");
                }
            } finally {
                button.disabled = false;
                button.textContent = "Подключиться";
            }
        }


// Обработчики управления Wi-Fi.
document.getElementById("scanButton")
    .addEventListener("click", scanNetworks);

document.getElementById("connectButton")
    .addEventListener("click", connectWiFi);
