package com.autopilot.app.ui

import android.content.Context
import android.content.SharedPreferences
import androidx.lifecycle.ViewModel
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.viewModelScope
import com.autopilot.app.data.ControllerApi
import com.autopilot.app.data.ControllerState
import com.autopilot.app.data.DemoController
import com.autopilot.app.data.HttpControllerApi
import com.autopilot.app.data.NtcState
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

data class Settings(
    val host: String = DEFAULT_HOST,
    val apiKey: String = "",
    val forceDemo: Boolean = false,
    /** Роль пользователя в приложении: по ней скрываются пункты меню, как на дисплее. */
    val role: Int = ROLE_OPERATOR,
) {
    companion object {
        const val DEFAULT_HOST = "autopilot.local"
        const val ROLE_OPERATOR = 1
    }
}

/** LIVE — контроллер отвечает; DEMO — показываются симулированные данные. */
enum class Link { LIVE, DEMO }

data class UiState(
    val settings: Settings = Settings(),
    val link: Link = Link.DEMO,
    val state: ControllerState? = null,
    val version: String = "",
    val ntc: NtcState? = null,
    val message: String = "",
    val busy: Boolean = false,
)

/** Хранит настройки подключения между запусками приложения. */
class SettingsStore(context: Context) {
    private val prefs: SharedPreferences =
        context.getSharedPreferences("app", Context.MODE_PRIVATE)

    fun load(): Settings = Settings(
        host = prefs.getString(KEY_HOST, Settings.DEFAULT_HOST) ?: Settings.DEFAULT_HOST,
        apiKey = prefs.getString(KEY_API_KEY, "") ?: "",
        forceDemo = prefs.getBoolean(KEY_FORCE_DEMO, false),
        role = prefs.getInt(KEY_ROLE, Settings.ROLE_OPERATOR),
    )

    fun save(settings: Settings) {
        prefs.edit()
            .putString(KEY_HOST, settings.host)
            .putString(KEY_API_KEY, settings.apiKey)
            .putBoolean(KEY_FORCE_DEMO, settings.forceDemo)
            .putInt(KEY_ROLE, settings.role)
            .apply()
    }

    private companion object {
        const val KEY_HOST = "host"
        const val KEY_API_KEY = "api_key"
        const val KEY_FORCE_DEMO = "force_demo"
        const val KEY_ROLE = "role"
    }
}

class AutopilotViewModel(
    private val store: SettingsStore,
    private val demo: DemoController = DemoController(),
    private val live: (Settings) -> ControllerApi = { HttpControllerApi(it.host, it.apiKey) },
) : ViewModel() {

    private val _ui = MutableStateFlow(UiState(settings = store.load()))
    val ui: StateFlow<UiState> = _ui.asStateFlow()

    private var failures = 0

    init {
        viewModelScope.launch {
            while (true) {
                poll()
                delay(POLL_INTERVAL_MS)
            }
        }
    }

    fun saveSettings(settings: Settings) {
        store.save(settings)
        failures = 0
        _ui.update { it.copy(settings = settings) }
        viewModelScope.launch { poll() }
    }

    fun start(mode: String = "") = execute { it.start(mode) }
    fun stop() = execute { it.stop() }
    fun pause() = execute { it.pause() }
    fun resume() = execute { it.resume() }
    fun setPower(percent: Double?) = execute { it.setPower(percent) }
    fun resetSafety() = execute { it.resetSafety() }

    /** Разгон: старт и ручная остановка. Работает только во время процесса. */
    fun boostStart() = execute {
        it.boost("start")
        notify("Разгон включён.")
    }

    fun boostStop() = execute {
        it.boost("stop")
        notify("Разгон выключен.")
    }

    /** Конец работы: стоп, журнал в новый файл, охлаждение и насос флегмы 3 минуты. */
    fun finishWork() = execute {
        val result = it.finishWork()
        val path = result.optString("log_path", "")
        val saved = result.optBoolean("log_saved", false)
        val cool = result.optInt("cool_s", 180)
        notify(
            when {
                saved && path.isNotBlank() -> "Журнал сохранён: $path"
                path.isNotBlank() -> "Журнал не сохранён. Файл: $path"
                else -> "Журнал не сохранён."
            } + " Охлаждение и насос флегмы: $cool с.",
        )
    }

    /** Новые параметры разгона: мощность и пороги остановки. */
    fun saveBoostSettings(power: Double, stopCube: Double, stopCol: Double) = execute {
        it.postJson(
            "/api/boost",
            org.json.JSONObject()
                .put("action", "set")
                .put("power", power)
                .put("stop_cube_c", stopCube)
                .put("stop_column_c", stopCol),
        )
        notify("Настройки разгона сохранены.")
    }

    /**
     * Выполняет произвольное действие с активным контроллером (живым или демо)
     * и обновляет состояние. Используется и для команд, и для чтения/записи настроек.
     */
    fun execute(action: suspend (ControllerApi) -> Unit) {
        viewModelScope.launch {
            val current = _ui.value
            val api: ControllerApi = if (current.link == Link.LIVE && !current.settings.forceDemo) {
                live(current.settings)
            } else {
                demo
            }
            _ui.update { it.copy(busy = true, message = "") }
            try {
                action(api)
            } catch (e: Exception) {
                _ui.update { it.copy(message = "Не выполнено: ${e.message}") }
            } finally {
                _ui.update { it.copy(busy = false) }
            }
            poll()
        }
    }

    /** Сообщение для пользователя (например, «Сохранено»). */
    fun notify(text: String) {
        _ui.update { it.copy(message = text) }
    }

    /** Демо-режим: имитация аварии, чтобы проверить блокировку запуска. */
    fun simulateAlarm() {
        viewModelScope.launch {
            demo.triggerAlarm()
            poll()
        }
    }

    private suspend fun poll() {
        val settings = _ui.value.settings
        if (settings.forceDemo) {
            failures = 0
            showDemo("Данные симулированы.")
            return
        }
        try {
            val api = live(settings)
            val state = api.state()
            failures = 0
            val version = runCatching { api.health().version }.getOrDefault("")
            val ntc = runCatching { api.ntc() }.getOrNull()
            _ui.update {
                it.copy(link = Link.LIVE, state = state, version = version, ntc = ntc)
            }
        } catch (e: Exception) {
            failures++
            if (failures >= FAILURES_BEFORE_DEMO) {
                showDemo("Нет связи с контроллером. Данные симулированы.")
            } else {
                _ui.update { it.copy(message = "Нет связи с контроллером, повторяем…") }
            }
        }
    }

    private suspend fun showDemo(message: String) {
        val state = demo.state()
        _ui.update {
            it.copy(link = Link.DEMO, state = state, version = "демо", message = message)
        }
    }

    private companion object {
        const val POLL_INTERVAL_MS = 2000L
        const val FAILURES_BEFORE_DEMO = 2
    }
}

class AutopilotViewModelFactory(private val context: Context) : ViewModelProvider.Factory {
    @Suppress("UNCHECKED_CAST")
    override fun <T : ViewModel> create(modelClass: Class<T>): T {
        return AutopilotViewModel(SettingsStore(context.applicationContext)) as T
    }
}
