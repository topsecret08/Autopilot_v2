package com.automatika.autopilot.data

import android.content.Context
import org.json.JSONArray
import org.w3c.dom.Element
import org.w3c.dom.Node
import java.io.ByteArrayInputStream
import javax.xml.parsers.DocumentBuilderFactory
import java.util.Locale

/**
 * Импорт рецептов BeerXML (экспорт Beersmith, Brewfather, Brewer's Friend и т. п.).
 *
 * Разбор локальный, без интернета и контроллера: пользователь выбирает .xml в
 * файловом менеджере, приложение показывает рецепт рядом со встроенным каталогом.
 * Формат BeerXML специфицирован, но выгрузки разных программ отличаются
 * регистром и вложенностью, поэтому теги ищутся без учёта регистра.
 */
object BeerXml {

    /** Разобрать все рецепты файла. Пустой список, если это не BeerXML. */
    fun parseMany(xml: String): List<RecipeDetail> {
        if (xml.isBlank()) return emptyList()
        val doc = try {
            val factory = DocumentBuilderFactory.newInstance().apply {
                isNamespaceAware = false
                // Безопасность: никаких внешних сущностей и DTD из файла.
                try { setFeature("http://apache.org/xml/features/disallow-doctype-decl", true) } catch (_: Exception) {}
                try { setFeature("http://xml.org/sax/features/external-general-entities", false) } catch (_: Exception) {}
                try { setFeature("http://xml.org/sax/features/external-parameter-entities", false) } catch (_: Exception) {}
            }
            factory.newDocumentBuilder()
                .parse(ByteArrayInputStream(xml.toByteArray(Charsets.UTF_8)))
        } catch (_: Exception) {
            return emptyList()
        }

        val recipes = doc.getElementsByTagName("RECIPE")
        val result = ArrayList<RecipeDetail>()
        for (i in 0 until recipes.length) {
            val el = recipes.item(i) as? Element ?: continue
            val name = childText(el, "NAME").ifBlank { "Рецепт BeerXML ${i + 1}" }
            result.add(build(el, name, i))
        }
        if (result.isNotEmpty()) return result

        // Некоторые выгрузки дают один RECIPE без обёртки <RECIPES>.
        val root = doc.documentElement ?: return emptyList()
        if (root.nodeName.equals("RECIPE", ignoreCase = true)) {
            val name = childText(root, "NAME").ifBlank { "Рецепт BeerXML" }
            return listOf(build(root, name, 0))
        }
        return emptyList()
    }

    /** Один рецепт; при нескольких в файле возвращается первый. */
    fun parse(xml: String): RecipeDetail? = parseMany(xml).firstOrNull()

    private fun build(recipe: Element, name: String, index: Int): RecipeDetail {
        val style = childText(recipe, "STYLE>NAME")
        val notes = childText(recipe, "NOTES")
        val og = childNum(recipe, "OG")
        val fg = childNum(recipe, "FG")
        val abv = childNum(recipe, "EST_ABV") ?: if (og != null && fg != null && og >= fg) (og - fg) * 131.25 else null
        val ibu = childNum(recipe, "IBU")
        val srm = childNum(recipe, "COLOR") ?: childNum(recipe, "SRM")
        val mashTemp = firstNum(recipe, "MASH_STEPS", "STEP_TEMP")
        val mashMin = firstNum(recipe, "MASH_STEPS", "STEP_TIME")

        val description = buildList {
            if (style.isNotBlank()) add(style)
            add("Импорт BeerXML")
            if (notes.isNotBlank()) add(notes.trim().take(400))
        }.joinToString(" · ")

        val ingredients = buildIngredients(recipe)
        val steps = buildSteps(recipe)

        val id = "bx-" + Integer.toHexString((name + index).hashCode()) + "-" + name.length
        return RecipeDetail(
            id = id,
            name = name,
            category = "beer",
            description = description,
            ingredients = ingredients,
            stepsMd = steps,
            og = og,
            fg = fg,
            abv = abv,
            ibu = ibu,
            srm = srm,
            mashTemp = mashTemp,
            mashMin = mashMin,
        )
    }

    private fun buildIngredients(recipe: Element): String {
        val malts = descendants(recipe, "FERMENTABLE").mapNotNull { f ->
            val n = childText(f, "NAME")
            val amountKg = childNum(f, "AMOUNT")
            if (n.isBlank()) null else if (amountKg != null) "$n ${fmt(amountKg)} кг" else n
        }
        val hops = descendants(recipe, "HOP").mapNotNull { h ->
            val n = childText(h, "NAME")
            val amountKg = childNum(h, "AMOUNT")
            if (n.isBlank()) null else if (amountKg != null) "$n ${fmt(amountKg * 1000.0)} г" else n
        }
        val yeasts = descendants(recipe, "YEAST").mapNotNull { y ->
            childText(y, "NAME").ifBlank { childText(y, "LABORATORY") }.ifBlank { null }
        }
        return buildList {
            if (malts.isNotEmpty()) add("Солод: " + malts.joinToString(", "))
            if (hops.isNotEmpty()) add("Хмель: " + hops.joinToString(", "))
            if (yeasts.isNotEmpty()) add("Дрожжи: " + yeasts.joinToString(", "))
        }.joinToString("; ").ifBlank { "Ингредиенты не указаны в файле." }
    }

    private fun buildSteps(recipe: Element): String {
        val steps = descendants(recipe, "MASH_STEP").mapNotNull { step ->
            val stepName = childText(step, "NAME")
            val temp = childNum(step, "STEP_TEMP")
            val minutes = childNum(step, "STEP_TIME")
            when {
                temp != null && minutes != null -> "Затирание ${fmt(temp)} °C, ${fmt(minutes)} мин"
                temp != null -> "Затирание ${fmt(temp)} °C"
                stepName.isNotBlank() -> null // без температуры шаг не нужен
                else -> null
            }
        }
        val boil = childNum(recipe, "BOIL_TIME")
        return buildList {
            if (steps.isNotEmpty()) addAll(steps)
            if (boil != null && boil > 0) add("Кипячение ${fmt(boil)} мин")
            add("Охлаждение до 18–20 °C и внесение дрожжей")
        }.joinToString("\n")
    }

    // --- DOM helpers ---------------------------------------------------------

    private fun descendants(parent: Element, tag: String): List<Element> {
        val nodes = parent.getElementsByTagName(tag)
        val list = ArrayList<Element>(nodes.length)
        for (i in 0 until nodes.length) (nodes.item(i) as? Element)?.let { list.add(it) }
        if (list.isEmpty()) {
            // Регистр тегов в выгрузках не стандартизирован: ищем вручную.
            collect(parent, tag, list)
        }
        return list
    }

    private fun collect(parent: Element, tag: String, out: MutableList<Element>) {
        val children = parent.childNodes
        for (i in 0 until children.length) {
            val node = children.item(i)
            if (node is Element) {
                if (node.tagName.equals(tag, ignoreCase = true)) out.add(node)
                collect(node, tag, out)
            }
        }
    }

    /** Текст дочернего элемента по пути вида "MASH_STEPS>STEP_TEMP". */
    private fun childText(parent: Element, path: String): String {
        var current: Element = parent
        for (part in path.split(">")) {
            current = findChild(current, part) ?: return ""
        }
        return current.textContent?.trim().orEmpty()
    }

    private fun childNum(parent: Element, path: String): Double? =
        childText(parent, path).replace(',', '.').toDoubleOrNull()

    private fun firstNum(parent: Element, container: String, field: String): Double? {
        // Контейнер может быть вложен (MASH > MASH_STEPS), поэтому ищем рекурсивно.
        val boxes = descendants(parent, container)
        for (box in boxes) {
            val node = box.getElementsByTagName(field)
            if (node.length == 0) continue
            val value = node.item(0)?.textContent?.trim()?.replace(',', '.')?.toDoubleOrNull()
            if (value != null) return value
        }
        return null
    }

    private fun findChild(parent: Element, name: String): Element? {
        val children = parent.childNodes
        for (i in 0 until children.length) {
            val node = children.item(i)
            if (node is Element && node.tagName.equals(name, ignoreCase = true)) return node
        }
        return null
    }

    private fun fmt(value: Double): String =
        if (value % 1.0 == 0.0) value.toInt().toString()
        else String.format(Locale.US, "%.1f", value)
}

/**
 * Импортированные файлы хранятся в памяти приложения (filesDir), чтобы рецепт
 * не пропал после перезапуска. Хранится исходный XML: его можно переразобрать
 * после обновления приложения.
 */
object BeerXmlStore {
    private const val FILE = "beerxml_imports.json"
    private const val MAX_BYTES = 256 * 1024

    fun raw(context: Context): List<String> {
        val file = context.filesDir.resolve(FILE)
        if (!file.exists()) return emptyList()
        return try {
            val arr = JSONArray(file.readText())
            (0 until arr.length()).mapNotNull { arr.optString(it).takeIf { s -> s.isNotBlank() } }
        } catch (_: Exception) {
            emptyList()
        }
    }

    fun recipes(context: Context): List<RecipeDetail> =
        raw(context).flatMap { BeerXml.parseMany(it) }

    fun add(context: Context, xml: String) {
        val list = raw(context).toMutableList()
        if (list.contains(xml)) return
        list.add(xml)
        // Держим разумный размер: старые импорты вытесняются первыми.
        var total = list.sumOf { it.length }
        while (total > MAX_BYTES && list.size > 1) {
            total -= list.removeAt(0).length
        }
        val arr = JSONArray()
        list.forEach { arr.put(it) }
        try {
            context.filesDir.resolve(FILE).writeText(arr.toString())
        } catch (_: Exception) {
            // Нет места/прав — рецепт останется только на экране до выхода.
        }
    }
}
