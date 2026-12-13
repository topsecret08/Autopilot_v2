package com.autopilot.app.data

import org.json.JSONArray
import org.json.JSONObject
import kotlin.math.max
import kotlin.math.min

/**
 * Демо-режим: имитирует процесс, когда контроллер не подключён.
 * Ничего не отправляет по сети: состояние и настройки хранятся в памяти приложения.
 */
class DemoController(
    private val clock: () -> Long = { System.currentTimeMillis() },
) : ControllerApi {

    private var accumulatedMs = 0L
    private var runStartMs: Long? = null
    /** Пауза действует до остановки процесса, как и на контроллере. */
    private var pausedAtMs: Long? = null
    private var safetyOk = true
    private var mode = ProcessMode.DISTILL.id
    private var manualPower: Double? = null
    /** Разгон: включён до остановки по порогу или вручную. */
    private var boostActive = false
    private var boostPower = BOOST_POWER
    private var boostStopCube = BOOST_STOP_CUBE
    private var boostStopCol = BOOST_STOP_COL
    /** Конец работы: выдержка охлаждения до этой метки времени. */
    private var finishEndMs: Long? = null
    private val startedAtMs = clock()

    private val documents: MutableMap<String, JSONObject> = mutableMapOf(
        PATH_CONFIG to JSONObject(mapOf(
            "ctrl_mode" to 0, "hys" to 1.0, "out_dev" to 0, "rate_mlmin" to 60,
            "flow_mlmin" to 60, "steps_per_ml" to 1120, "regulator" to 0,
            "reg_gpio" to -1, "reg_freq" to 5000, "reg_resolution" to 10, "reg_inverted" to 0,
        )),
        PATH_CONTROL to JSONObject(mapOf(
            "ctrl_mode" to 0, "hys" to 1.0, "rate_mlmin" to 60, "flow_mlmin" to 60,
        )),
        PATH_HARDWARE to JSONObject(mapOf(
            "demo" to true, "cube_role" to 0, "column_role" to 1, "pressure" to false,
        )),
    )

    /** Время работы: во время паузы не растёт. */
    private fun elapsedMs(now: Long = clock()): Long {
        val start = runStartMs ?: return accumulatedMs
        val effectiveEnd = pausedAtMs ?: now
        return accumulatedMs + (effectiveEnd - start).coerceAtLeast(0L)
    }

    override suspend fun state(): ControllerState {
        val running = runStartMs != null
        val t = elapsedMs() / 1000.0
        val cube = if (running) AMBIENT_C + min(t * CUBE_RATE_PER_SEC, CUBE_MAX_C - AMBIENT_C) else AMBIENT_C
        val column = if (running) max(AMBIENT_C, min(cube - COLUMN_OFFSET_C, COLUMN_MAX_C)) else AMBIENT_C
        val power = when {
            !running -> 0.0
            boostActive -> boostPower
            manualPower != null -> manualPower!!
            else -> DEMO_AUTO_POWER_PERCENT
        }
        val finishLeft = finishEndMs?.let { (((it - clock()).coerceAtLeast(0L)) / 1000L).toInt() } ?: 0
        if (finishEndMs != null && finishLeft <= 0) finishEndMs = null
        return ControllerState(
            cube = cube,
            column = column,
            power = power,
            running = running,
            paused = running && pausedAtMs != null,
            safetyOk = safetyOk,
            estop = false,
            heads = if (running) min(t * HEADS_RATE_PER_SEC, HEADS_MAX_ML) else 0.0,
            body = if (running && t > BODY_START_SEC) min((t - BODY_START_SEC) * BODY_RATE_PER_SEC, BODY_MAX_ML) else 0.0,
            tails = 0.0,
            mode = mode,
            elapsedSec = t.toInt(),
            boostActive = running && boostActive,
            boostPower = boostPower,
            boostStopCube = boostStopCube,
            boostStopCol = boostStopCol,
            finishActive = finishLeft > 0,
            finishLeftSec = finishLeft,
            cubeRising = running && cube > AMBIENT_C + 5.0,
            cubeSlope = if (running) CUBE_RATE_PER_SEC * 60.0 else 0.0,
        )
    }

    override suspend fun health(): ControllerHealth =
        ControllerHealth(version = "демо", uptimeSec = (clock() - startedAtMs) / 1000)

    override suspend fun ntc(): NtcState {
        val running = runStartMs != null
        val t = elapsedMs() / 1000.0
        val cube = if (running) AMBIENT_C + min(t * CUBE_RATE_PER_SEC, CUBE_MAX_C - AMBIENT_C) else AMBIENT_C
        val values = (0 until 8).map { index ->
            when (index) {
                0 -> cube
                1 -> max(AMBIENT_C, cube - COLUMN_OFFSET_C)
                2 -> AMBIENT_C + 1.5
                3 -> AMBIENT_C + 0.8
                else -> null
            }
        }
        return NtcState(8, 2, values, List(8) { it < 4 })
    }

    override suspend fun storageStatus(): StorageCapabilities = StorageCapabilities(
        owner = "hmi_tf",
        migrated = true,
        bulkAvailable = true,
        dataService = "available",
        transport = "wifi",
        status = "available",
        reason = "",
        baseUrl = "",
        authRequired = false,
        hmiCanControl = true,
    )

    override suspend fun start(mode: String) {
        if (!safetyOk) throw ControllerException("авария: сначала сбросьте аварию")
        if (runStartMs != null) return
        if (mode.isNotBlank()) {
            val known = ProcessMode.entries.firstOrNull { it.id == mode }
                ?: throw ControllerException("неизвестный режим: $mode")
            this.mode = known.id
        }
        runStartMs = clock()
        pausedAtMs = null
    }

    override suspend fun stop() {
        accumulatedMs = elapsedMs()
        runStartMs = null
        pausedAtMs = null
        boostActive = false
    }

    override suspend fun pause() {
        if (runStartMs == null) throw ControllerException("процесс не запущен")
        if (pausedAtMs == null) pausedAtMs = clock()
    }

    override suspend fun resume() {
        if (runStartMs == null) throw ControllerException("процесс не запущен")
        val paused = pausedAtMs ?: return
        accumulatedMs = elapsedMs(paused)
        runStartMs = clock()
        pausedAtMs = null
    }

    override suspend fun setPower(percent: Double?) {
        if (percent == null) {
            manualPower = null
            return
        }
        if (runStartMs == null) throw ControllerException("процесс не запущен")
        if (!percent.isFinite() || percent < 0.0 || percent > 100.0) {
            throw ControllerException("мощность должна быть от 0 до 100 %")
        }
        manualPower = percent
    }

    override suspend fun boost(action: String): JSONObject {
        when (action) {
            "start" -> {
                if (runStartMs == null) throw ControllerException("разгон: сначала запустите процесс")
                if (!safetyOk) throw ControllerException("авария: сначала сбросьте аварию")
                boostActive = true
            }
            "stop" -> boostActive = false
            "set" -> Unit
            else -> throw ControllerException("неизвестное действие разгона: $action")
        }
        return boostJson()
    }

    override suspend fun finishWork(): JSONObject {
        stop()
        finishEndMs = clock() + FINISH_COOL_SEC * 1000L
        return JSONObject()
            .put("ok", true)
            .put("cool_s", FINISH_COOL_SEC)
            .put("log_saved", false)
            .put("log_path", "")
            .put("log_lines", 0)
    }

    private fun boostJson(): JSONObject = JSONObject()
        .put("boost", boostActive)
        .put("power", boostPower)
        .put("stop_cube_c", boostStopCube)
        .put("stop_column_c", boostStopCol)
        .put("reason", "")

    override suspend fun resetSafety() {
        if (runStartMs != null) throw ControllerException("сначала остановите процесс")
        safetyOk = true
    }

    override suspend fun getJson(path: String): JSONObject =
        JSONObject(documents[path]?.toString() ?: throw ControllerException("демо: нет данных для $path"))

    override suspend fun getArray(path: String): JSONArray {
        if (path == PATH_EVENTS) {
            return JSONArray().put(JSONObject().put("ts_ms", 0).put("type", 2).put("name", "INFO").put("msg", "Демо-режим"))
        }
        if (path == "/api/menu/toggles") {
            return JSONArray().put(JSONObject().put("key", "auto92").put("title", "Авто-92+").put("value", 0).put("role", 2).put("editable", true))
        }
        throw ControllerException("демо: нет массива для $path")
    }

    override suspend fun postJson(path: String, body: JSONObject): JSONObject {
        if (path == "/api/menu/toggle") return JSONObject().put("ok", true)
        if (path == PATH_BOOST) {
            boostPower = body.optDouble("power", boostPower)
            boostStopCube = body.optDouble("stop_cube_c", boostStopCube)
            boostStopCol = body.optDouble("stop_column_c", boostStopCol)
            return boost(body.optString("action", "set"))
        }
        val doc = documents[path] ?: throw ControllerException("демо: запись в $path не поддерживается")
        val keys = body.keys()
        while (keys.hasNext()) {
            val key = keys.next()
            doc.put(key, body.get(key))
        }
        return JSONObject().put("status", "ok")
    }

    /** Имитация аварии для демонстрации: останавливает процесс и блокирует запуск. */
    suspend fun triggerAlarm() {
        stop()
        safetyOk = false
    }

    companion object {
        const val PATH_CONFIG = "/api/config"
        const val PATH_CONTROL = "/api/control"
        const val PATH_HARDWARE = "/api/hardware"
        const val PATH_EVENTS = "/api/events"
        const val PATH_BOOST = "/api/boost"

        const val AMBIENT_C = 21.0
        const val CUBE_MAX_C = 96.0
        const val CUBE_RATE_PER_SEC = 0.3
        const val COLUMN_OFFSET_C = 18.0
        const val COLUMN_MAX_C = 80.0
        const val DEMO_AUTO_POWER_PERCENT = 40.0
        const val BOOST_POWER = 85.0
        const val BOOST_STOP_CUBE = 70.0
        const val BOOST_STOP_COL = 80.0
        const val FINISH_COOL_SEC = 180
        const val HEADS_RATE_PER_SEC = 0.2
        const val HEADS_MAX_ML = 120.0
        const val BODY_START_SEC = 300.0
        const val BODY_RATE_PER_SEC = 0.8
        const val BODY_MAX_ML = 1500.0
    }
}
