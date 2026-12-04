"""Validate a diagnostic JSONL capture and create an offline visual replay."""
import argparse
import html
import json
from pathlib import Path


def read_capture(text):
    events = []
    previous = -1
    for line in text.splitlines():
        if not line.startswith('{'):
            continue  # Probe's human-readable ROM verification output.
        event = json.loads(line)
        if event.get('type') == 'state':
            for key, length in [('lcd', 32), ('glyphs', 64)]:
                values = event.get(key)
                if not isinstance(values, list) or len(values) != length or any(type(v) is not int or not 0 <= v <= 255 for v in values):
                    raise ValueError(f'invalid {key} state')
            if event['time_ms'] < previous:
                raise ValueError('capture time went backwards')
            previous = event['time_ms']
        events.append(event)
    if not any(e.get('type') == 'state' for e in events):
        raise ValueError('capture has no LCD states')
    if not events or events[-1].get('type') not in ('end', 'ready'):
        raise ValueError('capture is incomplete')
    return events


def export_html(events, template):
    # Escape HTML script delimiters when embedding arbitrary trace messages.
    return template.replace('/*CAPTURE*/[]', json.dumps(events).replace('<', '\\u003c'))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    parser.add_argument('--html', type=Path)
    args = parser.parse_args()
    events = read_capture(args.capture.read_text())
    if args.html:
        template = Path(__file__).resolve().parents[1] / 'harness' / 'replay.html'
        args.html.write_text(export_html(events, template.read_text()))
    states = [e for e in events if e['type'] == 'state']
    print(f"Validated {len(states)} frames; serial {states[-1]['ab_to_c']}/{states[-1]['c_to_ab']} bytes")


if __name__ == '__main__':
    main()
