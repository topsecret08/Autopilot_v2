#include "profile_logic.h"

#include <ctype.h>
#include <string.h>

bool profile_name_valid(const char *name)
{
    if (!name || !name[0]) return false;
    size_t len = strlen(name);
    if (len >= 32) return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)name[i];
        if (!(isalnum(c) || c == ' ' || c == '_' || c == '-')) return false;
    }
    return true;
}

bool ip4_valid(const char *ip)
{
    if (!ip || !ip[0]) return false;
    int octets = 0;
    const char *p = ip;
    while (*p) {
        if (octets >= 4) return false;
        if (!isdigit((unsigned char)*p)) return false;
        int val = 0;
        int digits = 0;
        while (*p && isdigit((unsigned char)*p)) {
            if (digits >= 3) return false;
            val = val * 10 + (*p - '0');
            digits++;
            p++;
        }
        if (val > 255) return false;
        octets++;
        if (*p == '.') {
            if (digits == 0) return false;
            p++;
            if (*p == '\0') return false;
        } else if (*p == '\0') {
            break;
        } else {
            return false;
        }
    }
    return octets == 4;
}

bool mode_id_valid(int mode_id)
{
    return mode_id >= 0 && mode_id < 9;
}

int profile_slot_count(void)
{
    return 8;
}