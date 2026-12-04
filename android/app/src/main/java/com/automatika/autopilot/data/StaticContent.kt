package com.automatika.autopilot.data

import android.content.Context
import org.json.JSONArray
import org.json.JSONObject

/** Документ технической документации, вшитый в APK. */
data class DocMeta(val id: String, val title: String, val summary: String)

/**
 * Статические данные, вшитые в APK (assets/static, см. tools/gen_android_assets.py):
 * справка, каталог рецептов и техническая документация. Они не меняются от
 * устройства к устройству, поэтому не запрашиваются у контроллера. Динамика
 * (состояние, параметры, журналы) по-прежнему идёт по API.
 */
object StaticContent {
    @Volatile
    var appContext: Context? = null

    /** Категория приложения → файл каталога. Категории совпадают с пунктами меню. */
    private val recipeFiles = linkedMapOf(
        "beer" to "beer.json",
        "spirit" to "spirits.json",
        "mash" to "mash.json",
    )

    /** Разделы технической документации: id → файл. Порядок = порядок на экране. */
    private val docFiles = linkedMapOf(
        "specs" to "01_specs.md",
        "safety" to "02_safety.md",
        "api" to "03_api.md",
        "connect" to "04_connect.md",
        "maintenance" to "05_maintenance.md",
    )

    private fun read(path: String): String? {
        val ctx = appContext ?: return null
        return runCatching {
            ctx.assets.open("static/$path").bufferedReader(Charsets.UTF_8).use { it.readText() }
        }.getOrNull()
    }

    private fun list(dir: String, suffix: String): List<String> {
        val ctx = appContext ?: return emptyList()
        return runCatching {
            ctx.assets.list("static/$dir")?.toList().orEmpty()
        }.getOrDefault(emptyList()).filter { it.endsWith(suffix) }.sorted()
    }

    fun help(id: String): HelpArticle? {
        if (id.isBlank() || id.contains('/') || id.contains("..")) return null
        val text = read("help/$id.md") ?: return null
        return HelpArticle(id = id, title = headingOf(text, id), contentMd = text)
    }

    /** Все статьи справки из APK, по порядку номеров файлов. */
    fun allHelp(): List<HelpArticle> = list("help", ".md").mapNotNull { file ->
        help(file.removeSuffix(".md"))
    }

    /** Группа справки по номеру статьи: процессы, оборудование, сеть, ИИ и т. д. */
    fun helpCategory(id: String): String {
        val number = id.takeWhile { it.isDigit() }.toIntOrNull() ?: return "Прочее"
        return when (number) {
            in 1..18 -> "Процессы и режимы"
            in 19..43 -> "Оборудование и датчики"
            in 44..58 -> "Сеть и система"
            in 59..73 -> "ИИ и обучение"
            in 74..79 -> "Рецепты и расчёты"
            in 80..99 -> "Данные и интерфейс"
            else -> "Сервис и обновления"
        }
    }

    /** Техническая документация: заголовок и краткое описание из текста. */
    fun docs(): List<DocMeta> = docFiles.mapNotNull { (id, file) ->
        val text = read("docs/$file") ?: return@mapNotNull null
        DocMeta(id = id, title = headingOf(text, file), summary = summaryOf(text))
    }

    fun doc(id: String): HelpArticle? {
        val file = docFiles[id] ?: return null
        val text = read("docs/$file") ?: return null
        return HelpArticle(id = id, title = headingOf(text, file), contentMd = text)
    }

    fun recipes(category: String): List<RecipeSummary> {
        val file = recipeFiles[category] ?: return emptyList()
        val json = read("recipes/$file") ?: return emptyList()
        return parseRecipes(json, category)
    }

    /** Рецепт целиком из каталога: шаги строятся в приложении (RecipePlan), без контроллера. */
    fun recipe(id: String): RecipeDetail? {
        for ((category, file) in recipeFiles) {
            val json = read("recipes/$file") ?: continue
            val array = JSONArray(json)
            for (index in 0 until array.length()) {
                val item = array.optJSONObject(index) ?: continue
                if (item.optString("id") == id) return parseRecipe(item, category)
            }
        }
        return null
    }

    internal fun parseRecipes(json: String, category: String): List<RecipeSummary> {
        val array = JSONArray(json)
        return (0 until array.length()).mapNotNull { index ->
            val item = array.optJSONObject(index) ?: return@mapNotNull null
            RecipeSummary(
                id = item.optString("id", ""),
                name = item.optString("name", ""),
                category = category,
                description = item.optString("description", ""),
                abv = optionalNumber(item, "abv"),
                ibu = optionalNumber(item, "ibu"),
            ).takeIf { it.id.isNotBlank() }
        }
    }

    internal fun parseRecipe(item: JSONObject, category: String): RecipeDetail = RecipeDetail(
        id = item.optString("id", ""),
        name = item.optString("name", ""),
        category = category,
        description = item.optString("description", ""),
        ingredients = item.optString("ingredients", item.optString("ing", "")),
        stepsMd = "",
        og = optionalNumber(item, "og"),
        fg = optionalNumber(item, "fg"),
        abv = optionalNumber(item, "abv"),
        ibu = optionalNumber(item, "ibu"),
        srm = optionalNumber(item, "srm"),
        mashTemp = optionalNumber(item, "mash_temp"),
        mashMin = optionalNumber(item, "mash_min"),
    )

    private fun optionalNumber(item: JSONObject, key: String): Double? {
        if (!item.has(key)) return null
        val value = item.optDouble(key, Double.NaN)
        return value.takeIf { !it.isNaN() }
    }

    /** Заголовок статьи: первая строка «# …» или идентификатор, если заголовка нет. */
    internal fun headingOf(markdown: String, fallback: String): String {
        val first = markdown.lineSequence().map { it.trim() }.firstOrNull { it.isNotEmpty() }
        return first?.takeIf { it.startsWith("#") }?.trimStart('#', ' ')?.ifBlank { fallback } ?: fallback
    }

    /** Первый абзац после заголовка — краткое описание документа. */
    internal fun summaryOf(markdown: String): String {
        val paragraph = markdown.lineSequence()
            .map { it.trim() }
            .dropWhile { it.isEmpty() || it.startsWith("#") }
            .takeWhile { it.isNotEmpty() }
            .joinToString(" ")
        return Markdown.plain(paragraph).take(160)
    }
}
