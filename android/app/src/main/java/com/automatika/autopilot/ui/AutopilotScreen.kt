package com.automatika.autopilot.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Slider
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.automatika.autopilot.data.ControllerParser
import com.automatika.autopilot.data.ControllerState
import com.automatika.autopilot.data.ToggleSetting
import org.json.JSONObject
import com.automatika.autopilot.data.ProcessMode

/** Пункт «Приложение»: подключение, роль, журнал и ручная мощность. Есть только в приложении. */
private val APP_TILE = MenuItem(
    id = "app.page",
    icon = "📱",
    title = "Приложение и подключение",
    type = MenuType.SCREEN,
    colorCategory = 10,
)

/** Пункт «Справочник»: калькуляторы, рецепты, справка и техдокументация внутри APK. */
private val REF_TILE = MenuItem(
    id = "app.reference",
    icon = "📚",
    title = "Справочник",
    type = MenuType.SCREEN,
    colorCategory = 9,
)

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun AutopilotScreen(vm: AutopilotViewModel) {
    val ui by vm.ui.collectAsStateWithLifecycle()
    val role = ui.settings.role

    val context = LocalContext.current
    val rootMenu = remember(context) { listOf(REF_TILE) + HmiMenu.load(context) + APP_TILE }
    val stack = remember { mutableStateListOf<MenuItem>() }
    var editor by remember { mutableStateOf<MenuOutcome.Editor?>(null) }
    var view by remember { mutableStateOf<MenuOutcome.View?>(null) }
    var calc by remember { mutableStateOf<MenuOutcome.Calc?>(null) }
    var graph by remember { mutableStateOf(false) }
    var historyOpen by remember { mutableStateOf(false) }
    var aiOpen by remember { mutableStateOf(false) }
    var maint by remember { mutableStateOf<MenuOutcome.Maintenance?>(null) }
    var recipes by remember { mutableStateOf<MenuOutcome.Recipes?>(null) }
    var help by remember { mutableStateOf<MenuOutcome.Help?>(null) }
    var diag by remember { mutableStateOf<MenuOutcome.Diag?>(null) }
    var appPage by remember { mutableStateOf(false) }
    var reference by remember { mutableStateOf<RefTab?>(null) }
    var doc by remember { mutableStateOf<String?>(null) }
    var pending by remember { mutableStateOf<Pair<MenuItem, MenuOutcome>?>(null) }
    var notice by remember { mutableStateOf("") }

    val currentEditor = editor
    val currentReference = reference
    val atRoot = currentEditor == null && view == null && calc == null && !graph && !historyOpen && !aiOpen && maint == null && recipes == null && help == null && diag == null && !appPage && currentReference == null && doc == null && stack.isEmpty()

    fun back() {
        when {
            currentEditor != null -> editor = null
            view != null -> view = null
            doc != null -> doc = null
            calc != null -> calc = null
            graph -> graph = false
            historyOpen -> historyOpen = false
            aiOpen -> aiOpen = false
            maint != null -> maint = null
            recipes != null -> recipes = null
            help != null -> help = null
            diag != null -> diag = null
            currentReference != null -> reference = null
            appPage -> appPage = false
            stack.isNotEmpty() -> stack.removeAt(stack.lastIndex)
        }
    }

    fun choose(item: MenuItem) {
        notice = ""
        if (item.id == APP_TILE.id) {
            appPage = true
            return
        }
        if (item.id == REF_TILE.id) {
            reference = RefTab.CALC
            return
        }
        if (!MenuRules.isAvailable(item, role)) {
            notice = "«${item.title}» доступно с ролью: ${Roles.name(item.requiredRole)}."
            return
        }
        when (val outcome = MenuActions.resolve(item)) {
            MenuOutcome.Open -> stack.add(item)
            is MenuOutcome.Start, MenuOutcome.ResetAlarm -> pending = item to outcome
            is MenuOutcome.Editor -> editor = outcome
            is MenuOutcome.View -> view = outcome
            is MenuOutcome.Calc -> calc = outcome
            MenuOutcome.Graph -> graph = true
            MenuOutcome.History -> historyOpen = true
            MenuOutcome.AiStatus -> aiOpen = true
            is MenuOutcome.Maintenance -> maint = outcome
            is MenuOutcome.Recipes -> recipes = outcome
            is MenuOutcome.Help -> help = outcome
            is MenuOutcome.Diag -> diag = outcome
            MenuOutcome.OnDeviceOnly -> notice = "«${item.title}» пока доступно только на дисплее контроллера."
        }
    }

    BackHandler(enabled = !atRoot) { back() }

    val title = when {
        currentEditor != null -> currentEditor.title
        view != null -> view?.title ?: "Просмотр"
        calc != null -> calc?.kind?.title ?: "Калькулятор"
        graph -> "График"
        historyOpen -> "История процессов"
        aiOpen -> "Статус ИИ"
        maint != null -> maint?.kind?.title ?: "Обслуживание"
        recipes != null -> recipes?.title ?: "Рецепты"
        help != null -> help?.title ?: "Справка"
        diag != null -> diag?.kind?.title ?: "Диагностика"
        doc != null -> "Техническая документация"
        currentReference != null -> "Справочник: ${currentReference.title}"
        appPage -> "Приложение и подключение"
        stack.isNotEmpty() -> stack.last().title
        else -> "Главное меню"
    }

    Scaffold(
        topBar = {
            TopAppBar(
                title = { Text(title) },
                navigationIcon = {
                    if (!atRoot) TextButton(onClick = { back() }) { Text("←") }
                },
            )
        },
    ) { padding ->
        Column(
            modifier = Modifier
                .padding(padding)
                .padding(12.dp)
                .verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            LinkBanner(ui)
            if (atRoot) Dashboard(ui, vm, onReference = { reference = it }) else StatusStrip(ui, vm)
            if (notice.isNotBlank()) {
                Card(Modifier.fillMaxWidth()) {
                    Text(notice, Modifier.padding(12.dp), style = MaterialTheme.typography.bodyMedium)
                }
            }
            when {
                currentEditor != null -> JsonEditorCard(currentEditor.title, currentEditor.path, vm)
                view != null -> view?.let { JsonViewCard(it.title, it.path, vm) }
                calc != null -> calc?.let { CalculatorCard(it.kind) }
                graph -> GraphCard(ui.state)
                historyOpen -> HistoryCard(vm)
                aiOpen -> AiStatusCard(vm)
                maint != null -> maint?.let { MaintenanceCard(it.kind, vm) }
                recipes != null -> recipes?.let { RecipesCard(it.category, it.title) }
                help != null -> help?.let { HelpCard(it.articleId, it.title, vm) }
                diag != null -> diag?.let { DiagCard(it.kind, vm) }
                doc != null -> doc?.let { DocCard(it) }
                currentReference != null -> ReferenceScreen(
                    tab = currentReference,
                    onTab = { reference = it },
                    onCalc = { calc = MenuOutcome.Calc(it) },
                    onRecipes = { category, title -> recipes = MenuOutcome.Recipes(category, title) },
                    onHelp = { id, title -> help = MenuOutcome.Help(id, title) },
                    onDoc = { doc = it },
                )
                appPage -> AppPage(ui, vm)
                stack.isEmpty() -> groupRootMenu(rootMenu).forEach { (section, items) ->
                    Text(section, style = MaterialTheme.typography.titleMedium)
                    MenuTiles(items, role) { choose(it) }
                }
                else -> MenuList(stack.last().children, role) { choose(it) }
            }
        }
    }

    pending?.let { (item, outcome) ->
        AlertDialog(
            onDismissRequest = { pending = null },
            title = { Text(item.title) },
            text = {
                Text(
                    when (outcome) {
                        is MenuOutcome.Start -> "Запустить процесс «${outcome.mode.title}»?"
                        else -> "Сбросить аварию? Проверьте, что E-STOP отпущен и уровень жидкости в норме."
                    },
                )
            },
            confirmButton = {
                Button(onClick = {
                    when (outcome) {
                        is MenuOutcome.Start -> vm.start(outcome.mode.id)
                        MenuOutcome.ResetAlarm -> vm.resetSafety()
                        else -> Unit
                    }
                    pending = null
                }) { Text("Да") }
            },
            dismissButton = {
                OutlinedButton(onClick = { pending = null }) { Text("Отмена") }
            },
        )
    }
}

@Composable
private fun LinkBanner(ui: UiState) {
    val live = ui.link == Link.LIVE
    Card(
        modifier = Modifier.fillMaxWidth(),
        colors = CardDefaults.cardColors(
            containerColor = if (live) MaterialTheme.colorScheme.primaryContainer
            else MaterialTheme.colorScheme.tertiaryContainer,
        ),
    ) {
        Column(Modifier.padding(12.dp)) {
            Text(
                if (live) "Подключено к контроллеру (${ui.version})" else "ДЕМО-РЕЖИМ",
                style = MaterialTheme.typography.titleSmall,
            )
            if (ui.message.isNotBlank()) {
                Text(ui.message, style = MaterialTheme.typography.bodySmall)
            }
        }
    }
}

/** Строка состояния как на главном экране дисплея: температуры, мощность, процесс, пауза и стоп. */
@Composable
private fun StatusStrip(ui: UiState, vm: AutopilotViewModel) {
    val state = ui.state
    val running = state?.running == true
    val alarm = state != null && (!state.safetyOk || state.estop)
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                Text("Куб ${fmt(state?.cube)} °C")
                Text("Царга ${fmt(state?.column)} °C")
                Text("Мощность ${fmt(state?.power)} %")
            }
            if ((state?.abvStream ?: 0.0) > 0.0) {
                Text(
                    "Крепость в струе ${fmt(state?.abvStream)} %",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.primary,
                )
            }
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
                Text(processText(state, alarm), style = MaterialTheme.typography.bodyMedium)
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    if (state?.paused == true) {
                        OutlinedButton(
                            onClick = { vm.resume() },
                            enabled = !ui.busy && running,
                        ) { Text("Продолжить") }
                    }
                    OutlinedButton(
                        onClick = { vm.pause() },
                        enabled = !ui.busy && running && state?.paused != true,
                    ) { Text("Пауза") }
                    Button(onClick = { vm.stop() }, enabled = !ui.busy && running) { Text("Стоп") }
                }
            }
        }
    }
}

private fun processText(state: ControllerState?, alarm: Boolean): String = when {
    state == null -> "Нет данных"
    alarm -> "АВАРИЯ: сбросьте в меню «Сброс аварии»"
    !state.running -> "Процесс остановлен"
    state.paused -> "Пауза, ${state.elapsedSec} с"
    else -> "${ProcessMode.entries.firstOrNull { it.id == state.mode }?.title ?: state.mode}, ${state.elapsedSec} с"
}

/** Раздел «Приложение»: подключение, роль, ручная мощность и журнал. */
@Composable
private fun AppPage(ui: UiState, vm: AutopilotViewModel) {
    UpdateCard()
    RoleCard(ui.settings) { role -> vm.saveSettings(ui.settings.copy(role = role)) }
    SettingsCard(settings = ui.settings, onSave = vm::saveSettings)
    TogglesSection(vm)
    EventsSection(vm)
}

@Composable
private fun RoleCard(settings: Settings, onRole: (Int) -> Unit) {
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text("Роль", style = MaterialTheme.typography.titleMedium)
            Text(
                "Роль скрывает пункты меню, как на дисплее. Контроллер проверяет свои права отдельно.",
                style = MaterialTheme.typography.bodySmall,
            )
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                listOf(Roles.OPERATOR, Roles.ENGINEER, Roles.ADMIN).forEach { role ->
                    if (settings.role == role) {
                        Button(onClick = { onRole(role) }) { Text(Roles.name(role)) }
                    } else {
                        OutlinedButton(onClick = { onRole(role) }) { Text(Roles.name(role)) }
                    }
                }
            }
        }
    }
}

/** Главный экран по образцу дисплея: температуры, мощность, пауза и стоп, строка безопасности. */
@Composable
private fun Dashboard(ui: UiState, vm: AutopilotViewModel, onReference: (RefTab) -> Unit) {
    val state = ui.state
    val running = state?.running == true
    val alarm = state != null && (!state.safetyOk || state.estop)
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Text(processText(state, alarm), style = MaterialTheme.typography.bodyMedium)
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            TempCard("КУБ", fmt(state?.cube), Modifier.weight(1f))
            TempCard("ЦАРГА", fmt(state?.column), Modifier.weight(1f))
        }
        if ((state?.abvStream ?: 0.0) > 0.0) {
            Text(
                "Крепость в струе: ${fmt(state?.abvStream)} %",
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.primary,
            )
        }
        PowerCard(ui, vm)
        QuickReference(onOpen = onReference)
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            if (state?.paused == true) {
                OutlinedButton(
                    onClick = { vm.resume() },
                    enabled = !ui.busy && running,
                    modifier = Modifier.weight(1f),
                ) { Text("ПРОДОЛЖИТЬ") }
            }
            OutlinedButton(
                onClick = { vm.pause() },
                enabled = !ui.busy && running && state?.paused != true,
                modifier = Modifier.weight(1f),
            ) { Text("ПАУЗА") }
            Button(
                onClick = { vm.stop() },
                enabled = !ui.busy && running,
                colors = ButtonDefaults.buttonColors(containerColor = MaterialTheme.colorScheme.error),
                modifier = Modifier.weight(1f),
            ) { Text("СТОП") }
        }
        Card(Modifier.fillMaxWidth()) {
            Text(
                if (alarm) "Защита сработала: проверьте журнал" else "Защита в норме",
                modifier = Modifier.padding(12.dp),
                color = if (alarm) MaterialTheme.colorScheme.error else Color(0xFF2ECC71),
                fontWeight = FontWeight.SemiBold,
            )
        }
    }
}

@Composable
private fun QuickReference(onOpen: (RefTab) -> Unit) {
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Text(
            "Справочник",
            style = MaterialTheme.typography.titleSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            listOf(RefTab.CALC, RefTab.RECIPES).forEach { tab ->
                OutlinedButton(onClick = { onOpen(tab) }, modifier = Modifier.weight(1f)) {
                    Text("${tab.icon} ${tab.title}")
                }
            }
        }
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            listOf(RefTab.HELP, RefTab.DOCS).forEach { tab ->
                OutlinedButton(onClick = { onOpen(tab) }, modifier = Modifier.weight(1f)) {
                    Text("${tab.icon} ${tab.title}")
                }
            }
        }
    }
}

@Composable
private fun TempCard(label: String, value: String, modifier: Modifier) {
    Card(modifier) {
        Column(Modifier.padding(14.dp)) {
            Text(label, style = MaterialTheme.typography.labelLarge, color = MaterialTheme.colorScheme.onSurfaceVariant)
            Text("$value °C", style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.Bold)
        }
    }
}

@Composable
private fun PowerCard(ui: UiState, vm: AutopilotViewModel) {
    val current = ui.state?.power?.toFloat() ?: 0f
    var target by remember { mutableFloatStateOf(current) }
    val enabled = ui.state?.running == true && !ui.busy
    fun stepTo(value: Float) {
        target = value.coerceIn(0f, 100f)
        vm.setPower(target.toDouble())
    }
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text("МОЩНОСТЬ НАГРЕВА", style = MaterialTheme.typography.labelLarge, color = MaterialTheme.colorScheme.onSurfaceVariant)
            Text("${"%.0f".format(target)} %", style = MaterialTheme.typography.displaySmall, fontWeight = FontWeight.Bold)
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedButton(onClick = { stepTo(target - 1f) }, enabled = enabled) { Text("−") }
                Slider(
                    value = target,
                    onValueChange = { target = it },
                    onValueChangeFinished = { vm.setPower(target.toDouble()) },
                    valueRange = 0f..100f,
                    steps = 99,
                    enabled = enabled,
                    modifier = Modifier.weight(1f),
                )
                OutlinedButton(onClick = { stepTo(target + 1f) }, enabled = enabled) { Text("+") }
            }
            Button(onClick = { vm.setPower(null) }, enabled = enabled, modifier = Modifier.fillMaxWidth()) {
                Text("АВТО")
            }
            if (!enabled) {
                Text("Мощность меняется только во время процесса.", style = MaterialTheme.typography.bodySmall)
            }
        }
    }
}

/** Тумблеры меню контроллера: те же настройки, что на экране дисплея, с проверкой роли на контроллере. */
@Composable
private fun TogglesSection(vm: AutopilotViewModel) {
    var toggles by remember { mutableStateOf<List<ToggleSetting>>(emptyList()) }
    var status by remember { mutableStateOf("Нажмите «Обновить».") }
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text("Тумблеры контроллера", style = MaterialTheme.typography.titleMedium)
            OutlinedButton(onClick = {
                vm.execute { api ->
                    toggles = ControllerParser.toggles(api.getArray("/api/menu/toggles"))
                    status = if (toggles.isEmpty()) "Тумблеров нет." else ""
                }
            }) { Text("Обновить") }
            if (status.isNotBlank()) Text(status, style = MaterialTheme.typography.bodySmall)
            toggles.forEach { item ->
                Row(
                    Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Text(item.title, Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
                    Switch(
                        checked = item.value,
                        enabled = item.editable,
                        onCheckedChange = { on ->
                            vm.execute { api ->
                                api.postJson(
                                    "/api/menu/toggle",
                                    JSONObject().put("key", item.key).put("value", if (on) 1 else 0),
                                )
                                toggles = ControllerParser.toggles(api.getArray("/api/menu/toggles"))
                            }
                        },
                    )
                }
            }
        }
    }
}

@Composable
private fun EventsSection(vm: AutopilotViewModel) {
    var lines by remember { mutableStateOf("Нажмите «Обновить».") }
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text("Журнал событий", style = MaterialTheme.typography.titleMedium)
            OutlinedButton(onClick = {
                vm.execute { api ->
                    val events = ControllerParser.events(api.getArray("/api/events"))
                    lines = if (events.isEmpty()) "Событий нет." else events.joinToString("\n")
                }
            }) { Text("Обновить") }
            Text(lines)
        }
    }
}

@Composable
private fun SettingsCard(settings: Settings, onSave: (Settings) -> Unit) {
    var host by remember(settings) { mutableStateOf(settings.host) }
    var apiKey by remember(settings) { mutableStateOf(settings.apiKey) }
    var forceDemo by remember(settings) { mutableStateOf(settings.forceDemo) }

    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text("Подключение", style = MaterialTheme.typography.titleMedium)
            OutlinedTextField(
                value = host,
                onValueChange = { host = it },
                label = { Text("Адрес контроллера") },
                singleLine = true,
                modifier = Modifier.fillMaxWidth(),
            )
            OutlinedTextField(
                value = apiKey,
                onValueChange = { apiKey = it },
                label = { Text("API-ключ") },
                singleLine = true,
                visualTransformation = PasswordVisualTransformation(),
                modifier = Modifier.fillMaxWidth(),
            )
            Row(
                Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text("Только демо-режим")
                Switch(checked = forceDemo, onCheckedChange = { forceDemo = it })
            }
            Button(
                onClick = {
                    onSave(
                        settings.copy(
                            host = host.trim().ifBlank { Settings.DEFAULT_HOST },
                            apiKey = apiKey.trim(),
                            forceDemo = forceDemo,
                        ),
                    )
                },
                modifier = Modifier.fillMaxWidth(),
            ) { Text("Сохранить") }
        }
    }
}

private fun fmt(value: Double?): String =
    if (value == null || value.isNaN()) "—" else "%.1f".format(value)
