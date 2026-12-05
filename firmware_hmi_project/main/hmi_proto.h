#pragma once

#include "can_hmi_proto.h"

/* CAN/TWAI link parameters (Waveshare ESP32-S3-Touch-LCD-7: onboard TJA1051).
 * GPIO19/20 are the ESP32-S3 native USB D-/D+ pins as well: while the TWAI
 * driver owns them, USB-Serial/JTAG (console and USB flashing) is unavailable
 * and the UART port must be used. Override both macros from the build if the
 * board routes CAN to other pins. */
#ifndef HMI_CAN_TX_GPIO
#define HMI_CAN_TX_GPIO           19
#endif
#ifndef HMI_CAN_RX_GPIO
#define HMI_CAN_RX_GPIO           20
#endif
#define HMI_CAN_BITRATE_KBPS      500

#define HMI_POLL_MS               200
#define HMI_REPLY_TIMEOUT_MS      150
#define HMI_LINK_MISS_LIMIT       3
