        function updateFlashLabel() {
            document.getElementById("flashValue").textContent =
                document.getElementById("flashSlider").value;
        }


        async function setFlash(value) {
            const safeValue = Math.max(0, Math.min(50, Number(value) || 0));

            try {
                const body = new URLSearchParams();
                body.set("brightness", String(safeValue));

                await apiRequest("/api/flash", {
                    method: "POST",
                    headers: {
                        "Content-Type": "application/x-www-form-urlencoded"
                    },
                    body
                });

                showMessage(
                    "settingsMessage",
                    "Яркость вспышки изменена",
                    "success"
                );
            } catch (error) {
                showMessage("settingsMessage", error.message, "error");
                refreshStatus();
            }
        }


        async function toggleOrientation(type) {
            if (orientationInProgress) return;

            orientationInProgress = true;

            const nextValue = type === "hmirror"
                ? !horizontalMirror
                : !verticalFlip;

            const body = new URLSearchParams();
            body.set(type, nextValue ? "1" : "0");

            document.getElementById("mirrorButton").disabled = true;
            document.getElementById("flipButton").disabled = true;

            try {
                await apiRequest("/api/settings", {
                    method: "POST",
                    headers: {
                        "Content-Type": "application/x-www-form-urlencoded"
                    },
                    body
                });

                if (type === "hmirror") {
                    horizontalMirror = nextValue;
                } else {
                    verticalFlip = nextValue;
                }

                updateOrientationButtons();
                showMessage(
                    "settingsMessage",
                    "Ориентация изображения изменена",
                    "success"
                );
            } catch (error) {
                showMessage("settingsMessage", error.message, "error");
                refreshStatus();
            } finally {
                orientationInProgress = false;
                document.getElementById("mirrorButton").disabled = false;
                document.getElementById("flipButton").disabled = false;
            }
        }


        function updateOrientationButtons() {
            const mirrorButton = document.getElementById("mirrorButton");
            const flipButton = document.getElementById("flipButton");

            mirrorButton.classList.toggle("active", horizontalMirror);
            flipButton.classList.toggle("active", verticalFlip);

            mirrorButton.setAttribute(
                "aria-pressed",
                horizontalMirror ? "true" : "false"
            );

            flipButton.setAttribute(
                "aria-pressed",
                verticalFlip ? "true" : "false"
            );
        }


        async function saveCameraSettings() {
            if (settingsInProgress) {
                settingsPending = true;
                return;
            }

            settingsInProgress = true;

            try {
                const body = new URLSearchParams();
                body.set("quality", document.getElementById("quality").value);
                body.set(
                    "frame_size",
                    document.getElementById("resolution").value
                );

                await apiRequest("/api/settings", {
                    method: "POST",
                    headers: {
                        "Content-Type": "application/x-www-form-urlencoded"
                    },
                    body
                });

                showMessage("settingsMessage", "Настройки сохранены", "success");
            } catch (error) {
                showMessage("settingsMessage", error.message, "error");
                refreshStatus();
            } finally {
                settingsInProgress = false;

                if (settingsPending) {
                    settingsPending = false;
                    saveCameraSettings();
                }
            }
        }


// Обработчики настроек изображения.
const flashSlider = document.getElementById("flashSlider");

flashSlider.addEventListener("input", updateFlashLabel);

flashSlider.addEventListener("pointerdown", () => {
    flashChanging = true;
});

flashSlider.addEventListener("pointerup", () => {
    flashChanging = false;
});

flashSlider.addEventListener("pointercancel", () => {
    flashChanging = false;
});

flashSlider.addEventListener("change", () => {
    setFlash(flashSlider.value);
});

document.getElementById("mirrorButton")
    .addEventListener("click", () => toggleOrientation("hmirror"));

document.getElementById("flipButton")
    .addEventListener("click", () => toggleOrientation("vflip"));

document.getElementById("quality")
    .addEventListener("change", saveCameraSettings);

document.getElementById("resolution")
    .addEventListener("change", saveCameraSettings);
