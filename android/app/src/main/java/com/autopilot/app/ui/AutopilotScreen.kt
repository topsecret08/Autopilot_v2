package com.autopilot.app.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.autopilot.app.data.ControllerParser
import com.autopilot.app.data.ControllerState
import com.autopilot.app.data.ProcessMode
import com.autopilot.app.data.ToggleSetting
import org.json.JSONObject
import java.util.Locale
import kotlin.math.roundToInt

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

/** Пункты для диалогов, которые открываются прямо с главного экрана. */
private fun dialogItem(title: String): MenuItem =
    MenuItem(id = "app.dialog", icon = "•", title = title, type = MenuType.ACTION)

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
    var finishAsk by remember { mutableStateOf(false) }
    var boostSetup by remember { mutableStateOf(false) }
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

    fun askStart(mode: ProcessMode) {
        pending = dialogItem(mode.title) to MenuOutcome.Start(mode)
    }

    fun askReset() {
        pending = dialogItem("Сброс аварии") to MenuOutcome.ResetAlarm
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
        else -> "Главный экран"
    }

    // Новый экран всегда открывается сверху, даже если прошлый был прокручен вниз.
    val scroll = rememberScrollState()
    LaunchedEffect(title) { scroll.scrollTo(0) }

    Scaffold(
        topBar = {
            TopAppBar(
                title = { Text(title, fontWeight = FontWeight.SemiBold) },
                navigationIcon = {
                    if (!atRoot) TextButton(onClick = { back() }) { Text("←") }
                },
                actions = {
                    if (ui.link == Link.LIVE) {
                        HmiBadge("LIVE", MaterialTheme.colorScheme.primary)
                    } else {
                        HmiBadge("ДЕМО", MaterialTheme.colorScheme.tertiary)
                    }
                    Spacer(Modifier.width(12.dp))
                },
            )
        },
    ) { padding ->
        Column(
            modifier = Modifier
                .padding(padding)
                .padding(horizontal = 12.dp, vertical = 10.dp)
                .verticalScroll(scroll),
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            LinkBanner(ui)
            if (atRoot) {
                Dashboard(
                    ui = ui,
                    vm = vm,
                    onReference = { reference = it },
                    onStart = ::askStart,
                    onReset = ::askReset,
                    onFinish = { finishAsk = true },
                    onBoostSetup = { boostSetup = true },
                )
            } else {
                StatusStrip(ui, vm, onFinish = { finishAsk = true })
            }
            if (notice.isNotBlank()) {
                HmiCard {
                    Text(notice, style = MaterialTheme.typography.bodyMedium)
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
                    HmiSection(section)
                    MenuTiles(items, role) { choose(it) }
                }
                else -> MenuList(stack.last().children, role) { choose(it) }
            }
            Spacer(Modifier.size(8.dp))
        }
    }

    val current = pending
    if (current != null) {
        val (item, outcome) = current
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

    if (finishAsk) {
        AlertDialog(
            onDismissRequest = { finishAsk = false },
            title = { Text("Конец работы") },
            text = {
                Text(
                    "Остановить процесс и сохранить журнал в новый файл?\n\n" +
                        "Контроллер запишет файл events_finish_<метка>.csv рядом с прошлыми журналами. " +
                        "Прошлые журналы останутся на контроллере.\n\n" +
                        "Потом 3 минуты работают только охлаждение и насос флегмы по поплавку.",
                )
            },
            confirmButton = {
                Button(
                    onClick = {
                        finishAsk = false
                        vm.finishWork()
                    },
                    colors = ButtonDefaults.buttonColors(
                        containerColor = MaterialTheme.colorScheme.error,
                        contentColor = MaterialTheme.colorScheme.onError,
                    ),
                ) { Text("Сохранить и стоп") }
            },
            dismissButton = {
                OutlinedButton(onClick = { finishAsk = false }) { Text("Отмена") }
            },
        )
    }

    if (boostSetup) {
        BoostSettingsDialog(
            state = ui.state,
            onDismiss = { boostSetup = false },
            onSave = { power, stopCube, stopCol ->
                boostSetup = false
                vm.saveBoostSettings(power, stopCube, stopCol)
            },
        )
    }
}

/** Плашка связи. Цвет и точка как у строки состояния панели HMI. */
@Composable
private fun LinkBanner(ui: UiState) {
    val live = ui.link == Link.LIVE
    val accent = if (live) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.tertiary
    val shape = RoundedCornerShape(12.dp)
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(accent.copy(alpha = 0.12f))
            .border(1.dp, accent.copy(alpha = 0.45f), shape)
            .padding(horizontal = 10.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.size(8.dp).background(accent, CircleShape))
        Spacer(Modifier.width(8.dp))
        Text(
            if (live) "Подключено" else "ДЕМО-РЕЖИМ",
            style = MaterialTheme.typography.labelMedium.copy(fontWeight = FontWeight.SemiBold),
            color = accent,
        )
        Spacer(Modifier.width(8.dp))
        val parts = buildList {
            if (live && ui.version.isNotBlank()) add("Версия ${ui.version}")
            if (ui.message.isNotBlank()) add(ui.message)
            if (isEmpty() && !live) add("Данные симулированы.")
        }
        Text(
            parts.joinToString(" · "),
            modifier = Modifier.weight(1f),
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
        )
    }
}

/** Главный экран в стиле панели HMI: процесс, крупные цифры, мощность, разгон, режимы и кнопки. */
@Composable
private fun Dashboard(
    ui: UiState,
    vm: AutopilotViewModel,
    onReference: (RefTab) -> Unit,
    onStart: (ProcessMode) -> Unit,
    onReset: () -> Unit,
    onFinish: () -> Unit,
    onBoostSetup: () -> Unit,
) {
    val state = ui.state
    val running = state?.running == true
    val alarm = state != null && (!state.safetyOk || state.estop)
    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        HmiSection("Процесс")
        HmiCard {
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text(
                        processTitle(state),
                        style = MaterialTheme.typography.titleMedium,
                        fontWeight = FontWeight.SemiBold,
                    )
                    Text(
                        processSubtitle(state),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    if (state?.finishActive == true) {
                        HmiBadge("Охлаждение ${state.finishLeftSec} с", MaterialTheme.colorScheme.primary)
                    }
                    if (state?.paused == true) HmiBadge("Пауза", MaterialTheme.colorScheme.tertiary)
                }
            }
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                HmiTile(
                    label = "Куб",
                    value = fmt(state?.cube),
                    unit = "°C",
                    sub = cubeHint(state),
                    modifier = Modifier.weight(1f),
                )
                HmiTile(
                    label = "Колонна",
                    value = fmt(state?.column),
                    unit = "°C",
                    sub = columnHint(state),
                    accent = if (state?.coolGuard == true) MaterialTheme.colorScheme.tertiary else null,
                    modifier = Modifier.weight(1f),
                )
            }
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                HmiTile(
                    label = "Отбор",
                    value = fmt(state?.rateMlMin),
                    unit = "мл/мин",
                    sub = "По весам",
                    modifier = Modifier.weight(1f),
                )
                HmiTile(
                    label = "Собрано",
                    value = fmt0(state?.collectedMl),
                    unit = "мл",
                    sub = "Всего за процесс",
                    modifier = Modifier.weight(1f),
                )
            }
            if ((state?.abvStream ?: 0.0) > 0.0) {
                HmiKeyValue("Крепость в струе", "${fmt(state?.abvStream)} %", MaterialTheme.colorScheme.primary)
            }
            if (state?.finishActive == true) {
                HmiKeyValue(
                    "Охлаждение и насос флегмы",
                    "осталось ${state.finishLeftSec} с",
                    MaterialTheme.colorScheme.primary,
                )
            }
        }

        PowerCard(ui, vm, onBoostSetup)

        NtcCard(ui)

        HmiSection("Режим работы")
        // Активный режим показываем только у работающего процесса: после «Конца работы» он уже не активен.
        ModeGrid(active = if (running) state?.mode else null, onStart = onStart)

        HmiSection("Управление")
        HmiCard {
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
                    colors = ButtonDefaults.buttonColors(
                        containerColor = MaterialTheme.colorScheme.error,
                        contentColor = MaterialTheme.colorScheme.onError,
                    ),
                    modifier = Modifier.weight(1f),
                ) { Text("СТОП") }
            }
            if (state?.finishActive != true) {
                OutlinedButton(onClick = onFinish, modifier = Modifier.fillMaxWidth()) {
                    Text("Конец работы")
                }
            }
            HmiKeyValue(
                "Защита",
                if (alarm) "АВАРИЯ" else "В норме",
                if (alarm) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.primary,
            )
            if (alarm) {
                OutlinedButton(onClick = onReset, modifier = Modifier.fillMaxWidth()) {
                    Text("Сброс аварии")
                }
            }
        }

        QuickReference(onOpen = onReference)
    }
}

/** Компактная строка состояния на внутренних экранах: те же кнопки, что на главном. */
@Composable
private fun StatusStrip(ui: UiState, vm: AutopilotViewModel, onFinish: () -> Unit) {
    val state = ui.state
    val running = state?.running == true
    HmiCard {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text(
                processTitle(state),
                modifier = Modifier.weight(1f),
                style = MaterialTheme.typography.titleSmall,
                fontWeight = FontWeight.SemiBold,
            )
            if (state?.finishActive == true) {
                HmiBadge("Охлаждение ${state.finishLeftSec} с", MaterialTheme.colorScheme.primary)
            }
        }
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text("Куб ${fmt(state?.cube)} °C", style = MaterialTheme.typography.bodySmall)
            Text("Колонна ${fmt(state?.column)} °C", style = MaterialTheme.typography.bodySmall)
            Text("${fmt0(state?.power)} %", style = MaterialTheme.typography.bodySmall)
        }
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            if (state?.paused == true) {
                OutlinedButton(
                    onClick = { vm.resume() },
                    enabled = !ui.busy && running,
                    modifier = Modifier.weight(1f),
                ) { Text("Продолжить") }
            }
            OutlinedButton(
                onClick = { vm.pause() },
                enabled = !ui.busy && running && state?.paused != true,
                modifier = Modifier.weight(1f),
            ) { Text("Пауза") }
            Button(
                onClick = { vm.stop() },
                enabled = !ui.busy && running,
                colors = ButtonDefaults.buttonColors(
                    containerColor = MaterialTheme.colorScheme.error,
                    contentColor = MaterialTheme.colorScheme.onError,
                ),
                modifier = Modifier.weight(1f),
            ) { Text("Стоп") }
        }
        if (running) {
            OutlinedButton(onClick = onFinish, modifier = Modifier.fillMaxWidth()) { Text("Конец работы") }
        }
    }
}

private fun processTitle(state: ControllerState?): String = when {
    state == null -> "Нет данных"
    !state.safetyOk || state.estop -> "АВАРИЯ"
    !state.running -> "Процесс остановлен"
    else -> ProcessMode.entries.firstOrNull { it.id == state.mode }?.title ?: state.mode.ifBlank { "Процесс" }
}

private fun processSubtitle(state: ControllerState?): String = when {
    state == null -> "Контроллер ещё не ответил"
    !state.safetyOk || state.estop -> "Проверьте защиту и сбросьте аварию"
    !state.running -> "Выберите режим и запустите процесс"
    state.paused -> "Пауза · ${elapsedText(state.elapsedSec)}"
    else -> "Работает · ${elapsedText(state.elapsedSec)}"
}

private fun elapsedText(seconds: Int): String {
    val total = seconds.coerceAtLeast(0)
    return if (total >= 3600) {
        "%d:%02d:%02d".format(Locale.US, total / 3600, (total % 3600) / 60, total % 60)
    } else {
        "%d:%02d".format(Locale.US, total / 60, total % 60)
    }
}

/** Скорость нагрева куба: считается по реальному интервалу датчика 1-Wire. */
private fun cubeHint(state: ControllerState?): String = when {
    state == null -> ""
    !state.running -> "Нет данных"
    state.cubeRising && state.cubeSlope > 0.0 -> "Рост +${fmt(state.cubeSlope)} °C/мин"
    state.cubeRising -> "Нагрев идёт"
    else -> "Стабильно"
}

/** Сторож колонны: резкий рост включает охлаждение и снимается сам. */
private fun columnHint(state: ControllerState?): String = when {
    state == null -> ""
    state.coolGuard -> "Резкий рост, охлаждение"
    !state.running -> "Нет данных"
    else -> "Стабильна"
}

@Composable
private fun ModeGrid(active: String?, onStart: (ProcessMode) -> Unit) {
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        // «Габриэль» — CAN-алиас двойной перегонки: в меню контроллера и PWA
        // отдельной плитки нет, API принимает id "gabriel" для совместимости.
        ProcessMode.entries.filter { it != ProcessMode.GABRIEL }.chunked(2).forEach { row ->
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                row.forEach { mode ->
                    ModeTile(
                        mode = mode,
                        active = mode.id == active,
                        modifier = Modifier.weight(1f),
                        onClick = { onStart(mode) },
                    )
                }
                if (row.size == 1) Spacer(Modifier.weight(1f))
            }
        }
    }
}

@Composable
private fun ModeTile(mode: ProcessMode, active: Boolean, modifier: Modifier, onClick: () -> Unit) {
    val accent = MaterialTheme.colorScheme.primary
    val shape = RoundedCornerShape(14.dp)
    Row(
        modifier = modifier
            .clip(shape)
            .background(if (active) accent.copy(alpha = 0.16f) else MaterialTheme.colorScheme.surface)
            .border(
                if (active) 1.5.dp else 1.dp,
                if (active) accent else MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.55f),
                shape,
            )
            .clickable(onClick = onClick)
            .padding(horizontal = 12.dp, vertical = 12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(modeEmoji(mode), fontSize = 22.sp)
        Spacer(Modifier.width(10.dp))
        Column {
            Text(
                mode.title,
                style = MaterialTheme.typography.bodyMedium,
                fontWeight = FontWeight.SemiBold,
                maxLines = 2,
            )
            if (active) {
                Text(
                    "Активный",
                    style = MaterialTheme.typography.labelSmall,
                    color = accent,
                )
            }
        }
    }
}

private fun modeEmoji(mode: ProcessMode): String = when (mode) {
    ProcessMode.DISTILL -> "🥃"
    ProcessMode.RECTIFY -> "⚗"
    ProcessMode.BEER -> "🍺"
    ProcessMode.PVK -> "♨"
    ProcessMode.NBK -> "🏭"
    ProcessMode.VACUUM -> "🧪"
    ProcessMode.DOUBLE -> "♻"
    ProcessMode.GABRIEL -> "🧫"
    ProcessMode.FERMENT -> "🌡"
}

@Composable
private fun NtcCard(ui: UiState) {
    val ntc = ui.ntc ?: return
    if (ntc.channels <= 0) return
    HmiCard {
        HmiLabel("NTC на ADS1115")
        ntc.celsius.forEachIndexed { index, value ->
            Row(
                Modifier.fillMaxWidth().padding(vertical = 2.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text(
                    "NTC ${index + 1}",
                    modifier = Modifier.weight(1f),
                    style = MaterialTheme.typography.bodyMedium,
                )
                Text(
                    when {
                        value != null -> fmt(value) + " °C"
                        ntc.present.getOrNull(index) == true -> "нет данных"
                        else -> "—"
                    },
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }
    }
}

/** Мощность, АВТО и разгон: те же элементы, что на панели и в PWA. */
@Composable
private fun PowerCard(ui: UiState, vm: AutopilotViewModel, onBoostSetup: () -> Unit) {
    val state = ui.state
    val current = state?.power?.toFloat() ?: 0f
    var target by remember { mutableFloatStateOf(current) }
    var dragging by remember { mutableStateOf(false) }
    LaunchedEffect(current) {
        if (!dragging) target = current
    }
    val enabled = state?.running == true && !ui.busy
    val boost = state?.boostActive == true
    fun stepTo(value: Float) {
        target = value.coerceIn(0f, 100f)
        vm.setPower(target.toDouble())
    }
    HmiCard {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            HmiLabel("Мощность нагрева", Modifier.weight(1f))
            HmiBadge(
                if (boost) "Разгон" else "Авто",
                if (boost) MaterialTheme.colorScheme.tertiary else MaterialTheme.colorScheme.primary,
            )
        }
        Row(verticalAlignment = Alignment.Bottom) {
            Text(
                fmt0(target.toDouble()),
                style = MaterialTheme.typography.displaySmall.copy(fontWeight = FontWeight.Bold),
            )
            Text(
                "%",
                modifier = Modifier.padding(start = 2.dp, bottom = 6.dp),
                style = MaterialTheme.typography.titleMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedButton(onClick = { stepTo(target - 1f) }, enabled = enabled) { Text("−") }
            Slider(
                value = target,
                onValueChange = {
                    dragging = true
                    target = it.roundToInt().toFloat()
                },
                onValueChangeFinished = {
                    dragging = false
                    vm.setPower(target.toDouble())
                },
                valueRange = 0f..100f,
                enabled = enabled,
                colors = SliderDefaults.colors(
                    thumbColor = MaterialTheme.colorScheme.tertiary,
                    activeTrackColor = MaterialTheme.colorScheme.tertiary,
                ),
                modifier = Modifier.weight(1f),
            )
            OutlinedButton(onClick = { stepTo(target + 1f) }, enabled = enabled) { Text("+") }
        }
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text("0", style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            Text("100 %", style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedButton(onClick = { vm.setPower(null) }, enabled = enabled, modifier = Modifier.weight(1f)) {
                Text("АВТО")
            }
            Button(
                onClick = { if (boost) vm.boostStop() else vm.boostStart() },
                enabled = !ui.busy && (state?.running == true || boost),
                colors = ButtonDefaults.buttonColors(
                    containerColor = if (boost) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.tertiary,
                    contentColor = if (boost) MaterialTheme.colorScheme.onError else MaterialTheme.colorScheme.onTertiary,
                ),
                // Короткие отступы: на узком экране надпись не переносится на вторую строку.
                contentPadding = PaddingValues(horizontal = 12.dp),
                modifier = Modifier.weight(1f),
            ) {
                Text(if (boost) "СТОП РАЗГОНА" else "РАЗГОН")
            }
        }
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text(
                boostHint(state),
                modifier = Modifier.weight(1f),
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            TextButton(onClick = onBoostSetup) { Text("Настроить") }
        }
        if (!enabled) {
            Text(
                "Мощность меняется только во время процесса.",
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
    }
}

/** Мощность разгона и пороги остановки. 0 у порога — порог выключен. */
private fun boostHint(state: ControllerState?): String {
    val power = state?.boostPower ?: 0.0
    val cube = state?.boostStopCube ?: 0.0
    val col = state?.boostStopCol ?: 0.0
    val cubeText = if (cube > 0.0) "${fmt(cube)} °C" else "выкл."
    val colText = if (col > 0.0) "${fmt(col)} °C" else "выкл."
    return "Разгон ${fmt0(power)} % · стоп по кубу $cubeText, по колонне $colText."
}

@Composable
private fun BoostSettingsDialog(
    state: ControllerState?,
    onDismiss: () -> Unit,
    onSave: (power: Double, stopCube: Double, stopCol: Double) -> Unit,
) {
    var power by remember { mutableStateOf(fmt0(state?.boostPower)) }
    var stopCube by remember { mutableStateOf(fmt(state?.boostStopCube)) }
    var stopCol by remember { mutableStateOf(fmt(state?.boostStopCol)) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("Разгон") },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text(
                    "Мощность второго ТЭНа и пороги, при которых разгон выключается. " +
                        "Порог 0 — выключен.",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                OutlinedTextField(
                    value = power,
                    onValueChange = { power = it },
                    label = { Text("Мощность разгона, %") },
                    singleLine = true,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                    modifier = Modifier.fillMaxWidth(),
                )
                OutlinedTextField(
                    value = stopCube,
                    onValueChange = { stopCube = it },
                    label = { Text("Стоп по кубу, °C") },
                    singleLine = true,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Decimal),
                    modifier = Modifier.fillMaxWidth(),
                )
                OutlinedTextField(
                    value = stopCol,
                    onValueChange = { stopCol = it },
                    label = { Text("Стоп по колонне, °C") },
                    singleLine = true,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Decimal),
                    modifier = Modifier.fillMaxWidth(),
                )
            }
        },
        confirmButton = {
            Button(onClick = {
                onSave(
                    power.replace(',', '.').toDoubleOrNull() ?: 0.0,
                    stopCube.replace(',', '.').toDoubleOrNull() ?: 0.0,
                    stopCol.replace(',', '.').toDoubleOrNull() ?: 0.0,
                )
            }) { Text("Сохранить") }
        },
        dismissButton = {
            OutlinedButton(onClick = onDismiss) { Text("Отмена") }
        },
    )
}

@Composable
private fun QuickReference(onOpen: (RefTab) -> Unit) {
    HmiSection("Справочник")
    // Короткие отступы: на узком экране значок и подпись остаются в одной строке кнопки.
    val tight = PaddingValues(horizontal = 10.dp)
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        listOf(RefTab.CALC, RefTab.RECIPES).forEach { tab ->
            OutlinedButton(
                onClick = { onOpen(tab) },
                contentPadding = tight,
                modifier = Modifier.weight(1f),
            ) {
                Text("${tab.icon} ${tab.title}", maxLines = 1)
            }
        }
    }
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        listOf(RefTab.HELP, RefTab.DOCS).forEach { tab ->
            OutlinedButton(
                onClick = { onOpen(tab) },
                contentPadding = tight,
                modifier = Modifier.weight(1f),
            ) {
                Text("${tab.icon} ${tab.title}", maxLines = 1)
            }
        }
    }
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

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun RoleCard(settings: Settings, onRole: (Int) -> Unit) {
    HmiCard {
        Text("Роль", style = MaterialTheme.typography.titleMedium)
        Text(
            "Роль скрывает пункты меню, как на дисплее. Контроллер проверяет свои права отдельно.",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        FlowRow(
            horizontalArrangement = Arrangement.spacedBy(6.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp),
        ) {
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

/** Тумблеры меню контроллера: те же настройки, что на экране дисплея, с проверкой роли на контроллере. */
@Composable
private fun TogglesSection(vm: AutopilotViewModel) {
    var toggles by remember { mutableStateOf<List<ToggleSetting>>(emptyList()) }
    var status by remember { mutableStateOf("Нажмите «Обновить».") }
    HmiCard {
        Text("Тумблеры контроллера", style = MaterialTheme.typography.titleMedium)
        OutlinedButton(onClick = {
            vm.execute {
                toggles = ControllerParser.toggles(it.getArray("/api/menu/toggles"))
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
                        vm.execute {
                            it.postJson(
                                "/api/menu/toggle",
                                JSONObject().put("key", item.key).put("value", if (on) 1 else 0),
                            )
                            toggles = ControllerParser.toggles(it.getArray("/api/menu/toggles"))
                        }
                    },
                )
            }
        }
    }
}

@Composable
private fun EventsSection(vm: AutopilotViewModel) {
    var lines by remember { mutableStateOf("Нажмите «Обновить».") }
    HmiCard {
        Text("Журнал событий", style = MaterialTheme.typography.titleMedium)
        OutlinedButton(onClick = {
            vm.execute {
                val events = ControllerParser.events(it.getArray("/api/events"))
                lines = if (events.isEmpty()) "Событий нет." else events.joinToString("\n")
            }
        }) { Text("Обновить") }
        Text(lines, style = MaterialTheme.typography.bodySmall)
    }
}

@Composable
private fun SettingsCard(settings: Settings, onSave: (Settings) -> Unit) {
    var host by remember(settings) { mutableStateOf(settings.host) }
    var apiKey by remember(settings) { mutableStateOf(settings.apiKey) }
    var forceDemo by remember(settings) { mutableStateOf(settings.forceDemo) }

    HmiCard {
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

private fun fmt(value: Double?): String =
    if (value == null || value.isNaN()) "—" else "%.1f".format(Locale.US, value)

private fun fmt0(value: Double?): String =
    if (value == null || value.isNaN()) "—" else "%.0f".format(Locale.US, value)
