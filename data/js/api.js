        function showMessage(id, message, type = "") {
            const element = document.getElementById(id);
            element.textContent = message;
            element.className = "message " + type;
        }


        async function apiRequest(path, options = {}) {
            const controller = new AbortController();

            const timeoutId = setTimeout(() => {
                controller.abort();
            }, 10000);

            try {
                let response;

                try {
                    response = await fetch(API + path, {
                        cache: "no-store",
                        ...options,
                        signal: controller.signal
                    });
                } catch (error) {
                    if (error.name === "AbortError") {
                        throw new Error("Истекло время ожидания ответа камеры");
                    }

                    throw new Error("Нет связи с камерой: " + error.message);
                }

                let data;

                try {
                    data = await response.json();
                } catch (error) {
                    if (error.name === "AbortError") {
                        throw new Error("Истекло время ожидания ответа камеры");
                    }

                    throw new Error(
                        "Сервер вернул некорректный ответ (HTTP " +
                        response.status + ")"
                    );
                }

                if (!response.ok) {
                    throw new Error(
                        data.error || "Ошибка HTTP " + response.status
                    );
                }

                if (data && data.success === false) {
                    throw new Error(data.error || "Операция не выполнена");
                }

                return data;
            } finally {
                clearTimeout(timeoutId);
            }
        }
