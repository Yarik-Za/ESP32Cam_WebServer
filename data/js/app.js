        async function refreshStatus() {
            if (statusRefreshInProgress) return;

            statusRefreshInProgress = true;

            const generation = streamGeneration;

            try {
                const data = await apiRequest("/api/status");
                if (data.hostname && !hostnameEditing) {
                    setHostname(data.hostname);
                }

                document.getElementById("statusDot").classList.toggle(
                    "online",
                    data.connected || data.configMode
                );

                document.getElementById("statusText").textContent =
                    data.connected ? "В сети" :
                        data.configMode ? "Режим настройки" :
                            "Нет соединения";

                document.getElementById("wifiState").textContent =
                    data.connected ? "Подключено" :
                        data.configMode ? "Точка доступа" :
                            "Отключено";

                document.getElementById("wifiSSID").textContent =
                    data.ssid || "—";

                document.getElementById("wifiIP").textContent =
                    data.ip || "—";

                const temperatureElement =
                    document.getElementById("chipTemperature");

                temperatureElement.textContent =
                    typeof data.temperature === "number" &&
                        Number.isFinite(data.temperature)
                        ? data.temperature.toFixed(1) + " °C"
                        : "Недоступна";

                if (!flashChanging) {
                    const flashValue = Math.max(
                        0,
                        Math.min(50, Number(data.flash) || 0)
                    );

                    document.getElementById("flashSlider").value = flashValue;
                    updateFlashLabel();
                }

                if (!settingsInProgress) {
                    document.getElementById("quality").value =
                        String(data.quality);

                    document.getElementById("resolution").value =
                        String(data.frameSize);
                }

                if (!orientationInProgress) {
                    horizontalMirror = Boolean(data.hmirror);
                    verticalFlip = Boolean(data.vflip);
                    updateOrientationButtons();
                }

                // Если пользователь запускал поток, но камера остановилась
                // из-за потери клиента или Wi-Fi, пробуем восстановить его.
                // Намеренную остановку (другое устройство, Telegram) не отменяем.
                if (streamActive && !data.streaming && !streamBusy &&
                    generation === streamGeneration) {
                    if (data.stopReason === "manual") {
                        streamActive = false;
                        showCameraPlaceholder("Камера остановлена");
                        showMessage(
                            "cameraMessage",
                            "Поток остановлен с другого устройства или из Telegram"
                        );
                        updateStreamButtons();
                    } else {
                        recoverStream();
                    }
                }

            } catch (error) {
                document.getElementById("statusDot").classList.remove("online");
                document.getElementById("statusText").textContent = "Нет связи";
            } finally {
                statusRefreshInProgress = false;
            }
        }


        async function initializePage() {
            initializeHostname();
                streamBusy = true;
                updateStreamButtons();

                try {
                    await apiRequest("/api/stop", {
                        method: "POST"
                    });

                    showCameraPlaceholder("Камера остановлена");
                    showMessage("cameraMessage", "Видеопоток остановлен");
                } catch (error) {
                    showCameraPlaceholder("Камера остановлена");
                    showMessage(
                        "cameraMessage",
                        "Не удалось подтвердить остановку потока: " + error.message,
                        "error"
                    );
                } finally {
                    streamActive = false;
                    streamBusy = false;
                    updateStreamButtons();
                }

                await refreshStatus();
                setInterval(refreshStatus, 3000);
            }
        // Сразу задаём правильное состояние кнопок до первого ответа API.
        updateStreamButtons();
        updateOrientationButtons();

        // refreshStatus();
        // setInterval(refreshStatus, 3000);
        initializePage();
