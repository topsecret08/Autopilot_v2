package com.automatika.autopilot.ui

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color

// Единая дизайн-система (design/tokens.json), Material 3 dark.
private val AutomatikaColors = darkColorScheme(
    primary = Color(0xFF2F8CFF),
    onPrimary = Color(0xFFFFFFFF),
    primaryContainer = Color(0xFF1D3550),
    onPrimaryContainer = Color(0xFFDCEEFF),
    secondary = Color(0xFFAAB5BC),
    onSecondary = Color(0xFF121820),
    secondaryContainer = Color(0xFF212D36),
    onSecondaryContainer = Color(0xFFF2F5F7),
    tertiary = Color(0xFFF5A524),
    onTertiary = Color(0xFF121820),
    tertiaryContainer = Color(0xFF3A2A12),
    onTertiaryContainer = Color(0xFFFFE2B8),
    error = Color(0xFFE05252),
    onError = Color(0xFFFFFFFF),
    errorContainer = Color(0xFF3A2023),
    onErrorContainer = Color(0xFFFFD6D6),
    background = Color(0xFF121820),
    onBackground = Color(0xFFF2F5F7),
    surface = Color(0xFF1A242B),
    onSurface = Color(0xFFF2F5F7),
    surfaceVariant = Color(0xFF212D36),
    onSurfaceVariant = Color(0xFFAAB5BC),
    outline = Color(0xFF35424A),
    outlineVariant = Color(0xFF4A5A66),
)

@Composable
fun AutomatikaTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = AutomatikaColors, content = content)
}
