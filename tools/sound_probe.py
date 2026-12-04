"""Hash-check the six private ROMs, exercise real firmware, and save a dry WAV."""
import argparse
from pathlib import Path
import array
import hashlib
import subprocess
import sys
import tempfile
import wave
from .probe import FIRMWARE, WAVES, find_chips, interleave_program, PROGRAM_SHA256, PCM_SHA1


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--firmware-dir',type=Path,required=True)
    p.add_argument('--wave-dir',type=Path,required=True)
    p.add_argument('--runner',type=Path,default=Path('build/juce/d20_sound_probe'))
    p.add_argument('--output',type=Path,default=Path('build/first-dry-note.wav'))
    a=p.parse_args()
    chips=find_chips(a.firmware_dir, FIRMWARE)
    presets,lo,hi=find_chips(a.wave_dir, WAVES)
    program=interleave_program(chips[0],chips[1])
    if hashlib.sha256(program).hexdigest()!=PROGRAM_SHA256 or hashlib.sha1(lo+hi).hexdigest()!=PCM_SHA1:
        raise ValueError('assembled image hash mismatch')
    a.output.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=a.output.parent) as temp:
        raw=Path(temp)/'dry.f32'
        subprocess.run([str(a.runner.resolve()),str(raw.resolve())],input=program+chips[2]+presets+lo+hi,check=True,timeout=30)
        samples=array.array('f',raw.read_bytes())
        # Probe binaries run natively, so float input has native byte order.
        pcm=array.array('h',(int(max(-1.0,min(1.0,v))*32767) for v in samples))
        if sys.byteorder!='little': pcm.byteswap()
        with wave.open(str(a.output),'wb') as out:
            out.setnchannels(2);out.setsampwidth(2);out.setframerate(32000);out.writeframes(pcm.tobytes())
    print(f'Saved {a.output}')

if __name__=='__main__': main()
