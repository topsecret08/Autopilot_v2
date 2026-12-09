// Ускорение int8-нейросетей: полносвязные слои идут через esp-nn.
// На ESP32-S3 esp-nn берёт ассемблерные ядра с PIE (SIMD),
// на остальных чипах — переносимые. Без ESP-IDF (cppcheck, хост-тесты)
// остаётся скалярный цикл.
#include <stdint.h>
#include "esp_log.h"

#ifdef ESP_PLATFORM
#include "esp_nn.h"
#endif

// Формат входа и весов: int8 в шкале 1/127, то есть 127 == 1.0.
// Раскладка весов как в TFLite/esp-nn: строка — выходной нейрон,
// то есть w1[j * in_dim + i] и w2[k * hid_dim + j].
// Выход слоя = acc / 127, где acc = bias + сумма(input * weight).
// esp-nn считает acc * mult / 2^31 (с округлением), поэтому
// mult = round(2^31 / 127) = 16909320, shift = 0.
#define NN_MULT_1_127 16909320
#define NN_ACT_HID_MIN 0     // ReLU скрытого слоя, как в скалярной версии
#define NN_ACT_HID_MAX 127
#define NN_ACT_OUT_MIN (-128)
#define NN_ACT_OUT_MAX 127

void nn_forward_pie(const int8_t *input, const int8_t *w1, const int32_t *b1,
                    int8_t *hidden, const int8_t *w2, const int32_t *b2,
                    int8_t *output, int in_dim, int hid_dim, int out_dim) {
#ifdef ESP_PLATFORM
    if (in_dim <= 0 || hid_dim <= 0 || out_dim <= 0) return;

    esp_nn_fully_connected_s8(input, 0, (uint16_t)in_dim, w1, 0, b1, hidden,
                              (uint16_t)hid_dim, 0, 0, NN_MULT_1_127,
                              NN_ACT_HID_MIN, NN_ACT_HID_MAX);
    esp_nn_fully_connected_s8(hidden, 0, (uint16_t)hid_dim, w2, 0, b2, output,
                              (uint16_t)out_dim, 0, 0, NN_MULT_1_127,
                              NN_ACT_OUT_MIN, NN_ACT_OUT_MAX);
#else
    for (int j = 0; j < hid_dim; j++) {
        int32_t s = b1 ? b1[j] : 0;
        for (int i = 0; i < in_dim; i++)
            s += (int32_t)input[i] * w1[j * in_dim + i];
        s = (s >= 0) ? (s + 63) / 127 : -((-s + 63) / 127);
        hidden[j] = (s > 0) ? (s > 127 ? 127 : (int8_t)s) : 0;
    }
    for (int k = 0; k < out_dim; k++) {
        int32_t s = b2 ? b2[k] : 0;
        for (int j = 0; j < hid_dim; j++)
            s += (int32_t)hidden[j] * w2[k * hid_dim + j];
        s = (s >= 0) ? (s + 63) / 127 : -((-s + 63) / 127);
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
