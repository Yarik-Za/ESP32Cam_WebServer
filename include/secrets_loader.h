#pragma once

// Локальный secrets.h не хранится в git. Без него проект собирается
// с пустым шаблоном: Telegram просто отключён.
#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets_public.h"
#endif
