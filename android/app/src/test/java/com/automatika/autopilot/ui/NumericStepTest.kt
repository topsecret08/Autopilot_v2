package com.automatika.autopilot.ui

import org.junit.Assert.assertEquals
import org.junit.Test

class NumericStepTest {
    @Test
    fun stepUsesLastDisplayedDigit() {
        assertEquals("1", NumericStep.stepForText("12"))
        assertEquals("0.1", NumericStep.stepForText("2.3"))
        assertEquals("0.01", NumericStep.stepForText("78.50"))
    }

    @Test
    fun adjustKeepsFormat() {
        assertEquals("13", NumericStep.adjustText("12", 1))
        assertEquals("2.4", NumericStep.adjustText("2.3", 1))
        assertEquals("78.49", NumericStep.adjustText("78.50", -1))
        assertEquals("0.00", NumericStep.adjustText("0.01", -1))
    }

    @Test
    fun invalidInputIsUnchanged() {
        assertEquals("n/a", NumericStep.adjustText("n/a", 1))
    }
}
