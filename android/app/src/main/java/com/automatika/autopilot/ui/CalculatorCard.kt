package com.automatika.autopilot.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Slider
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import kotlin.math.roundToInt

/**
 * Экран калькулятора: ползунок для быстрой подстройки, поле для точного
 * значения и результат, который пересчитывается на лету. Без контроллера.
 */
@Composable
fun CalculatorCard(kind: CalcKind) {
    val values = remember(kind) {
        mutableStateListOf<Double>().apply { addAll(kind.sliders.map { it.default }) }
    }
    val texts = remember(kind) {
        mutableStateListOf<String>().apply {
            addAll(kind.sliders.map { formatNumber(it.default, decimals(it.step)) })
        }
    }

    fun setValue(index: Int, raw: Double, reformat: Boolean) {
        val slider = kind.sliders[index]
        val snapped = snap(raw, slider)
        values[index] = snapped
        if (reformat) texts[index] = formatNumber(snapped, decimals(slider.step))
    }

    fun reset() {
        kind.sliders.forEachIndexed { index, slider ->
            values[index] = slider.default
            texts[index] = formatNumber(slider.default, decimals(slider.step))
        }
    }

    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Text(kind.summary, style = MaterialTheme.typography.bodyMedium)
            Text(
                "Меняйте ползунок или введите точное значение — результат обновится сразу.",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            kind.sliders.forEachIndexed { index, slider ->
                Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                        Text(slider.label, style = MaterialTheme.typography.titleSmall)
                        Text(
                            "${formatNumber(values[index], decimals(slider.step))}${slider.unit}",
                            style = MaterialTheme.typography.titleSmall,
                            color = MaterialTheme.colorScheme.primary,
                        )
                    }
                    Slider(
                        value = values[index].toFloat(),
                        onValueChange = { raw -> setValue(index, raw.toDouble(), reformat = true) },
                        valueRange = slider.min.toFloat()..slider.max.toFloat(),
                        steps = (((slider.max - slider.min) / slider.step).roundToInt() - 1).coerceAtLeast(0),
                    )
                    OutlinedTextField(
                        value = texts[index],
                        onValueChange = { text ->
                            texts[index] = text
                            text.replace(',', '.').trim().toDoubleOrNull()?.let { setValue(index, it, reformat = false) }
                        },
                        label = { Text("${slider.label}, ${slider.unit.trim()}") },
                        singleLine = true,
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Decimal),
                        modifier = Modifier.fillMaxWidth(),
                    )
                }
            }
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                TextButton(onClick = { reset() }, modifier = Modifier.weight(1f)) {
                    Text("Сбросить")
                }
            }
            Card(
                modifier = Modifier.fillMaxWidth(),
                colors = CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.primaryContainer),
            ) {
                Column(Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                    kind.result(values.toList()).forEach { line ->
                        Text(
                            line,
                            style = MaterialTheme.typography.titleMedium,
                            fontWeight = FontWeight.SemiBold,
                        )
                    }
                }
            }
            Text(
                "Расчёт выполняется в приложении и не зависит от подключения.",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
    }
}

private fun snap(raw: Double, slider: CalcSlider): Double {
    val steps = ((raw - slider.min) / slider.step).roundToInt()
    return (slider.min + steps * slider.step).coerceIn(slider.min, slider.max)
}

private fun decimals(step: Double): Int = when {
    step >= 1.0 -> 0
    step >= 0.1 -> 1
    else -> 3
}
