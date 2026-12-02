#!/usr/bin/env python3
"""Live plot and labelled CSV recorder for the tracker's motion sensor.

Flash the tracker with MEASUREMENT_MODE 1 (Diva_GPS_Alarms_Tracker/config.h):
it then streams every MPU6050 sample (100 per second) as a CSV line over USB
and never sends alarms. Run

    pip3 install pyserial matplotlib
    python3 tools/sensor_lab.py --port /dev/cu.usbserial-0001

choose a scenario (door opening, dispensing, a kick, ...), press Start REC,
do it once, press Stop REC. Each recording is one CSV file in --outdir,
named after the time and the scenario. The recordings are what the alarm
detection is tuned from. Lines that aren't sensor samples (the status line,
boot messages) are skipped.
"""
import argparse
import csv
import math
import queue
import threading
import time
from collections import deque
from datetime import datetime
from pathlib import Path

import matplotlib.pyplot as plt
import serial
from matplotlib.animation import FuncAnimation
from matplotlib.widgets import Button, RadioButtons, TextBox

# The firmware's CSV columns (AntiTheftDetector.cpp)
COLS = ["ms", "ax_g", "ay_g", "az_g", "gx_dps", "gy_dps", "gz_dps",
        "accel_dev_g", "gyro_dev_dps", "accel_threshold_g", "gyro_threshold_dps",
        "suspicious", "state"]
SCENARIOS = [
    "Idle - motor off", "Idle - motor on", "Normal dispensing", "Door opening",
    "Door closing", "Pad refilling", "Normal combined use",
    "Simulated theft - gentle", "Simulated theft - strong",
    "Simulated theft - relocation", "Other / custom",
]
# AntiTheftState in AntiTheftDetector.h
STATES = {0: "INITIALIZING", 1: "CALIBRATING", 2: "MEASURING", 3: "ALARM_LATCHED", 4: "SENSOR_FAULT"}


def parse_line(raw):
    """One CSV sample as 11 floats + suspicious + state, or None."""
    text = raw.decode("utf-8", errors="ignore").strip()
    if not text or text.startswith("ms,"):
        return None
    try:
        fields = next(csv.reader([text]))
        if len(fields) != len(COLS):
            return None
        values = [float(x.strip()) for x in fields[:11]]
        suspicious, state = int(fields[11]), int(fields[12])
    except (ValueError, csv.Error, StopIteration):
        return None
    if not all(math.isfinite(x) for x in values) or suspicious not in (0, 1):
        return None
    return values + [suspicious, state]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", required=True, help="serial port, e.g. /dev/cu.usbserial-0001 or COM5")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--window", type=float, default=20, help="seconds shown in the plot")
    parser.add_argument("--outdir", default="sensor_recordings")
    args = parser.parse_args()
    outdir = Path(args.outdir).expanduser()
    outdir.mkdir(parents=True, exist_ok=True)

    samples = queue.Queue(10000)
    stop = threading.Event()
    reader_error = {"text": None}

    def read_serial():
        try:
            with serial.Serial(args.port, args.baud, timeout=0.2) as port:
                time.sleep(0.3)
                port.reset_input_buffer()
                while not stop.is_set():
                    raw = port.readline()
                    row = parse_line(raw) if raw else None
                    if row is None:
                        continue
                    try:
                        samples.put_nowait((time.time(), row))
                    except queue.Full:  # drop the oldest
                        try:
                            samples.get_nowait()
                            samples.put_nowait((time.time(), row))
                        except queue.Empty:
                            pass
        except Exception as error:  # shown in the window
            reader_error["text"] = str(error)

    reader = threading.Thread(target=read_serial, daemon=True)
    reader.start()

    buffers = {c: deque(maxlen=6000) for c in COLS}
    times = deque(maxlen=6000)
    first_ms, total, last_rx = None, 0, time.monotonic()
    rec = {"file": None, "writer": None, "path": None, "scenario": None, "count": 0}

    fig = plt.figure(figsize=(14, 10))
    fig.canvas.manager.set_window_title("Diva Sensor Lab")
    fig.suptitle(f"Diva Sensor Lab - {args.port} @ {args.baud} baud")
    ax1 = fig.add_axes([0.08, 0.69, 0.65, 0.20])
    ax2 = fig.add_axes([0.08, 0.42, 0.65, 0.20])
    ax3 = fig.add_axes([0.08, 0.14, 0.65, 0.20])

    def make_lines(ax, title, ylabel, labels):
        ax.set_title(title, loc="left", fontsize=10)
        ax.set_ylabel(ylabel)
        ax.grid(True, alpha=0.3)
        lines = [ax.plot([], [], label=x, lw=1.1)[0] for x in labels]
        ax.legend(loc="upper left", ncol=4, fontsize=8)
        return lines

    accel_lines = make_lines(ax1, "Accelerometer", "g", ["Ax", "Ay", "Az"])
    gyro_lines = make_lines(ax2, "Gyroscope", "°/s", ["Gx", "Gy", "Gz"])
    dev_lines = make_lines(ax3, "Deviation and thresholds", "value (units differ)",
                           ["Accel dev (g)", "Accel threshold (g)", "Gyro dev (°/s)", "Gyro threshold (°/s)"])
    ax3.set_xlabel("Seconds since first sample")

    radio_ax = fig.add_axes([0.77, 0.48, 0.21, 0.40])
    radio = RadioButtons(radio_ax, SCENARIOS, active=0)
    radio_ax.set_title("Choose scenario", fontsize=10)
    custom = TextBox(fig.add_axes([0.77, 0.42, 0.21, 0.04]), "Custom label ", initial="")
    start_button = Button(fig.add_axes([0.77, 0.34, 0.095, 0.055]), "Start REC", color="#d9f2d9")
    stop_button = Button(fig.add_axes([0.88, 0.34, 0.10, 0.055]), "Stop REC", color="#f5d6d6")
    status = fig.text(0.08, 0.075, "Waiting for sensor samples (MEASUREMENT_MODE 1)...", fontsize=9)
    rec_text = fig.text(0.77, 0.25, "Recording: OFF", fontsize=10, weight="bold")
    file_text = fig.text(0.77, 0.19, "CSV: not created", fontsize=8, wrap=True)
    fig.text(0.77, 0.08, "Select a scenario → Start REC.\nPerform one activity → Stop REC.\n"
             "A separate CSV is saved each time.", fontsize=8)
    fig.text(0.08, 0.035, f"Output folder: {outdir.resolve()}", fontsize=8)

    def scenario():
        chosen = radio.value_selected
        if chosen == "Other / custom" and custom.text.strip():
            return custom.text.strip()
        return chosen

    def start_recording(_):
        if rec["file"] is not None:
            status.set_text("Already recording; stop the current recording first.")
            return
        label = scenario()
        safe = "".join(c.lower() if c.isalnum() else "_" for c in label)
        safe = "_".join(x for x in safe.split("_") if x) or "scenario"
        path = outdir / (datetime.now().strftime("%Y%m%d_%H%M%S") + "_" + safe + ".csv")
        try:
            f = open(path, "w", newline="", encoding="utf-8")
        except OSError as error:
            status.set_text("Cannot create CSV: " + str(error))
            return
        writer = csv.writer(f)
        writer.writerow(["host_timestamp_iso", "scenario"] + COLS)
        f.flush()
        rec.update(file=f, writer=writer, path=path, scenario=label, count=0)
        rec_text.set_text("Recording: ON\n" + label)
        file_text.set_text("CSV: " + path.name)
        status.set_text("Recording started: " + label)

    def stop_recording(_):
        if rec["file"] is None:
            status.set_text("No active recording.")
            return
        path, count = rec["path"], rec["count"]
        rec["file"].close()
        rec.update(file=None, writer=None, path=None, scenario=None, count=0)
        rec_text.set_text("Recording: OFF")
        file_text.set_text(f"Saved: {path.name}\nRows: {count}")
        status.set_text(f"Saved {count} samples to {path}")

    start_button.on_clicked(start_recording)
    stop_button.on_clicked(stop_recording)

    def update(_):
        nonlocal first_ms, total, last_rx
        while True:
            try:
                host_time, row = samples.get_nowait()
            except queue.Empty:
                break
            values, suspicious, state = row[:11], row[11], row[12]
            if first_ms is None:
                first_ms = values[0]
            t = (values[0] - first_ms) / 1000
            if t < 0:  # the board restarted
                first_ms, t = values[0], 0
                for b in buffers.values():
                    b.clear()
                times.clear()
            for key, x in zip(COLS, row):
                buffers[key].append(x)
            times.append(t)
            total += 1
            last_rx = time.monotonic()
            if rec["file"] is not None:
                iso = datetime.fromtimestamp(host_time).astimezone().isoformat(timespec="milliseconds")
                rec["writer"].writerow([iso, rec["scenario"]] + row)
                rec["count"] += 1
                if rec["count"] % 50 == 0:
                    rec["file"].flush()
            status.set_text(
                f"Samples: {total} | State: {STATES.get(state, 'STATE_' + str(state))} ({state}) | "
                f"suspicious={suspicious} | Accel {values[7]:.4f}/{values[9]:.4f} g | "
                f"Gyro {values[8]:.3f}/{values[10]:.3f} °/s")

        if times:
            x = list(times)
            i = 0
            while i < len(x) and x[i] < x[-1] - args.window:
                i += 1
            for lines, keys in [(accel_lines, ["ax_g", "ay_g", "az_g"]),
                                (gyro_lines, ["gx_dps", "gy_dps", "gz_dps"]),
                                (dev_lines, ["accel_dev_g", "accel_threshold_g", "gyro_dev_dps", "gyro_threshold_dps"])]:
                for line, key in zip(lines, keys):
                    line.set_data(x[i:], list(buffers[key])[i:])
            for ax in (ax1, ax2, ax3):
                ax.relim()
                ax.autoscale_view(scalex=False, scaley=True)
                ax.set_xlim(max(0, x[-1] - args.window), max(args.window, x[-1]))
        if rec["file"] is not None:
            rec_text.set_text(f"Recording: ON\n{rec['scenario']}\nRows: {rec['count']}")
        if reader_error["text"]:
            status.set_text("Serial error: " + reader_error["text"])
        elif time.monotonic() - last_rx > 2:
            status.set_text("No sensor samples for over 2 s (is MEASUREMENT_MODE 1 flashed?)")
        return accel_lines + gyro_lines + dev_lines + [status, rec_text, file_text]

    animation = FuncAnimation(fig, update, interval=100, blit=False, cache_frame_data=False)

    def on_close(_):
        stop.set()
        if rec["file"] is not None:
            rec["file"].close()
            rec["file"] = None

    fig.canvas.mpl_connect("close_event", on_close)
    try:
        plt.show()
    finally:
        stop.set()
        if reader.is_alive():
            reader.join(timeout=1)
        if rec["file"] is not None:
            rec["file"].close()
    del animation


if __name__ == "__main__":
    main()
