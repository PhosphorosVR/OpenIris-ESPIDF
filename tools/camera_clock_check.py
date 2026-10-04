"""
Camera clock check (firmware with CONFIG_CAMERA_STATUS)
======================================================

Shows which clock the camera really gets and where frames are lost.

On the ESP32-S3 XCLK is 160 MHz divided by a whole number: a request of 23 MHz yields
26.67 MHz, 27 MHz yields 32 MHz. get_camera_clock reads the divider back from the clock
generator and the sensor's clock tree from the sensor, so nothing here relies on the
configured value.

  clock    per port: asked and real XCLK, source, divider, pad state, sensor clock tree.
           --trace (test firmware, CONFIG_CAMERA_TEST_HOOKS=y) restarts the camera and
           prints what a pulse counter saw on the XCLK pad meanwhile, in place of an
           oscilloscope: frequency and duration of every phase of the start.
  stream   opens the UVC cameras one at a time and measures the frame period on the host.
           For the OV3660 it has to match the period the sensor's registers give
           (hts * vts / sysclk); that proves the real XCLK in steady state.
           The firmware's numbers for the same time tell a slow USB transfer (held) from a
           camera that delivers late (wait) and count what the driver dropped.
           --together reads all cameras at once afterwards, as in normal use: they share
           the full-speed USB link.

Stop other apps that use the cameras first. The ports are the CDC ports in UVC mode;
connecting does not reset the boards.

Usage:
    uv run tools/camera_clock_check.py clock --ports COM767 COM768 COM769
    uv run tools/camera_clock_check.py clock --ports COM767 --trace
    uv run --with opencv-python tools/camera_clock_check.py stream --ports COM767 COM768 COM769 --together --out clock.jsonl

Exit code 0: every clock was read and every OV3660 frame period matches its registers.
"""

import argparse
import json
import os
import statistics
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
from camera_power_bench import connect_quietly, result_of  # noqa: E402

OV3660_PID = 0x3660
PERIOD_TOLERANCE = 0.005  # host clock against the board's crystal, plus timing noise
WARMUP_S = 3.0
MAX_INDEX = 6
# driver counters that mean a frame did not reach the consumer
DRIVER_LOSSES = ("replaced", "empty", "no_soi", "no_eoi", "fb_ovf", "no_buffer", "ev_ovf", "timeouts")


def ask(device, command: str, params: dict | None = None, timeout: int | None = None) -> dict:
    result = result_of(device.send_command(command, params, timeout))
    data = result.get("data")
    return data if isinstance(data, dict) and (result.get("status") == "success" or "result" in data) else {"error": data}


def record(path: str | None, entry: dict):
    if path:
        with open(path, "a", encoding="utf-8") as f:
            f.write(json.dumps({"time": time.strftime("%Y-%m-%d %H:%M:%S"), **entry}) + "\n")


def clock_line(name: str, data: dict) -> str:
    if "clock" not in data:
        return f"{name}: {data}"
    clock = data["clock"]
    asked, real = clock.get("requested_hz", 0), clock.get("actual_hz", 0)
    off = f"{(real - asked) / asked * 100:+.1f} %" if asked else "?"
    line = (f"{name}: XCLK asked {asked / 1e6:.3f} MHz, real {real / 1e6:.3f} MHz ({off}), boot value {clock.get('boot_hz', 0) / 1e6:.3f} MHz, "
            f"{clock.get('source')} / {clock.get('divider')}, pad {'driven' if clock.get('pad_driven') else 'not driven'}, drive {clock.get('pad_drive')}")
    sensor = data.get("sensor", {})
    if "error" in sensor:
        return line + f"\n    sensor: {sensor['error']}"
    if sensor:
        line += f"\n    sensor 0x{sensor.get('pid', 0):04x}: regs {[hex(r) for r in sensor.get('regs', [])]}"
        if sensor.get("pid") == OV3660_PID:
            line += (f", VCO {sensor['vco_hz'] / 1e6:.1f} MHz, SYSCLK {sensor['sysclk_hz'] / 1e6:.2f} MHz, PCLK {sensor['pclk_hz'] / 1e6:.2f} MHz, "
                     f"{sensor['hts']} x {sensor['vts']} -> frame period {sensor['frame_period_us'] / 1000:.3f} ms")
        elif sensor.get("sysclk_hz"):
            line += f", internal clock {sensor['sysclk_hz'] / 1e6:.2f} MHz"
    return line


def board_line(before: dict, after: dict) -> str:
    stats = after.get("frames", {})
    held, wait, size = stats.get("held_us", [0, 0, 0]), stats.get("wait_us", [0, 0]), stats.get("bytes", [0, 0, 0])
    line = (f"    board: {stats.get('delivered', 0)} frames in {stats.get('window_ms', 0)} ms, JPEG {size[0]}/{size[1]}/{size[2]} B (min/avg/max), "
            f"USB transfer {held[1] / 1000:.1f} ms avg / {held[2] / 1000:.1f} ms max, wait for frame {wait[0] / 1000:.1f} ms avg / {wait[1] / 1000:.1f} ms max, "
            f"longest gap {stats.get('interval_us_max', 0) / 1000:.1f} ms")
    old, new = before.get("driver", {}), after.get("driver", {})
    if new and stats.get("window_ms"):
        delta = {key: new.get(key, 0) - old.get(key, 0) for key in new}
        losses = ", ".join(f"{key} {delta[key]}" for key in DRIVER_LOSSES if delta.get(key)) or "nothing dropped"
        line += f"\n    driver: sensor {delta.get('vsync', 0) * 1000 / stats['window_ms']:.2f} frames/s, {losses}"
    return line


def host_line(host: dict) -> str:
    return f"{host['fps']} fps, period {host['period_median_ms']} ms, irregular {host['irregular']}/{host['frames'] - 1}, longest gap {host['longest_ms']} ms"


def open_devices(ports: list) -> dict:
    devices = {}
    for port in ports:
        device = connect_quietly(port, False)
        if not device:
            sys.exit(f"cannot open {port}")
        who = ask(device, "get_who_am_i")
        devices[port] = (device, f"{who.get('who_am_i', '?')} {who.get('version', '?')} ({port})")
    return devices


def cmd_clock(args) -> int:
    ok = True
    for device, name in open_devices(args.ports).values():
        data = ask(device, "get_camera_clock")
        ok = ok and "clock" in data
        print(clock_line(name, data))
        entry = {"device": name, **data}
        if args.trace:
            started = ask(device, "get_camera_clock", {"trace": "start", "sensor": False})
            if started.get("trace") != "started":
                print("    no trace: needs test firmware (CONFIG_CAMERA_TEST_HOOKS=y)")
            else:
                restart = ask(device, "recover_camera", {"level": args.level}, 40)
                time.sleep(1.5)  # let the 2.5 s of the trace run out
                trace = ask(device, "get_camera_clock", {"sensor": False}).get("trace", [])
                print(f"    camera {args.level}: {restart.get('result', restart)}, {restart.get('duration_ms')} ms; XCLK pad counted in 10 ms windows:")
                for from_ms, to_ms, khz_min, khz_max, divider in trace:
                    khz = f"{khz_min / 1000:.2f}" if khz_min == khz_max else f"{khz_min / 1000:.2f}..{khz_max / 1000:.2f}"
                    print(f"      {from_ms:5d}..{to_ms:5d} ms  {khz:>12} MHz   divider {divider}")
                entry.update({"restart": restart, "trace": trace})
        record(args.out, entry)
        device.disconnect()
    return 0 if ok else 1


def read_stream(cv2, index: int, seconds: float) -> dict | None:
    cap = cv2.VideoCapture(index, cv2.CAP_DSHOW if os.name == "nt" else cv2.CAP_ANY)
    if not cap.isOpened():
        return None
    size = None
    end = time.perf_counter() + WARMUP_S
    while time.perf_counter() < end:
        ok, frame = cap.read()
        if ok and frame is not None:
            size = f"{frame.shape[1]}x{frame.shape[0]}"
    stamps = []
    end = time.perf_counter() + seconds
    while time.perf_counter() < end:
        ok, frame = cap.read()  # waits for a new frame
        if ok and frame is not None:
            stamps.append(time.perf_counter())
    cap.release()
    if len(stamps) < 20:
        return {"size": size, "frames": len(stamps)}
    gaps = [(b - a) * 1000 for a, b in zip(stamps, stamps[1:])]
    median = statistics.median(gaps)
    return {
        "size": size,
        "frames": len(stamps),
        "fps": round((len(stamps) - 1) / (stamps[-1] - stamps[0]), 3),
        "period_median_ms": round(median, 3),
        # arrival times scatter by a few ms; a lost or late frame is far outside this band
        "irregular": sum(1 for g in gaps if abs(g - median) > median / 8),
        "longest_ms": round(max(gaps), 1),
    }


def cmd_stream(args) -> int:
    try:
        import cv2
    except ImportError:
        sys.exit("OpenCV is missing: run with  uv run --with opencv-python tools/camera_clock_check.py ...")
    devices = open_devices(args.ports)
    clocks = {port: ask(device, "get_camera_clock") for port, (device, _) in devices.items()}
    for port, (_, name) in devices.items():
        print(clock_line(name, clocks[port]))
    ok = all("clock" in c for c in clocks.values())

    def status(params: dict | None = None) -> dict:
        return {port: ask(device, "get_camera_status", params) for port, (device, _) in devices.items()}

    mapping = {}  # camera index -> port
    for index in range(MAX_INDEX):
        before = status({"reset_frames": True})
        host = read_stream(cv2, index, args.seconds)
        if host is None:
            continue
        # The board whose frame counter moved is the one behind this camera index.
        after = status()
        port = max(after, key=lambda p: after[p].get("frames", {}).get("delivered", 0))
        if after[port].get("frames", {}).get("delivered", 0) < 20 or "fps" not in host:
            print(f"camera {index}: {host}, no board of --ports delivered frames for it")
            continue
        mapping[index] = port
        name = devices[port][1]
        sensor = clocks[port].get("sensor", {})
        line = f"camera {index} = {name}: {host['size']}, {host_line(host)}"
        if sensor.get("pid") == OV3660_PID and sensor.get("frame_period_us"):
            expected = sensor["frame_period_us"] / 1000
            deviation = host["period_median_ms"] / expected - 1
            match = abs(deviation) <= PERIOD_TOLERANCE
            ok = ok and match
            line += f"\n    period by the sensor registers: {expected:.3f} ms, measured {deviation * 100:+.2f} %, {'ok' if match else 'MISMATCH'}"
        print(line + "\n" + board_line(before[port], after[port]))
        record(args.out, {"device": name, "camera_index": index, "host": host, "frames": after[port].get("frames"), "driver": after[port].get("driver"), **clocks[port]})
        time.sleep(1.0)

    if args.together and len(mapping) > 1:
        print(f"all {len(mapping)} cameras together:")
        before = status({"reset_frames": True})
        results = {}
        threads = [threading.Thread(target=lambda i=i: results.update({i: read_stream(cv2, i, args.seconds)})) for i in mapping]
        for t in threads:
            t.start()
        for t in threads:
            t.join()
        after = status()
        for index, port in mapping.items():
            host = results.get(index) or {}
            name = devices[port][1]
            print(f"camera {index} = {name}: {host_line(host) if 'fps' in host else host}\n" + board_line(before[port], after[port]))
            record(args.out, {"device": name, "camera_index": index, "together": True, "host": host, "frames": after[port].get("frames"), "driver": after[port].get("driver")})

    for device, _ in devices.values():
        device.disconnect()
    return 0 if ok else 1


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[1], formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)

    c = sub.add_parser("clock", help="print the real XCLK and the sensor clock tree")
    c.add_argument("--trace", action="store_true", help="restart the camera and print the XCLK the pad carried meanwhile (test firmware)")
    c.add_argument("--level", default="reinit", choices=["reinit", "reset", "power_cycle"], help="camera restart used for --trace")
    c.set_defaults(func=cmd_clock)

    s = sub.add_parser("stream", help="also measure the frame period and the frame statistics per camera")
    s.add_argument("--seconds", type=float, default=20)
    s.add_argument("--together", action="store_true", help="afterwards read all cameras at the same time")
    s.set_defaults(func=cmd_stream)

    for parser in (c, s):
        parser.add_argument("--ports", nargs="+", required=True, help="CDC ports of the boards (UVC mode)")
        parser.add_argument("--out", help="append one JSON line per result to this file")
    args = p.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
