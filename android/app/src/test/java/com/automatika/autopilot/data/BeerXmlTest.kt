package com.automatika.autopilot.data

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test

class BeerXmlTest {

    private val sample = """
        <?xml version="1.0" encoding="UTF-8"?>
        <RECIPES>
          <RECIPE>
            <NAME>Тестовый IPA</NAME>
            <STYLE><NAME>American IPA</NAME></STYLE>
            <NOTES>Цитрусовый профиль</NOTES>
            <OG>1.060</OG>
            <FG>1.012</FG>
            <IBU>55</IBU>
            <COLOR>8</COLOR>
            <BOIL_TIME>60</BOIL_TIME>
            <FERMENTABLES>
              <FERMENTABLE><NAME>Pale Ale</NAME><AMOUNT>5.0</AMOUNT></FERMENTABLE>
              <FERMENTABLE><NAME>Munich</NAME><AMOUNT>0.5</AMOUNT></FERMENTABLE>
            </FERMENTABLES>
            <HOPS>
              <HOP><NAME>Citra</NAME><AMOUNT>0.05</AMOUNT></HOP>
            </HOPS>
            <YEASTS>
              <YEAST><NAME>US-05</NAME></YEAST>
            </YEASTS>
            <MASH>
              <MASH_STEPS>
                <MASH_STEP><NAME>Saccharification</NAME><STEP_TEMP>66</STEP_TEMP><STEP_TIME>60</STEP_TIME></MASH_STEP>
              </MASH_STEPS>
            </MASH>
          </RECIPE>
        </RECIPES>
    """.trimIndent()

    @Test
    fun parsesSingleRecipe() {
        val list = BeerXml.parseMany(sample)
        assertEquals(1, list.size)
        val r = list.first()
        assertEquals("Тестовый IPA", r.name)
        assertEquals("beer", r.category)
        assertEquals(1.060, r.og!!, 1e-6)
        assertEquals(1.012, r.fg!!, 1e-6)
        assertEquals(55.0, r.ibu!!, 1e-6)
        assertEquals(66.0, r.mashTemp!!, 1e-6)
        assertEquals(60.0, r.mashMin!!, 1e-6)
        // ABV считается из плотностей, если в файле нет EST_ABV.
        assertEquals((1.060 - 1.012) * 131.25, r.abv!!, 1e-6)
        assertTrue(r.ingredients.contains("Pale Ale"))
        assertTrue(r.ingredients.contains("Citra"))
        assertTrue(r.ingredients.contains("US-05"))
        assertTrue(r.stepsMd.contains("66 °C"))
    }

    @Test
    fun lowerCaseTagsAreAccepted() {
        val xml = """
            <recipe>
              <name>Лагер</name>
              <og>1.048</og>
              <fg>1.010</fg>
            </recipe>
        """.trimIndent()
        val r = BeerXml.parse(xml)
        assertNotNull(r)
        assertEquals("Лагер", r!!.name)
        assertEquals(1.048, r.og!!, 1e-6)
    }

    @Test
    fun invalidFileGivesEmptyList() {
        assertTrue(BeerXml.parseMany("не xml").isEmpty())
        assertTrue(BeerXml.parseMany("").isEmpty())
    }

    @Test
    fun idIsStableForSameRecipe() {
        val first = BeerXml.parse(sample)!!.id
        val second = BeerXml.parse(sample)!!.id
        assertEquals(first, second)
        assertTrue(first.startsWith("bx-"))
    }
}
