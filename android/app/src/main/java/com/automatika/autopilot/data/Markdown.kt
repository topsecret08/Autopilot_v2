package com.automatika.autopilot.data

import java.util.Locale

/** Блок встроенного Markdown: заголовок, абзац, список, таблица, код или цитата. */
sealed class MdBlock {
    data class Heading(val level: Int, val text: String) : MdBlock()
    data class Paragraph(val text: String) : MdBlock()
    data class Bullets(val items: List<String>, val ordered: Boolean) : MdBlock()
    data class Table(val header: List<String>, val rows: List<List<String>>) : MdBlock()
    data class Code(val text: String) : MdBlock()
    data class Quote(val text: String) : MdBlock()
    object Divider : MdBlock()
}

/** Кусок текста с оформлением: **жирный**, *курсив*, `код`. */
data class MdSpan(
    val text: String,
    val bold: Boolean = false,
    val italic: Boolean = false,
    val code: Boolean = false,
)

/**
 * Разбор Markdown без внешних библиотек. Понимает то, что встречается в справке
 * и документации: заголовки, абзацы, маркированные и нумерованные списки,
 * таблицы, блоки кода, цитаты и горизонтальные линии.
 */
object Markdown {
    private val heading = Regex("^(#{1,6})\\s+(.*)$")
    private val bullet = Regex("^\\s*[-*+]\\s+(.*)$")
    private val ordered = Regex("^\\s*\\d+[.)]\\s+(.*)$")
    private val divider = Regex("^\\s*([-*_])\\1{2,}\\s*$")
    private val separatorCell = Regex("^:?-{2,}:?$")

    fun parse(markdown: String): List<MdBlock> {
        val lines = markdown.replace("\r\n", "\n").split('\n')
        val out = mutableListOf<MdBlock>()
        var i = 0
        while (i < lines.size) {
            val line = lines[i].trimEnd()
            val trimmed = line.trim()
            if (trimmed.isEmpty()) {
                i++
                continue
            }
            if (trimmed.startsWith("```")) {
                val body = mutableListOf<String>()
                i++
                while (i < lines.size && !lines[i].trim().startsWith("```")) {
                    body += lines[i]
                    i++
                }
                if (i < lines.size) i++
                out += MdBlock.Code(body.joinToString("\n"))
                continue
            }
            val h = heading.matchEntire(trimmed)
            if (h != null) {
                out += MdBlock.Heading(h.groupValues[1].length, h.groupValues[2].trim())
                i++
                continue
            }
            if (divider.matches(trimmed)) {
                out += MdBlock.Divider
                i++
                continue
            }
            if (trimmed.startsWith(">")) {
                val quote = mutableListOf<String>()
                while (i < lines.size && lines[i].trim().startsWith(">")) {
                    quote += lines[i].trim().removePrefix(">").trim()
                    i++
                }
                out += MdBlock.Quote(quote.joinToString(" ").trim())
                continue
            }
            if (isTableStart(lines, i)) {
                val header = cells(lines[i])
                i += 2
                val rows = mutableListOf<List<String>>()
                while (i < lines.size && lines[i].isNotBlank() && lines[i].contains('|')) {
                    val row = cells(lines[i]).toMutableList()
                    while (row.size < header.size) row += ""
                    rows += row.take(header.size)
                    i++
                }
                out += MdBlock.Table(header, rows)
                continue
            }
            val bulletMatch = bullet.matchEntire(line)
            val orderedMatch = ordered.matchEntire(line)
            if (bulletMatch != null || orderedMatch != null) {
                val isOrdered = orderedMatch != null
                val items = mutableListOf<String>()
                while (i < lines.size) {
                    val candidate = lines[i].trimEnd()
                    val m = (if (isOrdered) ordered.matchEntire(candidate) else bullet.matchEntire(candidate))
                        ?: break
                    items += m.groupValues[1].trim()
                    i++
                }
                out += MdBlock.Bullets(items, isOrdered)
                continue
            }
            val paragraph = mutableListOf<String>()
            while (i < lines.size) {
                val current = lines[i].trim()
                if (current.isEmpty() || startsNewBlock(current)) break
                paragraph += current
                i++
            }
            if (paragraph.isNotEmpty()) out += MdBlock.Paragraph(paragraph.joinToString(" "))
        }
        return out
    }

    private fun startsNewBlock(line: String): Boolean =
        heading.matches(line) ||
            divider.matches(line) ||
            line.startsWith(">") ||
            line.startsWith("```") ||
            bullet.matches(line) ||
            ordered.matches(line)

    private fun isTableStart(lines: List<String>, index: Int): Boolean {
        if (index + 1 >= lines.size) return false
        if (!lines[index].contains('|')) return false
        val separator = cells(lines[index + 1])
        return separator.isNotEmpty() && separator.all { separatorCell.matches(it) }
    }

    private fun cells(line: String): List<String> =
        line.trim().trim('|').split('|').map { it.trim() }

    /** Разбивает строку на куски с оформлением. Ссылки `[текст](адрес)` остаются текстом. */
    fun spans(text: String): List<MdSpan> {
        val out = mutableListOf<MdSpan>()
        val buffer = StringBuilder()
        var bold = false
        var italic = false
        var code = false

        fun flush() {
            if (buffer.isNotEmpty()) {
                out += MdSpan(buffer.toString(), bold, italic, code)
                buffer.clear()
            }
        }

        var i = 0
        while (i < text.length) {
            val c = text[i]
            if (c == '`') {
                flush()
                code = !code
                i++
                continue
            }
            if (c == '*' && i + 1 < text.length && text[i + 1] == '*') {
                flush()
                bold = !bold
                i += 2
                continue
            }
            if (c == '*') {
                flush()
                italic = !italic
                i++
                continue
            }
            if (c == '[') {
                val close = text.indexOf(']', i)
                if (close > i && close + 1 < text.length && text[close + 1] == '(') {
                    val end = text.indexOf(')', close + 2)
                    if (end > close) {
                        buffer.append(text.substring(i + 1, close))
                        i = end + 1
                        continue
                    }
                }
            }
            buffer.append(c)
            i++
        }
        flush()
        return out
    }

    fun plain(text: String): String = spans(text).joinToString("") { it.text }

    /** Текст статьи без разметки, приведённый к нижнему регистру — для поиска. */
    fun searchText(markdown: String): String =
        plain(markdown)
            .replace(Regex("[#>`|_\\-]"), " ")
            .lowercase(Locale.ROOT)
}
