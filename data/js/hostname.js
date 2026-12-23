
let currentHostname = "";
let hostnameEditing = false;

function updateHostnameButton() {
    const input = document.getElementById("hostnameInput");
    const button = document.getElementById("hostnameButton");

    const changed = input.value.trim() !== currentHostname;

    button.textContent =
        hostnameEditing && changed ? "Сохранить" : "Изменить имя";
}

function setHostname(hostname) {
    currentHostname = hostname;

    const input = document.getElementById("hostnameInput");
    input.value = hostname;
    input.disabled = true;

    hostnameEditing = false;
    updateHostnameButton();

    document.getElementById("hostnameAddress").textContent =
        hostname + ".local";
}

function initializeHostname() {
    const input = document.getElementById("hostnameInput");
    const button = document.getElementById("hostnameButton");

    input.addEventListener("input", updateHostnameButton);

    button.addEventListener("click", async () => {
        if (!hostnameEditing) {
            hostnameEditing = true;
            input.disabled = false;
            input.focus();
            updateHostnameButton();
            showMessage("hostnameMessage", "Введите новое имя камеры");
            return;
        }

        const hostname = input.value.trim();

        if (hostname === currentHostname) {
            hostnameEditing = false;
            input.disabled = true;
            updateHostnameButton();
            showMessage("hostnameMessage", "");
            return;
        }

        if (!/^[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?$/.test(hostname)) {
            showMessage(
                "hostnameMessage",
                "Допустимы латинские буквы, цифры и дефис. От 1 до 63 символов.",
                "error"
            );
            return;
        }

        button.disabled = true;

        try {
            const body = new URLSearchParams({ hostname });

            const data = await apiRequest("/api/hostname", {
                method: "POST",
                headers: {
                    "Content-Type": "application/x-www-form-urlencoded"
                },
                body
            });

            setHostname(data.hostname);

            showMessage(
                "hostnameMessage",
                "Название камеры успешно изменено",
                "success"
            );
        } catch (error) {
            showMessage("hostnameMessage", error.message, "error");
        } finally {
            button.disabled = false;
            updateHostnameButton();
        }
    });
}
