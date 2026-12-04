package com.automatika.autopilot.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.automatika.autopilot.data.HelpArticle
import com.automatika.autopilot.data.Markdown
import com.automatika.autopilot.data.StaticContent

/** Вкладки встроенного справочника. */
enum class RefTab(val title: String, val icon: String) {
    CALC("Калькуляторы", "🧮"),
    RECIPES("Рецепты", "🍽"),
    HELP("Справка", "📚"),
    DOCS("Документация", "🛠"),
}

private data class RecipeCategory(val id: String, val title: String, val icon: String)

private val RECIPE_CATEGORIES = listOf(
    RecipeCategory("beer", "Пиво", "🍺"),
    RecipeCategory("spirit", "Дистилляты", "🥃"),
    RecipeCategory("mash", "Брага", "🌾"),
)

/**
 * Справочник приложения: калькуляторы, рецепты, справка и техническая
 * документация. Всё лежит в APK, поэтому работает без контроллера и интернета.
 */
@Composable
fun ReferenceScreen(
    tab: RefTab,
    onTab: (RefTab) -> Unit,
    onCalc: (CalcKind) -> Unit,
    onRecipes: (String, String) -> Unit,
    onHelp: (String, String) -> Unit,
    onDoc: (String) -> Unit,
) {
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Card(Modifier.fillMaxWidth()) {
            Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                Text("Всё под рукой", style = MaterialTheme.typography.titleSmall)
                Text(
                    "Калькуляторы, рецепты, справка и техническая документация встроены в приложение. " +
                        "Они открываются без контроллера и без интернета.",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState()),
            horizontalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            RefTab.entries.forEach { item ->
                if (item == tab) {
                    Button(onClick = { onTab(item) }) { Text("${item.icon} ${item.title}") }
                } else {
                    OutlinedButton(onClick = { onTab(item) }) { Text("${item.icon} ${item.title}") }
                }
            }
        }
        when (tab) {
            RefTab.CALC -> CalculatorList(onCalc)
            RefTab.RECIPES -> RecipeCategoryList(onRecipes)
            RefTab.HELP -> HelpList(onHelp)
            RefTab.DOCS -> DocsList(onDoc)
        }
    }
}

@Composable
private fun CalculatorList(onCalc: (CalcKind) -> Unit) {
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text(
            "Калькуляторов: ${CalcKind.entries.size}. Брага, разбавление, выход, крепость и купаж.",
            style = MaterialTheme.typography.bodyMedium,
        )
        CalcKind.entries.forEach { kind ->
            Card(Modifier.fillMaxWidth()) {
                Row(
                    Modifier.padding(12.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                        Text(kind.title, style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.SemiBold)
                        Text(
                            kind.summary,
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                        Text(
                            "Полей: ${kind.sliders.size} · точный ввод",
                            style = MaterialTheme.typography.labelSmall,
                            color = MaterialTheme.colorScheme.primary,
                        )
                    }
                    OutlinedButton(onClick = { onCalc(kind) }) { Text("Открыть") }
                }
            }
        }
    }
}

@Composable
private fun RecipeCategoryList(onRecipes: (String, String) -> Unit) {
    val counts = remember {
        RECIPE_CATEGORIES.associate { category -> category.id to StaticContent.recipes(category.id).size }
    }
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text(
            "Рецепты открываются целиком: ингредиенты, параметры и пошаговый план. " +
                "Количество продуктов можно пересчитать на свой объём.",
            style = MaterialTheme.typography.bodyMedium,
        )
        RECIPE_CATEGORIES.forEach { category ->
            Card(Modifier.fillMaxWidth()) {
                Row(
                    Modifier.padding(14.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    Text(category.icon, style = MaterialTheme.typography.headlineSmall)
                    Column(Modifier.weight(1f)) {
                        Text(category.title, style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.SemiBold)
                        Text(
                            "${counts[category.id] ?: 0} рецептов · шаги внутри",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                    OutlinedButton(onClick = { onRecipes(category.id, "Рецепты: ${category.title}") }) {
                        Text("Открыть")
                    }
                }
            }
        }
    }
}

@Composable
private fun HelpList(onHelp: (String, String) -> Unit) {
    val articles = remember { StaticContent.allHelp() }
    var query by remember { mutableStateOf("") }
    val prepared = remember(articles) { articles.map { it to Markdown.searchText(it.contentMd) } }
    val filtered = if (query.isBlank()) {
        prepared.map { it.first }
    } else {
        val needle = query.trim().lowercase()
        prepared.filter { (article, text) -> article.title.lowercase().contains(needle) || text.contains(needle) }
            .map { it.first }
    }
    val shown = filtered.take(60)
    val groups = shown.groupBy { StaticContent.helpCategory(it.id) }

    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        OutlinedTextField(
            value = query,
            onValueChange = { query = it },
            label = { Text("Поиск по справке") },
            placeholder = { Text("например: давление, клапан, брожение") },
            singleLine = true,
            modifier = Modifier.fillMaxWidth(),
        )
        Text(
            if (query.isBlank()) "Всего статей: ${articles.size}. Выберите раздел или найдите по слову."
            else "Найдено: ${filtered.size}${if (filtered.size > shown.size) ", показаны первые ${shown.size}" else ""}",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        groups.forEach { (category, items) ->
            Text(category, style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.SemiBold)
            items.forEach { article -> HelpRow(article, onHelp) }
        }
        if (filtered.isEmpty()) {
            Text("Ничего не найдено. Попробуйте другое слово.", style = MaterialTheme.typography.bodyMedium)
        }
    }
}

@Composable
private fun HelpRow(article: HelpArticle, onHelp: (String, String) -> Unit) {
    Card(
        Modifier
            .fillMaxWidth()
            .clickable { onHelp(article.id, article.title) },
    ) {
        Row(
            Modifier.padding(horizontal = 12.dp, vertical = 10.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text("📄")
            Text(article.title, Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
            Text("›", color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }
}

@Composable
private fun DocsList(onDoc: (String) -> Unit) {
    val docs = remember { StaticContent.docs() }
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text(
            "Техническая документация контроллера: спецификация, безопасность, API, " +
                "подключение и обслуживание. Текст встроен, ссылки не нужны.",
            style = MaterialTheme.typography.bodyMedium,
        )
        docs.forEach { doc ->
            Card(
                Modifier
                    .fillMaxWidth()
                    .clickable { onDoc(doc.id) },
            ) {
                Row(
                    Modifier.padding(14.dp),
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text("🛠", style = MaterialTheme.typography.titleLarge)
                    Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                        Text(doc.title, style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.SemiBold)
                        if (doc.summary.isNotBlank()) {
                            Text(
                                doc.summary,
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant,
                            )
                        }
                    }
                    Text("›", color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
            }
        }
        if (docs.isEmpty()) {
            Text("Документация не найдена в приложении.", style = MaterialTheme.typography.bodyMedium)
        }
    }
}

/** Документ технической документации с оглавлением-заголовком. */
@Composable
fun DocCard(docId: String) {
    val doc = remember(docId) { StaticContent.doc(docId) }
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            if (doc == null) {
                Text("Документ не найден.", style = MaterialTheme.typography.bodyMedium)
            } else {
                Text(doc.title, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
                MarkdownText(doc.contentMd)
                Text(
                    "Документ встроен в APK и доступен без подключения к контроллеру.",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }
    }
}
