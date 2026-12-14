"""Record paired temperatures and optionally graph the ESP-IDF monitor output."""

import argparse
import csv
import re
import sys
from collections import defaultdict, deque
from contextlib import ExitStack
from datetime import datetime
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument("--graph", action="store_true")
args = parser.parse_args()
histories = defaultdict(lambda: deque(maxlen=40))
levels = "▁▂▃▄▅▆▇█"
reading = re.compile(r"\btemperature:\s+(?:([0-9A-F]{16}) )?(-?\d+(?:\.\d+)?)\s*°C\s*$")
failed = re.compile(r"\btemperature: ([0-9A-F]{16}) read failed")
peltier_event = re.compile(r"\bpeltier:\s+(HEATER_ON|HEATER_OFF)\b(.*)$")
color = re.compile(r"\x1b\[[0-9;]*m")

def show_graph(address, value):
    samples = histories[address]
    samples.append(float(value))
    low, high = min(samples), max(samples)
    span = high - low
    graph = "".join(levels[round((v - low) * 7 / span) if span else 3] for v in samples)
    print(f"  {address}  {graph}  [{low:.2f} to {high:.2f} °C]")


directory = Path("temperature-logs")
directory.mkdir(exist_ok=True)
session = datetime.now().strftime("%Y%m%d-%H%M%S-%f")
timestamp = re.compile(r"\((\d+)\)\s+temperature:")
writers = {}
batch = {}
events = []
# Reserve the two columns even if monitoring starts halfway through the first poll.
test_probes = ("85000011C1700828", "D7000000D4771828")


def save_batch(files):
    if not batch:
        return
    known = {address for pair in writers for address in pair}
    pairs = []
    if test_probes not in writers and any(address in batch for address in test_probes):
        pairs.append(test_probes)
    new = sorted(batch.keys() - known - set(test_probes))
    pairs.extend(tuple(new[i:i + 2]) for i in range(0, len(new), 2))
    for pair in pairs:
        suffix = f"-{len(writers) + 1}" if writers else ""
        path = directory / f"{session}{suffix}.csv"
        stream = files.enter_context(path.open("x", newline="", encoding="utf-8", buffering=1))
        writer = csv.writer(stream)
        writer.writerow([f"{address}_C" for address in pair] + [""] * (2 - len(pair)))
        writers[pair] = writer
        print(f"Recording temperatures to {path.resolve()}", file=sys.stderr)
    for pair, writer in writers.items():
        if any(address in batch for address in pair):
            writer.writerow([batch.get(address, "") for address in pair] + [""] * (2 - len(pair)))
    batch.clear()


def save_events(files):
    if not events:
        return
    if not writers:
        pair = test_probes
        path = directory / f"{session}.csv"
        stream = files.enter_context(path.open("x", newline="", encoding="utf-8", buffering=1))
        writer = csv.writer(stream)
        writer.writerow([f"{address}_C" for address in pair])
        writers[pair] = writer
        print(f"Recording temperatures to {path.resolve()}", file=sys.stderr)
    for pair, writer in writers.items():
        for event in events:
            writer.writerow([f"# {event}", ""])
    events.clear()


with ExitStack() as files:
    last_tick = None
    try:
        for line in sys.stdin:
            print(line, end="")
            message = color.sub("", line)
            event = peltier_event.search(message)
            if event:
                event_text = f"{event[1]} {event[2].strip()}".strip()
                print(f"  >>> {event_text}")
                events.append(event_text)
                save_batch(files)
                save_events(files)
            if "temperature: DS18B20 read failed" in message:
                save_batch(files)
                histories.clear()
            match = reading.search(message)
            failure = failed.search(message)
            if not (match or failure):
                continue
            address = (match or failure)[1] or "probe"
            clock = timestamp.search(message)
            tick = int(clock[1]) if clock else None
            # Reads from one conversion are back-to-back; polls are over 1 s apart.
            if address in batch or (last_tick is not None and tick is not None
                                    and not 0 <= tick - last_tick < 1000):
                save_batch(files)
            last_tick = tick
            batch[address] = match[2] if match else ""
            if failure:
                histories.pop(address, None)
            elif args.graph:
                show_graph(address, match[2])
    except KeyboardInterrupt:
        pass
    finally:
        save_batch(files)
        save_events(files)
