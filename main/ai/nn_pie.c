// Ускорение int8-нейросетей: полносвязные слои идут через esp-nn.
// На ESP32-S3 esp-nn берёт ассемблерные ядра с PIE (SIMD),
// на остальных чипах — переносимые. Без ESP-IDF (cppcheck, хост-тесты)
// остаётся скалярный цикл.
#include <math.h>
#include <stdint.h>
#include "esp_log.h"

#ifdef ESP_PLATFORM
#include "esp_nn.h"
#endif

// Формат чисел:
//   вход  — int8, 127 == in_scale;
//   веса и смещения — int8, 127 == 1.0;
//   скрытый слой — int8, 127 == 1.0, ReLU;
//   выход — int8, 127 == out_scale.
// Раскладка весов как в TFLite/esp-nn: строка — выходной нейрон,
// то есть w1[j * in_dim + i] и w2[k * hid_dim + j].
// esp-nn считает acc * mult / 2^31 (с округлением), поэтому
// для слоя с входом in_scale и выходом out_scale
// mult = round(2^31 * in_scale / (127 * out_scale)), shift = 0.
// Смещение в целых единицах аккумулятора: bias = round(127 * bias_int8 / in_scale).
#define NN_Q 127.0f
#define NN_MAX_DIM 64    // предел на размер слоя (массивы смещений на стеке)

#define NN_ACT_HID_MIN 0     // ReLU скрытого слоя, как в скалярной версии
#define NN_ACT_HID_MAX 127
#define NN_ACT_OUT_MIN (-128)
#define NN_ACT_OUT_MAX 127

static int32_t mult_for(float in_scale, float out_scale) {
    if (!(in_scale > 0.0f) || !(out_scale > 0.0f)) return 16909320;  // 2^31/127
    return (int32_t)(2147483648.0f * in_scale / (NN_Q * out_scale));
}

#ifndef ESP_PLATFORM
// То же округление, что в esp-nn: add 2^30 и сдвиг на 31.
static int32_t requant(int32_t acc, int32_t mult) {
    int64_t v = (int64_t)acc * mult + (1LL << 30);
    return (int32_t)(v >> 31);
}
#endif

void nn_forward_pie(const int8_t *input, const int8_t *w1, const int8_t *b1,
                    int8_t *hidden, const int8_t *w2, const int8_t *b2,
                    int8_t *output, int in_dim, int hid_dim, int out_dim,
                    float in_scale, float out_scale) {
    if (in_dim <= 0 || hid_dim <= 0 || out_dim <= 0) return;
    if (hid_dim > NN_MAX_DIM || out_dim > NN_MAX_DIM) return;
    if (!(in_scale > 0.0f)) in_scale = 1.0f;
    if (!(out_scale > 0.0f)) out_scale = 1.0f;

    // Смещения в целых единицах входа: bias = 127 * bias_int8 / in_scale.
    int32_t b1i[NN_MAX_DIM];
    int32_t b2i[NN_MAX_DIM];
    for (int j = 0; j < hid_dim; j++)
        b1i[j] = (int32_t)lroundf(NN_Q * (float)(b1 ? b1[j] : 0) / in_scale);
    for (int k = 0; k < out_dim; k++)
        b2i[k] = (int32_t)lroundf(NN_Q * (float)(b2 ? b2[k] : 0));

    int32_t mh = mult_for(in_scale, 1.0f);
    int32_t mo = mult_for(1.0f, out_scale);

#ifdef ESP_PLATFORM
    esp_nn_fully_connected_s8(input, 0, (uint16_t)in_dim, w1, 0, b1i, hidden,
                              (uint16_t)hid_dim, 0, 0, mh,
                              NN_ACT_HID_MIN, NN_ACT_HID_MAX);
    esp_nn_fully_connected_s8(hidden, 0, (uint16_t)hid_dim, w2, 0, b2i, output,
                              (uint16_t)out_dim, 0, 0, mo,
                              NN_ACT_OUT_MIN, NN_ACT_OUT_MAX);
#else
    for (int j = 0; j < hid_dim; j++) {
        int32_t s = b1i[j];
        for (int i = 0; i < in_dim; i++)
            s += (int32_t)input[i] * w1[j * in_dim + i];
        s = requant(s, mh);
        hidden[j] = (int8_t)(s < 0 ? 0 : (s > 127 ? 127 : s));
    }
    for (int k = 0; k < out_dim; k++) {
        int32_t s = b2i[k];
        for (int j = 0; j < hid_dim; j++)
            s += (int32_t)hidden[j] * w2[k * hid_dim + j];
        s = requant(s, mo);
        if (s > 127) s = 127;
        if (s < -128) s = -128;
        output[k] = (int8_t)s;
    }
#endif
}

void check_pie(void) {
#if defined(CONFIG_IDF_TARGET_ESP32S3) && defined(CONFIG_NN_OPTIMIZED)
    ESP_LOGI("NN", "esp-nn: SIMD int8 kernels (ESP32-S3 PIE)");
#else
    ESP_LOGI("NN", "esp-nn: portable int8 kernels");
#endif
}
