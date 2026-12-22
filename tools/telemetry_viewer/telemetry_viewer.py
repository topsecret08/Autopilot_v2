"""Autopilot desktop telemetry monitor and CSV analyzer."""
from __future__ import annotations

import csv
import json
import math
import queue
import sys
import threading
import time
from collections import defaultdict, deque
from datetime import datetime
from pathlib import Path
from typing import Any

import numpy as np
import pyqtgraph as pg
from PySide6.QtCore import Qt, QUrl, QTimer
from PySide6.QtNetwork import QAbstractSocket
from PySide6.QtWebSockets import QWebSocket
from PySide6.QtWidgets import (
    QApplication,
    QCheckBox,
    QComboBox,
    QFileDialog,
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QListWidget,
    QListWidgetItem,
    QMainWindow,
    QMessageBox,
    QPushButton,
    QPlainTextEdit,
    QScrollArea,
    QSizePolicy,
    QSplitter,
    QVBoxLayout,
    QWidget,
)

from telemetry_core import (
    ARRAY_COLUMNS,
    CSV_FIELDS,
    DEFAULT_SIGNALS,
    SIGNAL_INFO,
    UNIT_ORDER,
    analyse_history,
    flatten_frame,
    read_history_csv,
)

MAX_LIVE_SECONDS = 24 * 60 * 60
MAX_RECORDER_QUEUE = 4096


class WheelZoomViewBox(pg.ViewBox):
    """Rectangle zoom + right-button pan; wheel modifiers select X/Y axes."""

    def __init__(self) -> None:
        super().__init__()
        self.setMouseMode(pg.ViewBox.RectMode)
        self.setMouseEnabled(x=True, y=True)
        self.setMenuEnabled(False)
        self.setAspectLocked(False)
        self.secondary_view_box: pg.ViewBox | None = None

    def wheelEvent(self, event: Any, axis: Any = None) -> None:
        modifiers = event.modifiers()
        axis_only = (
            modifiers & Qt.KeyboardModifier.ControlModifier
            or modifiers & Qt.KeyboardModifier.ShiftModifier
        )
        if not axis_only:
            super().wheelEvent(event, axis=axis)
            return

        if hasattr(event, "angleDelta"):
            delta = event.angleDelta().y()
        else:
            delta = event.delta()
        if not delta:
            event.ignore()
            return
        factor = 0.88 if delta > 0 else 1.0 / 0.88
        has_control = bool(modifiers & Qt.KeyboardModifier.ControlModifier)
        has_shift = bool(modifiers & Qt.KeyboardModifier.ShiftModifier)
        if has_control and has_shift and self.secondary_view_box is not None:
            if hasattr(event, "scenePos"):
                peer_center = self.secondary_view_box.mapSceneToView(event.scenePos())
            else:
                peer_center = self.secondary_view_box.mapToView(event.pos())
            self.secondary_view_box.scaleBy((1.0, factor), center=peer_center)
        else:
            scale = (factor, 1.0) if has_control else (1.0, factor)
            if hasattr(event, "scenePos"):
                center = self.mapSceneToView(event.scenePos())
            else:
                center = self.mapToView(event.pos())
            self.scaleBy(scale, center=center)
        event.accept()


class CsvRecorder:
    """Bounded queue + background writer; file I/O never runs on ESP32."""

    def __init__(self, path: str) -> None:
        self.path = path
        self.items: queue.Queue[dict[str, Any] | None] = queue.Queue(
            maxsize=MAX_RECORDER_QUEUE
        )
        self.dropped = 0
        self.error: str | None = None
        self._closed = False
        self.thread = threading.Thread(
            target=self._run, name="autopilot-csv-writer", daemon=True
        )
        self.thread.start()

    def append(self, row: dict[str, Any]) -> None:
        if self._closed or self.error:
            return
        try:
            self.items.put_nowait(row)
        except queue.Full:
            self.dropped += 1

    def close(self) -> None:
        if self._closed:
            return
        self._closed = True
        try:
            self.items.put(None, timeout=2.0)
        except queue.Full:
            # Drain a single oldest queued frame to guarantee the stop marker.
            try:
                self.items.get_nowait()
            except queue.Empty:
                pass
            self.items.put_nowait(None)
            self.dropped += 1
        self.thread.join(timeout=10.0)
        if self.thread.is_alive():
            self.error = self.error or "CSV writer did not stop within 10 seconds."

    def _run(self) -> None:
        try:
            with open(self.path, "w", encoding="utf-8-sig", newline="") as stream:
                writer = csv.DictWriter(
                    stream, fieldnames=CSV_FIELDS, extrasaction="ignore"
                )
                writer.writeheader()
                written = 0
                while True:
                    row = self.items.get()
                    if row is None:
                        break
                    writer.writerow(row)
                    written += 1
                    if written % 10 == 0:
                        stream.flush()
                stream.flush()
        except Exception as exc:  # surfaced in the GUI status line
            self.error = str(exc)


class TelemetryWindow(QMainWindow):
    def __init__(self) -> None:
        super().__init__()
        self.setWindowTitle("Autopilot Telemetry Studio")
        self.resize(1500, 920)

        self.socket = QWebSocket()
        self.socket.connected.connect(self._on_connected)
        self.socket.disconnected.connect(self._on_disconnected)
        self.socket.textMessageReceived.connect(self._on_message)
        self.socket.errorOccurred.connect(self._on_socket_error)

        self.recorder: CsvRecorder | None = None
        self.live_times: deque[float] = deque(maxlen=MAX_LIVE_SECONDS)
        self.live_series: dict[str, deque[float]] = {
            key: deque(maxlen=MAX_LIVE_SECONDS) for key in SIGNAL_INFO
        }
        self.live_frames = 0
        self.source = "live"
        self.history: dict[str, Any] | None = None
        self.available_keys: set[str] = set()
        self.selected_keys: list[str] = []
        self._signal_choices_initialized = False
        self._file_range_pending = False
        self.plot_widgets: list[pg.PlotWidget] = []
        self.plot_curves: dict[str, Any] = {}
        self.secondary_view_boxes: list[pg.ViewBox] = []
        self.last_frame: dict[str, Any] = {}
        self.last_update_epoch = 0.0

        self._build_ui()
        self.refresh_timer = QTimer(self)
        self.refresh_timer.setInterval(1000)
        self.refresh_timer.timeout.connect(self._refresh_plots)
        self.refresh_timer.start()

    def _build_ui(self) -> None:
        central = QWidget(self)
        root = QVBoxLayout(central)
        root.setContentsMargins(10, 10, 10, 10)
        root.setSpacing(8)

        toolbar = QHBoxLayout()
        self.url_input = QLineEdit("ws://autopilot.local/ws/telemetry")
        self.url_input.setMinimumWidth(360)
        self.connect_button = QPushButton("Подключить")
        self.connect_button.clicked.connect(self._toggle_connection)
        self.record_button = QPushButton("Запись CSV")
        self.record_button.clicked.connect(self._toggle_recording)
        self.open_button = QPushButton("Открыть CSV")
        self.open_button.clicked.connect(self._open_csv)
        self.analyse_button = QPushButton("Анализ")
        self.analyse_button.clicked.connect(self._analyse_current)
        self.reset_button = QPushButton("Сброс масштаба")
        self.reset_button.clicked.connect(self._reset_zoom)
        toolbar.addWidget(QLabel("WebSocket:"))
        toolbar.addWidget(self.url_input, 1)
        toolbar.addWidget(self.connect_button)
        toolbar.addWidget(self.record_button)
        toolbar.addWidget(self.open_button)
        toolbar.addWidget(self.analyse_button)
        toolbar.addWidget(self.reset_button)
        root.addLayout(toolbar)

        controls = QHBoxLayout()
        self.window_combo = QComboBox()
        self.window_combo.addItem("15 минут", 15 * 60)
        self.window_combo.addItem("1 час", 60 * 60)
        self.window_combo.addItem("6 часов", 6 * 60 * 60)
        self.window_combo.addItem("12 часов", 12 * 60 * 60)
        self.window_combo.addItem("24 часа", 24 * 60 * 60)
        self.window_combo.addItem("Весь файл", None)
        self.window_combo.setCurrentIndex(4)
        self.window_combo.currentIndexChanged.connect(self._window_changed)
        self.follow_check = QCheckBox("Следить за концом")
        self.follow_check.setChecked(True)
        self.follow_check.stateChanged.connect(self._refresh_plots)
        controls.addWidget(QLabel("Окно времени:"))
        controls.addWidget(self.window_combo)
        controls.addSpacing(14)
        controls.addWidget(self.follow_check)
        controls.addStretch(1)
        self.status_label = QLabel("Не подключено")
        self.status_label.setTextInteractionFlags(
            Qt.TextInteractionFlag.TextSelectableByMouse
        )
        controls.addWidget(self.status_label)
        root.addLayout(controls)

        splitter = QSplitter(Qt.Orientation.Horizontal)
        left = QWidget()
        left_layout = QVBoxLayout(left)
        left_layout.setContentsMargins(0, 0, 8, 0)
        left_layout.addWidget(QLabel("Каналы для отображения"))
        self.signal_list = QListWidget()
        self.signal_list.setMinimumWidth(260)
        self.signal_list.setMaximumWidth(360)
        self.signal_list.itemChanged.connect(self._selection_changed)
        left_layout.addWidget(self.signal_list, 2)

        left_layout.addWidget(QLabel("Анализ файла / качество записи"))
        self.report = QPlainTextEdit()
        self.report.setReadOnly(True)
        self.report.setPlaceholderText(
            "Откройте CSV и нажмите «Анализ». Здесь появятся статистика и замечания."
        )
        self.report.setMinimumHeight(190)
        left_layout.addWidget(self.report, 1)

        chart_panel = QWidget()
        chart_layout = QVBoxLayout(chart_panel)
        chart_layout.setContentsMargins(0, 0, 0, 0)
        self.chart_scroll = QScrollArea()
        self.chart_scroll.setWidgetResizable(True)
        self.chart_host = QWidget()
        self.chart_layout = QVBoxLayout(self.chart_host)
        self.chart_layout.setContentsMargins(4, 4, 4, 4)
        self.chart_layout.setSpacing(10)
        self.chart_layout.addStretch(1)
        self.chart_scroll.setWidget(self.chart_host)
        chart_layout.addWidget(self.chart_scroll)
        splitter.addWidget(left)
        splitter.addWidget(chart_panel)
        splitter.setStretchFactor(0, 0)
        splitter.setStretchFactor(1, 1)
        splitter.setSizes([300, 1150])
        root.addWidget(splitter, 1)

        help_line = QLabel(
            "ЛКМ — выделить область X/Y · ПКМ — перемещение · "
            "колёсико — X+Y · Ctrl+колёсико — X · Shift+колёсико — Y · "
            "Ctrl+Shift+колёсико — Y правой оси мощности"
        )
        help_line.setWordWrap(True)
        root.addWidget(help_line)
        self.setCentralWidget(central)
        self._update_signal_choices(set(), select_defaults=False)

    def _toggle_connection(self) -> None:
        if self.socket.state() == QAbstractSocket.SocketState.ConnectedState:
            self.socket.close()
            return
        raw_url = self.url_input.text().strip()
        url = QUrl(raw_url)
        if url.scheme() not in ("ws", "wss") or not url.host():
            QMessageBox.warning(
                self, "Адрес WebSocket", "Укажите адрес вида ws://autopilot.local/ws/telemetry"
            )
            return
        if not url.path() or url.path() == "/":
            url.setPath("/ws/telemetry")
        self.url_input.setEnabled(False)
        self.connect_button.setEnabled(False)
        self.status_label.setText("Подключение…")
        self.socket.open(url)

    def _on_connected(self) -> None:
        self.url_input.setEnabled(False)
        self.connect_button.setEnabled(True)
        self.connect_button.setText("Отключить")
        self.source = "live"
        self.history = None
        self.report.setPlainText("Live-поток подключён. CSV можно записывать на диск ПК.")
        self.socket.sendTextMessage("get")

    def _on_disconnected(self) -> None:
        self.url_input.setEnabled(True)
        self.connect_button.setEnabled(True)
        self.connect_button.setText("Подключить")
        suffix = ""
        if self.recorder:
            suffix = " · запись CSV продолжается до её остановки"
        self.status_label.setText("Соединение закрыто" + suffix)

    def _on_socket_error(self, _error: Any) -> None:
        self.status_label.setText("Ошибка WebSocket: " + self.socket.errorString())
        self.url_input.setEnabled(True)
        self.connect_button.setEnabled(True)
        self.connect_button.setText("Подключить")

    def _on_message(self, message: str) -> None:
        try:
            frame = json.loads(message)
        except json.JSONDecodeError:
            return
        if not isinstance(frame, dict):
            return

        epoch = time.time()
        row = flatten_frame(frame, epoch)
        self.last_frame = frame
        self.last_update_epoch = epoch
        self.live_frames += 1
        self.live_times.append(epoch)

        for key, values in self.live_series.items():
            value = row.get(key)
            try:
                numeric = float(value)
                if not math.isfinite(numeric):
                    numeric = float("nan")
            except (TypeError, ValueError):
                numeric = float("nan")
            values.append(numeric)

        newly_seen = {
            key for key, values in self.live_series.items()
            if values and any(
                math.isfinite(values[-offset])
                for offset in range(1, min(3, len(values)) + 1)
            )
        }
        self.available_keys.update(newly_seen)
        if self.source == "live":
            self._update_signal_choices(self.available_keys, select_defaults=True)
        if self.recorder:
            self.recorder.append(row)
        self.status_label.setText(
            f"Поток: {self.live_frames:,} кадров · "
            f"{datetime.now().strftime('%H:%M:%S')}".replace(",", " ")
        )

    def _toggle_recording(self) -> None:
        if self.recorder:
            self._stop_recording()
            return
        if self.socket.state() != QAbstractSocket.SocketState.ConnectedState:
            QMessageBox.information(
                self, "Запись CSV", "Сначала подключитесь к контроллеру."
            )
            return
        default_name = "Autopilot_" + datetime.now().strftime("%Y%m%d_%H%M%S") + ".csv"
        path, _ = QFileDialog.getSaveFileName(
            self, "Сохранить телеметрию", default_name, "CSV (*.csv)"
        )
        if not path:
            return
        if not path.lower().endswith(".csv"):
            path += ".csv"
        try:
            self.recorder = CsvRecorder(path)
        except OSError as exc:
            QMessageBox.critical(self, "Не удалось создать CSV", str(exc))
            self.recorder = None
            return
        self.record_button.setText("Остановить запись")
        self.status_label.setText("Запись: " + path)

    def _stop_recording(self) -> None:
        recorder = self.recorder
        if not recorder:
            return
        self.recorder = None
        recorder.close()
        self.record_button.setText("Запись CSV")
        if recorder.error:
            QMessageBox.warning(self, "Ошибка CSV", recorder.error)
        self.status_label.setText(
            f"Запись остановлена · потеряно кадров из-за переполнения очереди: {recorder.dropped}"
        )

    def _open_csv(self) -> None:
        path, _ = QFileDialog.getOpenFileName(
            self, "Открыть историю телеметрии", "", "CSV (*.csv);;Все файлы (*)"
        )
        if not path:
            return
        try:
            loaded = read_history_csv(path)
        except (OSError, UnicodeError, csv.Error, ValueError) as exc:
            QMessageBox.critical(self, "Не удалось прочитать CSV", str(exc))
            return
        self.history = loaded
        self.source = "file"
        self._file_range_pending = True
        self._signal_choices_initialized = False
        available = {
            key for key, values in loaded["series"].items()
            if any(math.isfinite(value) for value in values)
        }
        self.available_keys = available
        self._update_signal_choices(available, select_defaults=True)
        self.report.setPlainText("\n".join(analyse_history(loaded)))
        self.status_label.setText(
            f"Файл: {Path(path).name} · {loaded['rows']} строк"
        )
        self.follow_check.setChecked(False)
        self._refresh_plots()

    def _analyse_current(self) -> None:
        if self.source == "file" and self.history:
            self.report.setPlainText("\n".join(analyse_history(self.history)))
            return
        if not self.live_times:
            self.report.setPlainText("Пока нет данных для анализа.")
            return
        history = {
            "times": list(self.live_times),
            "series": {key: list(values) for key, values in self.live_series.items()},
        }
        self.report.setPlainText("\n".join(analyse_history(history)))

    def _update_signal_choices(
        self, available: set[str], select_defaults: bool
    ) -> None:
        current = set(self.selected_keys) & available
        if not available:
            return
        existing = {
            self.signal_list.item(index).data(Qt.ItemDataRole.UserRole)
            for index in range(self.signal_list.count())
        }
        if existing == available:
            return
        self.signal_list.blockSignals(True)
        self.signal_list.clear()
        ordered = [key for key in SIGNAL_INFO if key in available]
        for key in ordered:
            label, unit = SIGNAL_INFO[key]
            item = QListWidgetItem(f"{label}  [{unit}]")
            item.setData(Qt.ItemDataRole.UserRole, key)
            item.setFlags(item.flags() | Qt.ItemFlag.ItemIsUserCheckable)
            if key in current:
                checked = True
            elif (select_defaults and not self._signal_choices_initialized
                  and not current and key in DEFAULT_SIGNALS):
                checked = True
            else:
                checked = False
            item.setCheckState(
                Qt.CheckState.Checked if checked else Qt.CheckState.Unchecked
            )
            self.signal_list.addItem(item)
        self.signal_list.blockSignals(False)
        self._signal_choices_initialized = True
        self._selection_changed()

    def _selection_changed(self, *_args: Any) -> None:
        if self.source == "file":
            self._file_range_pending = True
        self.selected_keys = []
        for index in range(self.signal_list.count()):
            item = self.signal_list.item(index)
            if item.checkState() == Qt.CheckState.Checked:
                key = item.data(Qt.ItemDataRole.UserRole)
                if key:
                    self.selected_keys.append(key)
        self._rebuild_plots()

    def _clear_chart_layout(self) -> None:
        self.plot_widgets.clear()
        self.plot_curves.clear()
        self.secondary_view_boxes.clear()
        while self.chart_layout.count():
            item = self.chart_layout.takeAt(0)
            widget = item.widget()
            if widget:
                widget.deleteLater()
        self.chart_layout.addStretch(1)

    def _new_plot(
        self, first_plot: pg.PlotWidget | None, left_unit: str
    ) -> tuple[pg.PlotWidget, WheelZoomViewBox, pg.PlotWidget]:
        view_box = WheelZoomViewBox()
        plot = pg.PlotWidget(
            viewBox=view_box,
            axisItems={"bottom": pg.DateAxisItem(orientation="bottom")},
        )
        plot.setMinimumHeight(220)
        plot.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        plot.showGrid(x=True, y=True, alpha=0.25)
        plot.setLabel("left", units=left_unit)
        plot.setLabel("bottom", "Время")
        plot.addLegend(offset=(8, 6))
        plot.setMenuEnabled(False)
        plot.getPlotItem().setClipToView(True)
        plot.getPlotItem().setDownsampling(auto=True, mode="peak")
        if first_plot:
            plot.getPlotItem().setXLink(first_plot.getPlotItem())
        else:
            first_plot = plot
        self.plot_widgets.append(plot)
        self.chart_layout.insertWidget(self.chart_layout.count() - 1, plot)
        return plot, view_box, first_plot

    def _add_dual_axis_plot(
        self,
        temperature_keys: list[str],
        power_keys: list[str],
        curve_index: int,
        first_plot: pg.PlotWidget | None,
    ) -> tuple[pg.PlotWidget, int]:
        plot, main_view, first_plot = self._new_plot(first_plot, "°C")
        plot.setTitle("Температуры и мощность")
        plot.getPlotItem().showAxis("right")
        right_axis = plot.getPlotItem().getAxis("right")
        right_axis.setLabel("Мощность", units="%")

        power_view = pg.ViewBox()
        power_view.setMouseEnabled(x=False, y=False)
        power_view.setMenuEnabled(False)
        power_view.setZValue(-10000)
        plot.getPlotItem().scene().addItem(power_view)
        right_axis.linkToView(power_view)
        power_view.setXLink(main_view)
        main_view.secondary_view_box = power_view
        self.secondary_view_boxes.append(power_view)

        def sync_power_view() -> None:
            power_view.setGeometry(main_view.sceneBoundingRect())
            power_view.linkedViewChanged(main_view, power_view.XAxis)

        main_view.sigResized.connect(sync_power_view)
        sync_power_view()
        power_view.enableAutoRange(axis=pg.ViewBox.YAxis, enable=True)

        hues = max(12, len(self.selected_keys))
        legend = plot.getPlotItem().legend
        for key in temperature_keys:
            label, _unit = SIGNAL_INFO[key]
            pen = pg.mkPen(pg.intColor(curve_index, hues=hues), width=1.6)
            self.plot_curves[key] = plot.plot([], [], pen=pen, name=label)
            curve_index += 1
        for key in power_keys:
            label, _unit = SIGNAL_INFO[key]
            pen = pg.mkPen(pg.intColor(curve_index, hues=hues), width=1.6)
            curve = pg.PlotCurveItem(pen=pen)
            power_view.addItem(curve)
            self.plot_curves[key] = curve
            if legend:
                legend.addItem(curve, label)
            curve_index += 1
        return plot, curve_index

    def _rebuild_plots(self) -> None:
        self._clear_chart_layout()
        groups: dict[str, list[str]] = defaultdict(list)
        for key in self.selected_keys:
            info = SIGNAL_INFO.get(key)
            if info:
                groups[info[1]].append(key)

        curve_index = 0
        first_plot: pg.PlotWidget | None = None
        power_keys = [
            key for key in groups.get("%", [])
            if key in ("p", "p_auto", "boost_power")
        ]
        temperature_keys = groups.get("°C", [])
        if temperature_keys and power_keys:
            plot, curve_index = self._add_dual_axis_plot(
                temperature_keys, power_keys, curve_index, first_plot
            )
            first_plot = plot
            groups.pop("°C", None)
            groups["%"] = [
                key for key in groups.get("%", []) if key not in power_keys
            ]
            if not groups["%"]:
                groups.pop("%", None)

        ordered_units = [unit for unit in UNIT_ORDER if unit in groups]
        ordered_units.extend(unit for unit in groups if unit not in ordered_units)
        hues = max(12, len(self.selected_keys))
        for unit in ordered_units:
            plot, _view_box, first_plot = self._new_plot(first_plot, unit)
            for key in groups[unit]:
                label, _unit = SIGNAL_INFO[key]
                pen = pg.mkPen(pg.intColor(curve_index, hues=hues), width=1.6)
                self.plot_curves[key] = plot.plot([], [], pen=pen, name=label)
                curve_index += 1

        self._refresh_plots()

    def _active_data(self, key: str) -> tuple[np.ndarray, np.ndarray]:
        if self.source == "file" and self.history:
            times = self.history["times"]
            values = self.history["series"].get(key, [])
            return np.asarray(times, dtype=float), np.asarray(values, dtype=float)
        return (
            np.fromiter(self.live_times, dtype=float, count=len(self.live_times)),
            np.fromiter(self.live_series[key], dtype=float, count=len(self.live_series[key])),
        )

    def _window_changed(self, *_args: Any) -> None:
        if self.source == "file":
            self._file_range_pending = True
        self._refresh_plots()

    def _refresh_plots(self, *_args: Any) -> None:
        if not self.plot_curves:
            return
        latest = 0.0
        for key, curve in self.plot_curves.items():
            x, y = self._active_data(key)
            if x.size and y.size:
                count = min(x.size, y.size)
                x, y = x[-count:], y[-count:]
                curve.setData(x, y, connect="finite", skipFiniteCheck=True)
                latest = max(latest, float(x[-1]))

        if not self.plot_widgets:
            return
        if self.source == "live" and self.follow_check.isChecked() and latest > 0:
            seconds = self.window_combo.currentData()
            if seconds is None:
                seconds = MAX_LIVE_SECONDS
            self.plot_widgets[0].setXRange(
                max(0.0, latest - float(seconds)), latest, padding=0.01
            )
        elif self.source == "file" and self._file_range_pending:
            seconds = self.window_combo.currentData()
            if seconds is not None and latest > 0:
                earliest = min(
                    (float(x[0]) for key in self.plot_curves
                     for x, _y in [self._active_data(key)] if x.size),
                    default=latest - float(seconds),
                )
                self.plot_widgets[0].setXRange(
                    max(earliest, latest - float(seconds)), latest, padding=0.01
                )
            self._file_range_pending = False

    def _reset_zoom(self) -> None:
        for plot in self.plot_widgets:
            plot.getViewBox().autoRange()
        for view_box in self.secondary_view_boxes:
            view_box.autoRange()
        if self.source == "live":
            self.follow_check.setChecked(True)
            self._refresh_plots()

    def closeEvent(self, event: Any) -> None:
        if self.recorder:
            self._stop_recording()
        if self.socket.state() != QAbstractSocket.SocketState.UnconnectedState:
            self.socket.close()
        event.accept()


def main() -> int:
    pg.setConfigOptions(antialias=True, background="#101720", foreground="#dce6f2")
    app = QApplication(sys.argv)
    window = TelemetryWindow()
    window.show()
    return app.exec()


if __name__ == "__main__":
    raise SystemExit(main())
