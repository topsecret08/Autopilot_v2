package com.autopilot.app.data

import org.json.JSONArray
import org.json.JSONObject

/** Состояние контроллера, как его отдаёт GET /api/state. */
data class ControllerState(
    val cube: Double,
    val column: Double,
    val power: Double,
    val running: Boolean,
    val paused: Boolean,
    val safetyOk: Boolean,
    val estop: Boolean,
    val heads: Double,
    val body: Double,
    val tails: Double,
    val mode: String,
    val elapsedSec: Int,
    /** Живая крепость в струе, % (0 — нет данных/не перегонный режим). */
    val abvStream: Double = 0.0,
    /** Разгон: второй ТЭН и повышенная мощность до порога по кубу или колонне. */
    val boostActive: Boolean = false,
    val boostPower: Double = 0.0,
    val boostStopCube: Double = 0.0,
    val boostStopCol: Double = 0.0,
    /** «Конец работы»: идёт выдержка охлаждения, осталось секунд. */
    val finishActive: Boolean = false,
    val finishLeftSec: Int = 0,
    /** Сторож резкого роста температуры колонны: охлаждение включено. */
    val coolGuard: Boolean = false,
    /** Скорость роста температуры куба, °C/мин (по реальному интервалу 1-Wire). */
    val cubeSlope: Double = 0.0,
    val cubeRising: Boolean = false,
    /** Отбор по весам: мл/мин и собрано мл. */
    val rateMlMin: Double = 0.0,
    val collectedMl: Double = 0.0,
)

data class ControllerHealth(val version: String, val uptimeSec: Long)

/** capability-контракт /api/storage/status: кто владеет данными и доступна ли bulk-передача. */
data class StorageCapabilities(
    val owner: String,
    val migrated: Boolean,
    val bulkAvailable: Boolean,
    val dataService: String,
    val transport: String,
    val status: String,
    val reason: String,
    val baseUrl: String,
    val authRequired: Boolean,
    val hmiCanControl: Boolean,
)

/** Процесс из истории (/api/history/processes). Времена в миллисекундах от старта контроллера. */
data class ProcessRecord(
    val id: Long,
    val type: Int,
    val startedMs: Long,
    val endedMs: Long,
    val durationSec: Double,
    val headsMl: Double,
    val bodyMl: Double,
    val tailsMl: Double,
    val rating: Int,
    val recipeId: String,
)

/** Состояние ИИ (/api/ai/status). NaN, если контроллер не прислал значение. */
data class AiStatus(
    val dbReady: Boolean,
    val anomalyError: Double,
    val anomalyThreshold: Double,
    val isAnomaly: Boolean,
    val anomalySamples: Long,
    val actionAccuracy: Double,
    val cacheHitRate: Double,
)

/** Рецепт в списке (/api/recipes). */
data class RecipeSummary(
    val id: String,
    val name: String,
    val category: String,
    val description: String,
    val abv: Double? = null,
    val ibu: Double? = null,
)

/** Полный рецепт (/api/recipe?id=...): ингредиенты, параметры и шаги в Markdown. */
data class RecipeDetail(
    val id: String,
    val name: String,
    val category: String,
    val description: String,
    val ingredients: String,
    val stepsMd: String,
    val og: Double? = null,
    val fg: Double? = null,
    val abv: Double? = null,
    val ibu: Double? = null,
    val srm: Double? = null,
    val mashTemp: Double? = null,
    val mashMin: Double? = null,
)

/** Статья справки (/api/help?id=...): Markdown из APK или с контроллера. */
data class HelpArticle(val id: String, val title: String, val contentMd: String)

/** Датчик DS18B20 (/api/diag/sensors). */
data class SensorReading(
    val idx: Int,
    val address: String,
    val temp: Double,
    val noiseRms: Double,
    val ageMs: Long,
)

/** Задача watchdog (/api/diag/watchdog). */
data class WatchdogTask(
    val name: String,
    val timeoutMs: Long,
    val ageMs: Long,
    val maxStaleMs: Long,
    val restarts: Int,
    val enabled: Boolean,
    val critical: Boolean,
)

/** Тумблер меню контроллера. key совпадает с nvs_key в menu_tree.c. */
data class ToggleSetting(val key: String, val title: String, val value: Boolean, val editable: Boolean)

class ControllerException(message: String) : Exception(message)

/** Режимы контроллера: идентификатор для API и подпись для экрана. */
enum class ProcessMode(val id: String, val title: String) {
    DISTILL("distill", "Дистилляция"),
    RECTIFY("rectify", "Ректификация"),
    BEER("beer", "Пивоварение"),
    PVK("pvk", "ПВК"),
    NBK("nbk", "НБК"),
    VACUUM("vacuum", "Вакуумная перегонка"),
    DOUBLE("double", "Двойная перегонка"),
    GABRIEL("gabriel", "Гэбриэл"),
    FERMENT("ferment", "Брожение"),
}

/** NTC-каналы на ADS1115 #3/#4: null в celsius — канал не отвечает. */
data class NtcState(
    val channels: Int,
    val devices: Int,
    val celsius: List<Double?>,
    val present: List<Boolean>,
)

/**
 * Один интерфейс для живого контроллера и демо-режима.
 * Общие JSON-методы дают доступ ко всем настройкам контроллера без отдельного кода на каждое поле.
 */
interface ControllerApi {
    suspend fun state(): ControllerState
    suspend fun health(): ControllerHealth
    suspend fun storageStatus(): StorageCapabilities
    suspend fun start(mode: String = "")
    suspend fun stop()
    suspend fun pause()
    /** Снять паузу после восстановления сессии или потери датчика. */
    suspend fun resume()
    /** null — автоматический режим мощности, иначе ручная мощность в процентах. */
    suspend fun setPower(percent: Double?)
    /** Разгон: action = "start" или "stop". */
    suspend fun boost(action: String): JSONObject
    /** «Конец работы»: стоп, журнал в новый файл, охлаждение и насос флегмы 3 минуты. */
    suspend fun finishWork(): JSONObject
    suspend fun resetSafety()
    /** NTC-каналы; пустое состояние, если прошивка не поддерживает. */
    suspend fun ntc(): NtcState = NtcState(0, 0, emptyList(), emptyList())
    suspend fun getJson(path: String): JSONObject
    suspend fun getArray(path: String): JSONArray
    suspend fun postJson(path: String, body: JSONObject): JSONObject
}
