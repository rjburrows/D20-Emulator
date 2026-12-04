"""Verify original-firmware panel editing/audio/write behavior with private ROMs."""
import argparse
from pathlib import Path
import hashlib
import subprocess
from .probe import FIRMWARE,WAVES,find_chips,interleave_program,PROGRAM_SHA256,PCM_SHA1

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--firmware-dir',type=Path,required=True)
    p.add_argument('--wave-dir',type=Path,required=True)
    p.add_argument('--runner',type=Path,default=Path('build/juce/d20_panel_controls_rom_test'))
    a=p.parse_args()
    chips=find_chips(a.firmware_dir, FIRMWARE)
    presets,lo,hi=find_chips(a.wave_dir, WAVES)
    program=interleave_program(chips[0],chips[1])
    if hashlib.sha256(program).hexdigest()!=PROGRAM_SHA256 or hashlib.sha1(lo+hi).hexdigest()!=PCM_SHA1:
        raise ValueError('assembled image hash mismatch')
    subprocess.run([str(a.runner.resolve())],input=program+chips[2]+presets+lo+hi,check=True,timeout=60)
if __name__=='__main__':main()
