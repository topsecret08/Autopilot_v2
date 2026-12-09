package com.automatika.autopilot.ui

import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.automatika.autopilot.data.BeerXml
import com.automatika.autopilot.data.BeerXmlStore
import com.automatika.autopilot.data.RecipeDetail
import com.automatika.autopilot.data.RecipeSummary
import com.automatika.autopilot.data.RecipePlan
import com.automatika.autopilot.data.StaticContent
import java.util.Locale

/**
 * Рецепты одной категории из каталога в APK. Всё открывается без контроллера:
 * ингредиенты, параметры, пересчёт количества и пошаговый план.
 */
@Composable
fun RecipesCard(category: String, title: String) {
    val recipes = remember(category) { StaticContent.recipes(category) }
    val context = LocalContext.current
    var imported by remember(category) { mutableStateOf(BeerXmlStore.recipes(context)) }
    var query by remember { mutableStateOf("") }
    var selectedId by remember { mutableStateOf<String?>(null) }
    var importError by remember { mutableStateOf<String?>(null) }
    val selected = remember(selectedId, imported) {
        selectedId?.let { id -> imported.firstOrNull { it.id == id } ?: StaticContent.recipe(id) }
    }
    val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) {
            try {
                val text = context.contentResolver.openInputStream(uri)?.use {
                    it.readBytes().toString(Charsets.UTF_8)
                }.orEmpty()
                val parsed = BeerXml.parseMany(text)
                if (parsed.isEmpty()) {
                    importError = "В файле не найдено рецептов BeerXML."
                } else {
                    BeerXmlStore.add(context, text)
                    imported = BeerXmlStore.recipes(context)
                    importError = null
                }
            } catch (e: Exception) {
                importError = "Не удалось прочитать файл: ${e.message}"
            }
        }
    }

    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Text(title, style = MaterialTheme.typography.titleMedium)
            val detail = selected
            if (detail == null) {
                OutlinedTextField(
                    value = query,
                    onValueChange = { query = it },
                    label = { Text("Поиск рецепта") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth(),
                )
                if (category == "beer") {
                    Row(
                        Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        OutlinedButton(onClick = {
                            picker.launch(arrayOf("text/xml", "application/xml", "*/*"))
                        }) { Text("Импорт BeerXML") }
                        Text(
                            if (imported.isEmpty()) "Файл .xml из Beersmith, Brewfather и др."
                            else "Загружено: ${imported.size}",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                    importError?.let {
                        Text(it, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error)
                    }
                }
                val importedSummaries = imported.map {
                    RecipeSummary(it.id, it.name, it.category, it.description, it.abv, it.ibu)
                }
                val all = importedSummaries + recipes
                val visible = all.filter {
                    query.isBlank() ||
                        it.name.contains(query.trim(), ignoreCase = true) ||
                        it.description.contains(query.trim(), ignoreCase = true)
                }
                Text(
                    if (visible.isEmpty()) "Ничего не найдено." else "Найдено: ${visible.size}",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                visible.forEach { recipe ->
                    Card(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable { selectedId = recipe.id },
                    ) {
                        Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                            Text(recipe.name, style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.SemiBold)
                            if (recipe.description.isNotBlank()) {
                                Text(
                                    recipe.description,
                                    style = MaterialTheme.typography.bodySmall,
                                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                                )
                            }
                            val metrics = buildList {
                                recipe.abv?.let { add("${trim(it)} %") }
                                recipe.ibu?.let { add("${trim(it)} IBU") }
                            }
                            if (metrics.isNotEmpty()) {
                                Text(
                                    metrics.joinToString(" · "),
                                    style = MaterialTheme.typography.labelMedium,
                                    color = MaterialTheme.colorScheme.primary,
                                )
                            }
                        }
                    }
                }
            } else {
                RecipeDetails(detail, onBack = { selectedId = null })
            }
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun RecipeDetails(recipe: RecipeDetail, onBack: () -> Unit) {
    var factor by remember(recipe.id) { mutableFloatStateOf(1f) }
    val ingredients = RecipePlan.scaleIngredients(recipe.ingredients, factor.toDouble())
    val extraSteps = if (recipe.id.startsWith("bx-")) {
        recipe.stepsMd.lines().map { it.trim() }.filter { it.isNotEmpty() }
    } else {
        emptyList()
    }
    val steps = RecipePlan.plan(recipe, factor.toDouble()) + extraSteps

    Text(recipe.name, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
    if (recipe.description.isNotBlank()) {
        Text(
            recipe.description,
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
    }

    val metrics = buildList {
        recipe.og?.let { add("OG ${gravity(it)}") }
        recipe.fg?.let { add("FG ${gravity(it)}") }
        recipe.abv?.let { add("${trim(it)} % ABV") }
        recipe.ibu?.let { add("${trim(it)} IBU") }
        recipe.srm?.let { add("${trim(it)} SRM") }
        recipe.mashTemp?.let { add("затирание ${trim(it)} °C") }
        recipe.mashMin?.let { add("${trim(it)} мин") }
    }
    if (metrics.isNotEmpty()) {
        Text(
            metrics.joinToString(" · "),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.primary,
        )
    }

    Text("Ингредиенты", style = MaterialTheme.typography.labelLarge)
    Text(ingredients, style = MaterialTheme.typography.bodyMedium)

    FlowRow(
        Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        Text("Пересчёт:", style = MaterialTheme.typography.bodyMedium)
        OutlinedButton(onClick = { factor = (factor - 0.5f).coerceAtLeast(0.5f) }) { Text("−") }
        Text(
            "×${String.format(Locale.US, "%.1f", factor)}",
            style = MaterialTheme.typography.titleSmall,
            fontWeight = FontWeight.SemiBold,
        )
        OutlinedButton(onClick = { factor = (factor + 0.5f).coerceAtMost(10f) }) { Text("+") }
        if (factor != 1f) {
            OutlinedButton(onClick = { factor = 1f }) { Text("Сброс") }
        }
    }
    Text(
        "Количество продуктов пересчитано, шаги плана — под этот объём.",
        style = MaterialTheme.typography.bodySmall,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
    )

    Text("План приготовления", style = MaterialTheme.typography.labelLarge)
    Card(
        modifier = Modifier.fillMaxWidth(),
        colors = CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.45f)),
    ) {
        Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            steps.forEachIndexed { index, step ->
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    Text(
                        "${index + 1}.",
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.primary,
                    )
                    Text(step, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
                }
            }
        }
    }
    OutlinedButton(onClick = onBack) { Text("← К списку") }
}

private fun trim(value: Double): String =
    if (value % 1.0 == 0.0) value.toInt().toString() else String.format(Locale.US, "%.1f", value)

private fun gravity(value: Double): String = String.format(Locale.US, "%.3f", value)
