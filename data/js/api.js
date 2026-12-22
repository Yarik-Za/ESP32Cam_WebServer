        function showMessage(id, message, type = "") {
            const element = document.getElementById(id);
            element.textContent = message;
            element.className = "message " + type;
        }


        async function apiRequest(path, options = {}) {
            const response = await fetch(API + path, {
                cache: "no-store",
                ...options
            });

            let data;

            try {
                data = await response.json();
            } catch (error) {
                throw new Error(
                    "Сервер вернул некорректный ответ (HTTP " +
                    response.status + ")"
                );
            }

            if (!response.ok) {
                throw new Error(data.error || "Ошибка HTTP " + response.status);
            }

            return data;
        }
