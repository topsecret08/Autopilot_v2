package com.automatika.autopilot.ui

import java.math.BigDecimal

/** Шаг `−`/`+` равен последнему разряду текущего значения: `10^-decimals`. */
object NumericStep {
    fun decimalsForText(text: String): Int {
        val value = text.trim()
        val dot = value.indexOf('.')
        if (dot < 0) return 0
        return minOf(6, value.length - dot - 1)
    }

    fun stepForText(text: String): String =
        BigDecimal.ONE.scaleByPowerOfTen(-decimalsForText(text)).toPlainString()

    fun adjustText(text: String, direction: Int): String {
        val decimals = decimalsForText(text)
        return try {
            val value = BigDecimal(text.trim())
            val step = BigDecimal.ONE
                .scaleByPowerOfTen(-decimals)
                .multiply(BigDecimal.valueOf(direction.toLong()))
            value.add(step).setScale(decimals).toPlainString()
        } catch (_: NumberFormatException) {
            text
        }
    }
}
