"""Real-ROM regression: repeated panel input on one retained backend instance."""
import argparse
import json
from pathlib import Path
import queue
import subprocess
import sys
import threading


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--firmware-dir', required=True)
    parser.add_argument('--wave-dir', required=True)
    parser.add_argument('--warm', action='store_true')
    parser.add_argument('--capture', type=Path)
    args = parser.parse_args()
    command = [sys.executable, '-m', 'tools.probe', '--firmware-dir', args.firmware_dir,
               '--wave-dir', args.wave_dir, '--runner', 'build/mainboard-probe',
               '--reset-runner', 'build/reset-probe', '--interactive']
    if args.warm:
        command.append('--warm')
    child = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, text=True, bufsize=1)
    received = queue.Queue()
    def reader():
        for line in child.stdout:
            received.put(line)
        received.put(None)
    threading.Thread(target=reader, daemon=True).start()
    lines, states = [], []
    try:
        for index in range(4):
            while True:
                line = received.get(timeout=20)
                if line is None:
                    raise RuntimeError('Backend exited before ready: ' + ''.join(lines[-10:]))
                lines.append(line)
                if not line.startswith('{'):
                    continue
                event = json.loads(line)
                if event['type'] == 'state':
                    state = event
                if event['type'] == 'ready':
                    break
            states.append(state)
            expected = (b'I-A11 SPLIT C4  <Initial Patch> ' if index % 2
                        else b'Part1      CH 01I-A11:AcouPiano1')
            assert bytes(state['lcd']) == expected, f'Wrong display after {index} presses'
            assert state['time_ms'] == 6000 + index * 2000, 'Machine clock restarted'
            assert state['factory_initializations'] == (0 if args.warm else 1)
            print(f"PASS: press {index}: {expected.decode()} at {state['time_ms']} ms")
            if index < 3:
                child.stdin.write('tap\n'); child.stdin.flush()
        child.stdin.write('quit\n'); child.stdin.flush()
        assert child.wait(timeout=10) == 0
        while True:
            line = received.get(timeout=10)
            if line is None:
                break
            lines.append(line)
        events = [json.loads(line) for line in lines if line.startswith('{')]
        assert sum(e.get('message') == 'Original reset vector' for e in events) == 1
        assert states[-1]['midi_tx_bytes'] > 0, 'MIDI OUT transmitter never completed'
        if args.capture:
            args.capture.write_text(''.join(lines))
    finally:
        if child.poll() is None:
            child.terminate(); child.wait(timeout=10)


if __name__ == '__main__':
    main()
