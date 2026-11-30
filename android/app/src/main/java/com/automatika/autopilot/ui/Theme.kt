package com.automatika.autopilot.ui

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color

// Единая дизайн-система (design/tokens.json), Material 3 dark.
private fun tokenColor(argb: Long): Color = Color(argb.toInt())

private val AutomatikaColors = darkColorScheme(
    primary = tokenColor(ThemeTokens.PRIMARY),
    onPrimary = tokenColor(ThemeTokens.ON_PRIMARY),
    primaryContainer = tokenColor(ThemeTokens.PRIMARY_CONTAINER),
    onPrimaryContainer = tokenColor(ThemeTokens.ON_PRIMARY_CONTAINER),
    secondary = tokenColor(ThemeTokens.SECONDARY),
    onSecondary = tokenColor(ThemeTokens.ON_SECONDARY),
    secondaryContainer = tokenColor(ThemeTokens.SECONDARY_CONTAINER),
    onSecondaryContainer = tokenColor(ThemeTokens.ON_SECONDARY_CONTAINER),
    tertiary = tokenColor(ThemeTokens.TERTIARY),
    onTertiary = tokenColor(ThemeTokens.ON_TERTIARY),
    tertiaryContainer = tokenColor(ThemeTokens.TERTIARY_CONTAINER),
    onTertiaryContainer = tokenColor(ThemeTokens.ON_TERTIARY_CONTAINER),
    error = tokenColor(ThemeTokens.ERROR),
    onError = tokenColor(ThemeTokens.ON_ERROR),
    errorContainer = tokenColor(ThemeTokens.ERROR_CONTAINER),
    onErrorContainer = tokenColor(ThemeTokens.ON_ERROR_CONTAINER),
    background = tokenColor(ThemeTokens.BACKGROUND),
    onBackground = tokenColor(ThemeTokens.ON_BACKGROUND),
    surface = tokenColor(ThemeTokens.SURFACE),
    onSurface = tokenColor(ThemeTokens.ON_SURFACE),
    surfaceVariant = tokenColor(ThemeTokens.SURFACE_VARIANT),
    onSurfaceVariant = tokenColor(ThemeTokens.ON_SURFACE_VARIANT),
    outline = tokenColor(ThemeTokens.OUTLINE),
    outlineVariant = tokenColor(ThemeTokens.OUTLINE_VARIANT),
)

@Composable
fun AutomatikaTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = AutomatikaColors, content = content)
}
