package com.automatika.autopilot

import com.automatika.autopilot.data.RecipeDetail
import com.automatika.autopilot.data.RecipePlan
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class RecipePlanTest {

    @Test
    fun scalesOnlyMassAndVolume() {
        assertEquals(
            "Сахар 10 кг, Вода 40 л, 70%",
            RecipePlan.scaleIngredients("Сахар 5 кг, Вода 20 л, 70%", 2.0),
        )
        assertEquals(
            "Солод 2.5 кг, хмель 15 г",
            RecipePlan.scaleIngredients("Солод 5 кг, хмель 30 г", 0.5),
        )
    }

    @Test
    fun unchangedAtFactorOne() {
        assertEquals("Сахар 5 кг", RecipePlan.scaleIngredients("Сахар 5 кг", 1.0))
    }

    @Test
    fun beerPlanUsesMashParameters() {
        val beer = RecipeDetail(
            id = "beer.test",
            name = "Тест",
            category = "beer",
            description = "",
            ingredients = "Pilsner 4 кг",
            stepsMd = "",
            og = 1.048,
            fg = 1.010,
            abv = 4.9,
            ibu = 18.0,
            mashTemp = 66.0,
            mashMin = 60.0,
        )
        val steps = RecipePlan.plan(beer)
        assertTrue(steps.any { it.contains("66") })
        assertTrue(steps.any { it.contains("18 IBU") })
        assertTrue(steps.any { it.contains("OG 1.048") })
    }

    @Test
    fun spiritPlanHasFractions() {
        val spirit = RecipeDetail("sp.test", "Тест", "spirit", "", "Ячмень 5 кг", "")
        val steps = RecipePlan.plan(spirit)
        assertTrue(steps.any { it.contains("голов", ignoreCase = true) })
        assertTrue(steps.any { it.contains("хвост", ignoreCase = true) })
    }

    @Test
    fun sugarMashAndGrainMashDiffer() {
        val sugar = RecipeDetail("mash.sugar", "Сахарная", "mash", "", "Сахар 5 кг, Вода 20 л", "")
        val grain = RecipeDetail("mash.grain", "Зерновая", "mash", "", "Ячмень 5 кг", "")
        assertTrue(RecipePlan.plan(sugar).any { it.contains("гидрозатвор", ignoreCase = true) })
        assertTrue(RecipePlan.plan(grain).any { it.contains("фермент", ignoreCase = true) })
    }

    @Test
    fun planScalesIngredients() {
        val beer = RecipeDetail("beer.test", "Тест", "beer", "", "Pilsner 4 кг", "")
        assertTrue(RecipePlan.plan(beer, 2.0).first().contains("8 кг"))
    }
}
