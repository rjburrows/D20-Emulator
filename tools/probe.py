"""Check private ROM dumps and feed a verified program image to the CPU probe."""

import argparse
import hashlib
from pathlib import Path
import subprocess
import sys
import threading
import signal


FIRMWARE = (
    ("D-20 A 1.12 27C256.BIN", 32768,
     "e33738439c4da248db1b34939fca6917fcf7eb89d0c670ca4fd5798bebc103be"),
    ("D-20 B 1.12 27C256.BIN", 32768,
     "abbfdf7919f067d682fa36e600f425e9e518ea2472fe363bc189b85c50a5109d"),
    ("D-20 C 1.11 27C512.BIN", 65536,
     "7c8d2aecbb74bf939661d3fd904c691a4c7c749a374cb804c0247b64b649e1c2"),
)
WAVES = (
    ("r15179904-00-lh5310dj-full-3.BIN", 131072,
     "ae4aa5a80b5e5aba9584db6906707ea9d74fb04936a917e6e62585a4529782a1"),
    # Order by content. The filenames in this dump set have exchanged part numbers.
    ("r15179878-3.BIN", 524288,
     "913cafa6a33943d1c29acaaf6eabff70b6293487601a16ac2465c93971174eb9"),
    ("r15179880-3.BIN", 524288,
     "312e6be3259ed3c9fa57cec401e431c8478c52a7543813d00ab1d23d9ee30176"),
)
PROGRAM_SHA256 = "283cda5527d3b21cc39093cdcb0f982f0399466585b871b9fa77ac3ae855f2ca"
PCM_SHA1 = "8eb2e3857a36272eb66d64d8dcb82a6b14c8d26e"


def read_chip(path: Path, size: int, sha256: str) -> bytes:
    data = read_chip_bytes(path, size)
    if hashlib.sha256(data).hexdigest() != sha256:
        raise ValueError(f"{path.name}: SHA-256 mismatch")
    return data


def read_chip_bytes(path: Path, size: int) -> bytes:
    with path.open("rb") as stream:
        data = stream.read(size + 1)
    if len(data) != size:
        raise ValueError(f"{path.name}: expected exactly {size} bytes")
    return data


def find_chips(directory: Path, specs) -> list[bytes]:
    """Resolve chips in catalog order by size and SHA-256."""
    pending = {(size, digest): name for name, size, digest in specs}
    sizes = {size for size, _ in pending}
    matches = {}
    for path in directory.iterdir():
        try:
            if not path.is_file():
                continue
            size = path.stat().st_size
            if size not in sizes:
                continue
            data = read_chip_bytes(path, size)
        except (OSError, ValueError):
            continue
        key = size, hashlib.sha256(data).hexdigest()
        if key in pending:
            matches[key] = data
            del pending[key]
            if not pending:
                break
    if pending:
        (size, digest), name = next(iter(pending.items()))
        original = directory / name
        if original.is_file():
            read_chip(original, size, digest)
            raise ValueError(f"{name}: no matching ROM found in {directory}")
        raise ValueError(f"{name}: no ROM matching {size} bytes and SHA-256 {digest} in {directory}")
    return [matches[size, digest] for _, size, digest in specs]


def interleave_program(a: bytes, b: bytes) -> bytes:
    if not a or len(a) != len(b):
        raise ValueError("A/B ROMs must have equal nonzero lengths")
    program = bytearray(len(a) * 2)
    program[::2] = b
    program[1::2] = a
    return bytes(program)


def run_interactive(command, image):
    """Keep the verified backend alive; relay controls until EOF/quit or failure."""
    with subprocess.Popen(command, stdin=subprocess.PIPE) as child:
        def terminate(signum, frame):
            if child.poll() is None:
                child.terminate()
            raise SystemExit(128 + signum)
        previous = signal.signal(signal.SIGTERM, terminate)
        try:
            child.stdin.write(image)
            child.stdin.flush()
            def forward():
                try:
                    for line in sys.stdin.buffer:
                        child.stdin.write(line)
                        child.stdin.flush()
                        if line.strip() == b"quit":
                            break
                except (BrokenPipeError, OSError):
                    pass
                finally:
                    try:
                        child.stdin.close()
                    except (BrokenPipeError, OSError):
                        pass
            threading.Thread(target=forward, daemon=True).start()
            code = child.wait()
            if code:
                raise subprocess.CalledProcessError(code, command)
        finally:
            signal.signal(signal.SIGTERM, previous)
            if child.poll() is None:
                child.terminate()
                child.wait()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--firmware-dir", type=Path, required=True)
    parser.add_argument("--wave-dir", type=Path, required=True)
    parser.add_argument("--runner", type=Path, required=True)
    parser.add_argument("--reset-runner", type=Path)
    parser.add_argument("--machine-runner", type=Path)
    parser.add_argument("--startup", action="store_true")
    parser.add_argument("--linked", action="store_true")
    parser.add_argument("--events", action="store_true")
    parser.add_argument("--panel-test", action="store_true")
    parser.add_argument("--warm", action="store_true")
    parser.add_argument("--low-battery", action="store_true")
    parser.add_argument("--interactive", action="store_true")
    args = parser.parse_args()
    if args.panel_test or args.warm or args.low_battery or args.interactive:
        args.events = True
    if args.interactive and (args.panel_test or args.low_battery):
        parser.error("interactive mode supports cold or warm boot")
    if sum((args.panel_test, args.warm, args.low_battery)) > 1:
        parser.error("choose one diagnostic: --panel-test, --warm or --low-battery")
    if (args.startup or args.linked or args.events) and not args.reset_runner:
        parser.error("startup and linked diagnostics require --reset-runner")
    try:
        a, b, c = find_chips(args.firmware_dir, FIRMWARE)
        presets, pcm_first, pcm_second = find_chips(args.wave_dir, WAVES)
        program = interleave_program(a, b)
        if hashlib.sha256(program).hexdigest() != PROGRAM_SHA256:
            raise ValueError("assembled A/B program SHA-256 mismatch")
        if hashlib.sha1(pcm_first + pcm_second).hexdigest() != PCM_SHA1:
            raise ValueError("assembled Di-111 PCM SHA-1 mismatch")
        print("Verified six chip dumps and both assembled images.", flush=True)
        if args.machine_runner:
            subprocess.run([str(args.machine_runner.resolve())], input=program + c + presets, check=True, timeout=30)
        subprocess.run([str(args.runner.resolve())], input=program, check=True, timeout=10)
        if args.reset_runner:
            command = [str(args.reset_runner.resolve())]
            if args.interactive:
                command.append("--interactive-warm-events" if args.warm else "--interactive-events")
            elif args.low_battery:
                command.append("--low-battery-events")
            elif args.panel_test:
                command.append("--panel-events")
            elif args.warm:
                command.append("--warm-events")
            elif args.events:
                command.append("--events")
            elif args.linked:
                command.append("--linked")
            elif args.startup:
                command.append("--startup")
            image = program + c + (presets if args.startup or args.linked or args.events else b"")
            if args.interactive:
                run_interactive(command, image)
            else:
                subprocess.run(command, input=image, check=True, timeout=10)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"Probe failed: {error}\n")


if __name__ == "__main__":
    main()
