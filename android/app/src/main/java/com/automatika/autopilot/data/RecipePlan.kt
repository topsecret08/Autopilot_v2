package com.automatika.autopilot.data

import java.util.Locale

/**
 * Рецепт целиком в приложении: масштабирование ингредиентов и типовой план
 * приготовления по данным каталога. Шаги не запрашиваются у контроллера,
 * поэтому рецепт открывается и без связи.
 */
object RecipePlan {

    /** Число с единицей массы/объёма: «5 кг», «100 г», «20 л», «0,5 мл», «3 шт». */
    private val amount = Regex("(\\d+(?:[.,]\\d+)?)(\\s*)(кг|гр|г|л|мл|шт)")

    /** Умножает количества в строке ингредиентов. Проценты и прочие числа не трогает. */
    fun scaleIngredients(text: String, factor: Double): String {
        if (factor == 1.0 || text.isBlank()) return text
        return amount.replace(text) { match ->
            val value = match.groupValues[1].replace(',', '.').toDoubleOrNull()
            if (value == null) {
                match.value
            } else {
                format(value * factor) + " " + match.groupValues[3]
            }
        }
    }

    /** Пошаговый план: пиво, дистиллят или брага — по категории каталога. */
    fun plan(recipe: RecipeDetail, factor: Double = 1.0): List<String> {
        val ingredients = scaleIngredients(recipe.ingredients, factor)
        return when (recipe.category) {
            "beer" -> beer(recipe, ingredients)
            "spirit" -> spirit(ingredients)
            "mash" -> mash(recipe, ingredients)
            else -> listOf(
                "Подготовьте ингредиенты: $ingredients.",
                "Соберите установку, проверьте герметичность и датчики.",
                "Запустите подходящий режим и следите за температурой и отбором.",
            )
        }
    }

    private fun beer(recipe: RecipeDetail, ingredients: String): List<String> = buildList {
        add("Подготовьте солод и воду: $ingredients.")
        val temp = recipe.mashTemp
        val minutes = recipe.mashMin
        if (temp != null && minutes != null) {
            add("Затирание: ${number(temp)} °C, ${number(minutes)} мин, затем йодная проба.")
        } else {
            add("Затирание по выбранному профилю, затем йодная проба.")
        }
        add("Промывка дробины водой 75–78 °C до нужной плотности сусла.")
        val ibu = recipe.ibu
        add("Кипячение 60 мин, хмель вносите по горечи${if (ibu != null) " (${number(ibu)} IBU)" else ""}.")
        add("Охладите сусло до 18–20 °C и внесите дрожжи.")
        if (recipe.og != null && recipe.fg != null) {
            val abv = recipe.abv
            add(
                "Плотность: OG ${gravity(recipe.og)} → FG ${gravity(recipe.fg)}" +
                    if (abv != null) ", примерно ${number(abv)} % ABV." else ".",
            )
        }
        add("Основное брожение 7–14 дней при 18–20 °C, затем карбонизация и выдержка.")
    }

    private fun spirit(ingredients: String): List<String> = listOf(
        "Подготовьте брагу: $ingredients.",
        "Первый перегон — до 0–5 % в струе, без разделения на фракции.",
        "Второй перегон: головы 5–10 % от абсолютного спирта, отбирайте медленно.",
        "Тело: до 92–95 °C в кубе или 40 % в струе — по выбранному режиму.",
        "Хвосты соберите отдельно и добавьте в следующий перегон.",
        "Разбавьте тело водой до питьевой крепости, дайте отдохнуть 2–3 дня.",
    )

    private fun mash(recipe: RecipeDetail, ingredients: String): List<String> {
        val sugar = listOf("сахар", "меласс", "мёд", "мед", "глюкоз")
            .any { recipe.ingredients.contains(it, ignoreCase = true) }
        return if (sugar) {
            listOf(
                "Растворите сахар в воде 30–35 °C: $ingredients.",
                "Внесите дрожжи при 25–30 °C и поставьте гидрозатвор.",
                "Брожение 5–10 дней при 22–28 °C до стабильной плотности.",
                "Осветлите брагу и перегоните; первые 50 мл не используйте.",
            )
        } else {
            listOf(
                "Подготовьте сырьё: $ingredients.",
                "Затирание с ферментами 60–65 °C, 60–90 мин, йодная проба.",
                "Охладите до 30 °C и внесите дрожжи.",
                "Брожение 5–10 дней при 22–28 °C под гидрозатвором.",
                "Перегоните брагу, головы отберите отдельно.",
            )
        }
    }

    private fun number(value: Double): String =
        if (value % 1.0 == 0.0) value.toInt().toString() else String.format(Locale.US, "%.1f", value)

    private fun gravity(value: Double): String = String.format(Locale.US, "%.3f", value)

    private fun format(value: Double): String {
        val rounded = Math.round(value * 10.0) / 10.0
        return if (rounded % 1.0 == 0.0) {
            rounded.toInt().toString()
        } else {
            String.format(Locale.US, "%.1f", rounded)
        }
    }
}
