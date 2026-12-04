package com.automatika.autopilot

import com.automatika.autopilot.data.StaticContent
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class StaticContentTest {
    private val beerJson = """
        [{"id":"beer.helles","name":"Хеллес","category":"beer","description":"Светлое"},
         {"id":"","name":"без id","category":"beer","description":""}]
    """.trimIndent()

    private val spiritsJson = """
        [{"id":"sp.whisky","name":"Виски","ing":"Ячмень 5 кг"}]
    """.trimIndent()

    @Test
    fun parsesBeerWithDescriptionAndSkipsEntriesWithoutId() {
        val list = StaticContent.parseRecipes(beerJson, "beer")
        assertEquals(1, list.size)
        assertEquals("beer.helles", list[0].id)
        assertEquals("Светлое", list[0].description)
        assertEquals("beer", list[0].category)
    }

    @Test
    fun categoryComesFromFileNotFromEntry() {
        val list = StaticContent.parseRecipes(spiritsJson, "spirit")
        assertEquals("spirit", list[0].category)
        assertEquals("", list[0].description)
    }

    @Test
    fun ingredientsFallBackToIngField() {
        val recipe = StaticContent.parseRecipe(JSONObject(spiritsJson.removePrefix("[").removeSuffix("]")), "spirit")
        assertEquals("Ячмень 5 кг", recipe.ingredients)
        assertEquals("", recipe.stepsMd)
    }

    @Test
    fun recipeKeepsNumericParameters() {
        val recipe = StaticContent.parseRecipe(
            JSONObject(
                """{"id":"beer.helles","name":"Хеллес","og":1.048,"fg":1.01,"abv":4.9,
                   "ibu":18,"srm":4,"mash_temp":66,"mash_min":60,"ingredients":"Pilsner 4 кг"}""",
            ),
            "beer",
        )
        assertEquals(1.048, recipe.og!!, 1e-6)
        assertEquals(1.01, recipe.fg!!, 1e-6)
        assertEquals(4.9, recipe.abv!!, 1e-6)
        assertEquals(66.0, recipe.mashTemp!!, 1e-6)
        assertEquals(60.0, recipe.mashMin!!, 1e-6)
    }

    @Test
    fun helpIsGroupedByArticleNumber() {
        assertEquals("Процессы и режимы", StaticContent.helpCategory("04_distill"))
        assertEquals("Оборудование и датчики", StaticContent.helpCategory("25_hx711"))
        assertEquals("Сервис и обновления", StaticContent.helpCategory("102_sensor_list"))
        assertEquals("Прочее", StaticContent.helpCategory("intro"))
    }

    @Test
    fun summarySkipsHeadingsAndTakesFirstParagraph() {
        assertEquals("Коротко о главном", StaticContent.summaryOf("# Заголовок\n\nКоротко о главном\n\nДальше"))
    }

    @Test
    fun headingIsFirstMarkdownHeadingOrFallback() {
        assertEquals("Основы", StaticContent.headingOf("# Основы\n\nТекст", "01_intro"))
        assertEquals("01_intro", StaticContent.headingOf("Текст без заголовка", "01_intro"))
        assertTrue(StaticContent.headingOf("", "x") == "x")
    }
}
