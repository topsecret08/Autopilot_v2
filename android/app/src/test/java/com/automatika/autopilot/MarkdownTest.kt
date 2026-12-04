package com.automatika.autopilot

import com.automatika.autopilot.data.Markdown
import com.automatika.autopilot.data.MdBlock
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class MarkdownTest {

    @Test
    fun parsesHeadingParagraphAndLists() {
        val blocks = Markdown.parse("# Заголовок\n\nПервый\nвторой\n\n- один\n- два\n\n1. раз\n2. два")
        assertEquals(MdBlock.Heading(1, "Заголовок"), blocks[0])
        assertEquals(MdBlock.Paragraph("Первый второй"), blocks[1])
        assertEquals(MdBlock.Bullets(listOf("один", "два"), ordered = false), blocks[2])
        assertEquals(MdBlock.Bullets(listOf("раз", "два"), ordered = true), blocks[3])
    }

    @Test
    fun parsesTableAndCodeAndQuote() {
        val blocks = Markdown.parse(
            "| Параметр | Значение |\n|---|---|\n| Давление | 0,8 бар |\n\n```\nGET /api/state\n```\n\n> Важно",
        )
        assertEquals(MdBlock.Table(listOf("Параметр", "Значение"), listOf(listOf("Давление", "0,8 бар"))), blocks[0])
        assertEquals(MdBlock.Code("GET /api/state"), blocks[1])
        assertEquals(MdBlock.Quote("Важно"), blocks[2])
    }

    @Test
    fun inlineFormattingBecomesSpans() {
        val spans = Markdown.spans("**Жирный** и `код`")
        assertEquals("Жирный", spans[0].text)
        assertTrue(spans[0].bold)
        assertEquals(" и ", spans[1].text)
        assertEquals("код", spans[2].text)
        assertTrue(spans[2].code)
    }

    @Test
    fun linksStayAsPlainText() {
        assertEquals("текст", Markdown.plain("[текст](http://example.com)"))
    }

    @Test
    fun searchTextHasNoMarkup() {
        val text = Markdown.searchText("# Давление\n\nПроверьте **датчик** и `клапан`.")
        assertTrue(text.contains("давление"))
        assertTrue(text.contains("датчик"))
        assertTrue(!text.contains("**"))
        assertTrue(!text.contains("#"))
    }
}
