#include "ui_nav.h"

#include <string.h>

#define NAV_STACK_MAX 24

static ui_target_t s_cur;
static bool s_cur_valid;

static ui_target_t s_back[NAV_STACK_MAX];
static int s_back_n;
static ui_target_t s_fwd[NAV_STACK_MAX];
static int s_fwd_n;

static void (*s_show)(ui_target_t target);

static void stack_push(ui_target_t *st, int *n, ui_target_t t)
{
    if (*n >= NAV_STACK_MAX) {
        /* Самая старая запись выпадает — истории на 24 экрана достаточно. */
        memmove(st, st + 1, sizeof(ui_target_t) * (NAV_STACK_MAX - 1));
        (*n)--;
    }
    st[(*n)++] = t;
}

static bool stack_pop(ui_target_t *st, int *n, ui_target_t *out)
{
    if (*n <= 0) return false;
    *out = st[--(*n)];
    return true;
}

static bool same_target(ui_target_t a, ui_target_t b)
{
    return a.kind == b.kind && a.id == b.id;
}

void ui_nav_bind(void (*show)(ui_target_t target))
{
    s_show = show;
}

void ui_nav_reset(ui_target_t initial)
{
    s_back_n = 0;
    s_fwd_n = 0;
    s_cur = initial;
    s_cur_valid = true;
    if (s_show) s_show(initial);
}

void ui_nav_show(ui_target_t target)
{
    if (!s_show) return;
    if (s_cur_valid && !same_target(s_cur, target)) {
        stack_push(s_back, &s_back_n, s_cur);
    }
    s_fwd_n = 0;
    s_cur = target;
    s_cur_valid = true;
    s_show(target);
}

bool ui_nav_back(void)
{
    ui_target_t target;
    if (!stack_pop(s_back, &s_back_n, &target)) return false;
    if (s_cur_valid) stack_push(s_fwd, &s_fwd_n, s_cur);
    s_cur = target;
    s_cur_valid = true;
    if (s_show) s_show(target);
    return true;
}

bool ui_nav_forward(void)
{
    ui_target_t target;
    if (!stack_pop(s_fwd, &s_fwd_n, &target)) return false;
    if (s_cur_valid) stack_push(s_back, &s_back_n, s_cur);
    s_cur = target;
    s_cur_valid = true;
    if (s_show) s_show(target);
    return true;
}

bool ui_nav_can_back(void)
{
    return s_back_n > 0;
}

bool ui_nav_can_forward(void)
{
    return s_fwd_n > 0;
}

ui_target_t ui_nav_current(void)
{
    return s_cur;
}
