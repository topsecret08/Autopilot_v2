#pragma once

#include <stdbool.h>
#include <stdint.h>

bool profile_name_valid(const char *name);
bool ip4_valid(const char *ip);
bool mode_id_valid(int mode_id);
int  profile_slot_count(void);