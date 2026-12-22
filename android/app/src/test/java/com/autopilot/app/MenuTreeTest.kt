package com.autopilot.app

import com.autopilot.app.data.ProcessMode
import com.autopilot.app.ui.DiagKind
import com.autopilot.app.ui.HmiMenu
import com.autopilot.app.ui.MaintKind
import com.autopilot.app.ui.MenuActions
import com.autopilot.app.ui.MenuItem
import com.autopilot.app.ui.MenuOutcome
import com.autopilot.app.ui.MenuType
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import java.io.File

class MenuTreeTest {

    private lateinit var root: List<MenuItem>

    @Before
    fun load() {
        HmiMenu.clearCache()
        val candidates = listOf(
            File("src/main/assets/hmi_menu_tree.json"),
            File("android/app/src/main/assets/hmi_menu_tree.json"),
            File("../android/app/src/main/assets/hmi_menu_tree.json"),
        )
        val file = candidates.firstOrNull { it.exists() }
            ?: error("hmi_menu_tree.json not found; tried: ${candidates.map { it.absolutePath }}")
        root = HmiMenu.loadFromJson(file.readText(Charsets.UTF_8))
    }

    private fun allItems(items: List<MenuItem> = root): List<MenuItem> =
        items.flatMap { listOf(it) + allItems(it.children) }

    private fun byId(id: String): MenuItem? = allItems().firstOrNull { it.id == id }

    private val modeIds = listOf(
        "mode_distillation", "mode_rectification", "mode_beer", "mode_pvk",
        "mode_nbk", "mode_vacuum", "mode_double", "mode_fermentation",
    )

    @Test
    fun rootHasHmiSections() {
        val ids = root.map { it.id }
        assertTrue(ids.contains("modes"))
        assertTrue(ids.contains("preparation"))
        assertTrue(ids.contains("diagnostics"))
        assertTrue(ids.contains("help"))
        assertTrue(ids.contains("calculators"))
        assertFalse(ids.contains("system"))
    }

    @Test
    fun hasAllEightModes() {
        val modes = byId("modes")?.children ?: emptyList()
        // Восемь режимов идут первыми, далее общие экраны раздела.
        assertEquals(modeIds, modes.map { it.id }.filter { it.startsWith("mode_") })
        assertEquals(listOf("settings", "alarms", "journal", "report"), modes.drop(modeIds.size).map { it.id })
    }

    @Test
    fun modeItemsResolveToProcessModes() {
        val expected = mapOf(
            "mode_distillation" to ProcessMode.DISTILL,
            "mode_rectification" to ProcessMode.RECTIFY,
            "mode_beer" to ProcessMode.BEER,
            "mode_pvk" to ProcessMode.PVK,
            "mode_nbk" to ProcessMode.NBK,
            "mode_vacuum" to ProcessMode.VACUUM,
            "mode_double" to ProcessMode.DOUBLE,
            "mode_fermentation" to ProcessMode.FERMENT,
        )
        expected.forEach { (id, mode) ->
            val item = byId(id)
            assertNotNull("Missing $id", item)
            assertEquals("$id должен быть подменю", MenuType.SUBMENU, item!!.type)
            assertEquals(listOf(id.replace("mode_", "dash_"), id.replace("mode_", "charts_")), item.children.map { it.id })
            // Дашборд режима — лист с действием запуска.
            val dash = byId(id.replace("mode_", "dash_"))
            assertNotNull("Missing dashboard for $id", dash)
            assertEquals(MenuOutcome.Start(mode), MenuActions.resolve(dash!!))
            // Графики режима открывают экран графиков.
            val charts = byId(id.replace("mode_", "charts_"))
            assertNotNull("Missing charts for $id", charts)
            assertEquals(MenuOutcome.Graph, MenuActions.resolve(charts!!))
        }
    }

    @Test
    fun helpSettingsAndBranchesPresent() {
        // help
        assertNotNull(byId("help"))
        assertTrue((byId("help")?.children?.size ?: 0) >= 1)
        // единая настройка режима вместо settings_<режим>
        val settings = byId("settings")
        assertNotNull(settings)
        assertEquals(MenuType.SUBMENU, settings!!.type)
        assertEquals(
            listOf("params", "equipment", "limits", "recipe_load", "recipe_save", "recipe_io"),
            settings.children.map { it.id },
        )
        // equipment общий для настройки и диагностики
        assertNotNull(byId("equipment"))
        // preparation/diagnostics and useful calculator branch
        assertTrue((byId("preparation")?.children?.size ?: 0) >= 1)
        assertTrue((byId("diagnostics")?.children?.size ?: 0) >= 1)
        assertNotNull(byId("calculators"))
        assertTrue(byId("system") == null)
        assertTrue(byId("diag_ai") == null)
        assertTrue(byId("sys_api_endpoints") == null)
        assertTrue(byId("sys_api_rate") == null)
    }

    @Test
    fun allHmiScreensAreReachable() {
        val all = allItems()
        val ids = all.map { it.id }.toSet()
        // every screen from HMI JSON except main should be in the tree
        val allScreens = HmiMenu.allScreens().associateBy { it.id }
        val excluded = mutableSetOf("system", "diag_ai", "sys_api_endpoints",
            "sys_api_rate", "sys_api_clients", "diag_net_api", "diag_net_ping")
        var changed: Boolean
        do {
            changed = false
            allScreens.values.forEach { screen ->
                if (screen.parent != null && screen.parent in excluded && excluded.add(screen.id)) changed = true
            }
        } while (changed)
        val hmiIds = allScreens.keys.filter { it != "main" && it !in excluded }.toSet()
        val missing = hmiIds - ids
        assertTrue("Missing supported HMI screens in APK tree: $missing", missing.isEmpty())
    }

    @Test
    fun leafActionsOpenAppScreens() {
        // Листья с пустым действием получают экран приложения, где аналог есть.
        val expected = mapOf(
            "params" to MenuOutcome.Editor("/api/config", "Параметры процесса"),
            "limits" to MenuOutcome.Editor("/api/config", "Пределы и безопасность"),
            "alarms" to MenuOutcome.ResetAlarm,
            "report" to MenuOutcome.Maintenance(MaintKind.DB_EXPORT),
            "diag_test_sensors" to MenuOutcome.Diag(DiagKind.SENSORS),
            "diag_test_actuators" to MenuOutcome.Maintenance(MaintKind.VALVE_STATE),
            "diag_test_result" to MenuOutcome.Diag(DiagKind.OVERVIEW),
        )
        expected.forEach { (id, outcome) ->
            val item = byId(id)
            assertNotNull("Missing $id", item)
            assertEquals("$id: ${item!!.action}", outcome, MenuActions.resolve(item))
        }
    }

    @Test
    fun everyLeafActionIsKnownToApp() {
        // Непустое действие обязано открывать экран приложения, а не "только на дисплее".
        val unknown = allItems()
            .filter { it.type != MenuType.SUBMENU }
            .filter { it.action.isNotBlank() }
            .filter { MenuActions.resolve(it) == MenuOutcome.OnDeviceOnly }
            .map { "${it.id} -> ${it.action}" }
        assertTrue("Неизвестные действия: $unknown", unknown.isEmpty())
    }

    @Test
    fun treeHasNoEmptySubmenus() {
        val empties = allItems().filter { it.type == MenuType.SUBMENU && it.children.isEmpty() }
        assertTrue("Empty submenus: ${empties.map { it.id }}", empties.isEmpty())
    }
}
