        function showCameraPlaceholder(message) {
            cameraImage.hidden = true;
            cameraImage.removeAttribute("src");
            cameraPlaceholder.hidden = false;
            cameraPlaceholder.textContent = message;
        }


        function updateStreamButtons() {
            document.getElementById("startButton").disabled =
                streamActive || streamBusy;

            document.getElementById("stopButton").disabled =
                !streamActive || streamBusy;
        }


        function attachStream(forceReconnect = false) {
            cameraPlaceholder.hidden = true;
            cameraImage.hidden = false;

            const currentSource = cameraImage.getAttribute("src") || "";

            if (forceReconnect || !currentSource.includes(":81/stream")) {
                cameraImage.src =
                    "http://" + location.hostname +
                    ":81/stream?t=" + Date.now();
            }
        }


        async function recoverStream() {
            if (!streamActive || streamBusy || streamRecoveryInProgress) {
                return;
            }

            streamRecoveryInProgress = true;
            streamBusy = true;
            updateStreamButtons();

            try {
                const data = await apiRequest(
                    "/api/start",
                    { method: "POST" }
                );

                if (!data.success || !streamActive) {
                    throw new Error(
                        data.error || "Не удалось восстановить видеопоток"
                    );
                }

                attachStream(true);

                showMessage(
                    "cameraMessage",
                    "Соединение восстановлено. Запускаем видеопоток...",
                    "success"
                );
            } catch (error) {
                if (streamActive) {
                    showMessage(
                        "cameraMessage",
                        "Связь с камерой потеряна. Повторная попытка...",
                        "warning"
                    );
                }
            } finally {
                streamRecoveryInProgress = false;
                streamBusy = false;
                updateStreamButtons();
            }
        }


        async function startStream() {
            if (streamActive || streamBusy) return;

            streamBusy = true;
            streamGeneration++;
            updateStreamButtons();

            try {
                const data = await apiRequest(
                    "/api/start",
                    { method: "POST" }
                );

                if (!data.success) {
                    throw new Error(data.error || "Не удалось запустить камеру");
                }

                streamActive = true;
                attachStream();

                showMessage(
                    "cameraMessage",
                    "Видеопоток запускается...",
                    "success"
                );
            } catch (error) {
                streamActive = false;
                showCameraPlaceholder("Не удалось запустить камеру");
                showMessage("cameraMessage", error.message, "error");
            } finally {
                streamBusy = false;
                updateStreamButtons();
            }
        }


        async function stopStream() {
            if (!streamActive || streamBusy) return;

            streamBusy = true;
            streamActive = false;
            updateStreamButtons();

            showCameraPlaceholder("Камера остановлена");

            try {
                await apiRequest("/api/stop", { method: "POST" });
                showMessage("cameraMessage", "Видеопоток остановлен");
            } catch (error) {
                showMessage("cameraMessage", error.message, "error");
                refreshStatus();
            } finally {
                streamBusy = false;
                updateStreamButtons();
            }
        }

                cameraImage.addEventListener("error", () => {
                        if (streamActive && !streamBusy) {
                            showMessage(
                                "cameraMessage",
                                "Нет изображения. Проверь подключение камеры.",
                                "error"
                            );
                        }
                    });

                    cameraImage.addEventListener("load", () => {
                        if (streamActive && !streamBusy) {
                            showMessage(
                                "cameraMessage",
                                "Видеопоток работает",
                                "success"
                            );
                        }
                    });


// Обработчики управления видеопотоком.
document.getElementById("startButton")
    .addEventListener("click", startStream);

document.getElementById("stopButton")
    .addEventListener("click", stopStream);
