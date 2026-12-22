#pragma once

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstddef>

namespace InputValidation
{
    inline bool parseInteger(const char *value, int &result)
    {
        if (value == nullptr || value[0] == '\0')
        {
            return false;
        }

        for (size_t i = 0; value[i] != '\0'; i++)
        {
            if (i == 0 && value[i] == '-')
            {
                if (value[1] == '\0')
                {
                    return false;
                }
                continue;
            }

            if (value[i] < '0' || value[i] > '9')
            {
                return false;
            }
        }

        errno = 0;
        char *end = nullptr;
        const long parsed = strtol(value, &end, 10);

        if (errno == ERANGE || end == value || *end != '\0' ||
            parsed < INT_MIN || parsed > INT_MAX)
        {
            return false;
        }

        result = static_cast<int>(parsed);
        return true;
    }
}
