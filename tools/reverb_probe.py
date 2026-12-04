"""Verify the six private ROMs and optionally the separate BOSS program for reverb tests."""
import argparse
import hashlib
from pathlib import Path
import subprocess
from .probe import FIRMWARE, WAVES, find_chips, interleave_program, PROGRAM_SHA256, PCM_SHA1


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--firmware-dir', type=Path, required=True)
    p.add_argument('--wave-dir', type=Path, required=True)
    p.add_argument('--reverb-rom', type=Path)
    p.add_argument('--runner', type=Path, default=Path('build/juce/d20_reverb_rom_test'))
    p.add_argument('--boss-runner', type=Path, default=Path('build/juce/d20_boss_rom_test'))
    a = p.parse_args()
    chips = find_chips(a.firmware_dir, FIRMWARE)
    presets, lo, hi = find_chips(a.wave_dir, WAVES)
    program = interleave_program(chips[0], chips[1])
    if hashlib.sha256(program).hexdigest() != PROGRAM_SHA256 or hashlib.sha1(lo+hi).hexdigest() != PCM_SHA1:
        raise ValueError('assembled image hash mismatch')
    boss = b''
    if a.reverb_rom:
        boss = a.reverb_rom.read_bytes()
        if len(boss) != 32768 or hashlib.sha1(boss).hexdigest() != '17bd2887711c5c5458aba6d3be5972b2096eb450':
            raise ValueError('BOSS ROM size/SHA-1 mismatch')
    subprocess.run([str(a.runner.resolve())], input=program+chips[2]+presets+lo+hi+boss, check=True, timeout=90)
    if boss:
        subprocess.run([str(a.boss_runner.resolve())], input=boss, check=True, timeout=90)


if __name__ == '__main__':
    main()
