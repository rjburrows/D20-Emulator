"""Measure LLVM coverage of project-owned src/plugin code, with optional ROM tests.

Unit-only and combined reports remain distinct. JUCE, CPU/LA32 dependencies,
test code and command-line utilities are excluded from the reported totals.
Coverage proves execution, not firmware fidelity or host/hardware acceptance.
"""
import argparse
from datetime import datetime, timezone
import json
import hashlib
import os
import platform
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
PUBLIC_TARGETS = [
    'd20_tva_test', 'd20_tools_test', 'd20_rom_load_safety_test', 'd20_floppy_test',
    'd20_machine_test', 'd20_host_session_test', 'd20_audio_transport_test',
    'd20_midi_stream_test', 'd20_sysex_input_test', 'd20_voice_bridge_test', 'd20_la32_preview_test',
    'd20_panel_leds_test', 'd20_panel_controls_test', 'd20_part_bridge_test',
    'd20_rhythm_tone_test', 'd20_reverb_bridge_test', 'd20_master_tune_bridge_test',
    'd20_reserve_bridge_test', 'd20_boss_reverb_test',
    'd20_sequencer_timer_test', 'd20_sequencer_csio_test', 'd20_mainboard_timer_test',
    'd20_mainboard_adc_test', 'd20_mainboard_ports_test', 'd20_panel_matrix_test', 'D20ShellTest', 'D20MidiOutputTest', 'D20MidiBoundaryTest',
]


def run(command, *, env=None, output=None):
    print('+', ' '.join(map(str, command)), flush=True)
    if output:
        with output.open('w') as log, output.with_name(output.name + '.stderr.log').open('w') as errors:
            subprocess.run(list(map(str, command)), cwd=ROOT, env=env, check=True,
                           stdout=log, stderr=errors)
    else:
        subprocess.run(list(map(str, command)), cwd=ROOT, env=env, check=True)



def llvm(name):
    if shutil.which('xcrun'):
        return ['xcrun', name]
    path = shutil.which(name)
    if not path:
        raise RuntimeError(f'{name} is required from the same LLVM toolchain as the compiler')
    return [path]


def owned(filename):
    path = Path(filename).resolve()
    return any(path.is_relative_to(ROOT / folder) for folder in ('src', 'plugin'))


def sources():
    paths = [p for folder in ('src', 'plugin', 'tests') for p in (ROOT / folder).rglob('*')
             if p.suffix in ('.cpp', '.h')]
    return {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in paths}


def coverage_objects(listing, build):
    # CTest also runs Python now. Its interpreter is not an instrumented D-20
    # object and llvm-cov must never try to read it (or another external tool).
    objects = set()
    for test in listing['tests']:
        command = test.get('command', [])
        if not command:
            continue
        path = Path(command[0]).resolve()
        if path.is_relative_to(build.resolve()) and path.name.removesuffix('.exe') in PUBLIC_TARGETS:
            objects.add(path)
    if not objects:
        raise RuntimeError('No project test binaries found for LLVM coverage')
    return sorted(objects)


def report(build, raw_files, objects, name, runs, frozen):
    if sources() != frozen:
        raise RuntimeError('Source files changed during coverage collection; rebuild and rerun')
    destination = build / 'reports' / name
    destination.mkdir(parents=True, exist_ok=True)
    profile = destination / 'coverage.profdata'
    run(llvm('llvm-profdata') + ['merge', '-sparse', *raw_files, '-o', profile])
    args = [objects[0], *[f'-object={p}' for p in objects[1:]], f'-instr-profile={profile}']
    exported = destination / 'coverage.json'
    run(llvm('llvm-cov') + ['export', '--num-threads=1', *args], output=exported)
    debug = destination / 'mapping-debug.txt'
    run(llvm('llvm-cov') + ['export', '--dump', '--num-threads=1', *args], output=debug)
    diagnostics = debug.with_name(debug.name + '.stderr.log').read_text()
    mismatches = [line for line in diagnostics.splitlines() if line.startswith('hash-mismatch:')]
    # Apple LLVM emits unused-inline mapping records with hash zero in multiple
    # objects. LLVM deduplicates them against the real mapping; preserve the log.
    # A nonzero mismatch means actual counters and source disagree: never report it.
    if any(not line.endswith('hash = 0x0') for line in mismatches):
        raise RuntimeError('LLVM profile/source mismatch; rebuild before reporting coverage')
    data = json.loads(exported.read_text())
    files = [f for dataset in data['data'] for f in dataset['files'] if owned(f['filename'])]
    # LLVM merges identical mappings across objects; fail rather than double-count.
    names = [f['filename'] for f in files]
    if len(names) != len(set(names)):
        raise RuntimeError('Duplicate owned-file mappings in LLVM export')
    totals = {}
    for metric in ('lines', 'regions', 'functions', 'branches'):
        count = sum(f['summary'][metric]['count'] for f in files)
        covered = sum(f['summary'][metric]['covered'] for f in files)
        totals[metric] = {'count': count, 'covered': covered, 'percent': 100 * covered / count if count else None}
    summary = {'scope': 'Project-owned src/ and plugin/ files only', 'phase': name,
               'runs': runs, 'totals': totals, 'source_sha256': frozen, 'llvm_unused_inline_mapping_diagnostics': len(mismatches),
               'files': {str(Path(f['filename']).relative_to(ROOT)): f['summary'] for f in files}}
    (destination / 'summary.json').write_text(json.dumps(summary, indent=2) + '\n')
    run(llvm('llvm-cov') + ['report', *args, *names], output=destination / 'summary.txt')
    run(llvm('llvm-cov') + ['show', *args, '-format=html', '-show-branches=count',
                          '-show-line-counts-or-regions', f'-output-dir={destination / "html"}', *names],
        output=destination / 'html-generation.log')
    print(name, json.dumps(totals), flush=True)
    return destination


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-dir', type=Path, default=ROOT / 'build/coverage')
    parser.add_argument('--juce-source', type=Path)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--no-build', action='store_true')
    parser.add_argument('--firmware-dir', type=Path)
    parser.add_argument('--preset-dir', type=Path)
    parser.add_argument('--fluxengine', type=Path)
    args = parser.parse_args()
    if bool(args.firmware_dir) != bool(args.preset_dir):
        parser.error('--firmware-dir and --preset-dir must be supplied together')
    build = args.build_dir.resolve()
    build.mkdir(parents=True, exist_ok=True)
    if not args.no_build:
        command = ['cmake', '-S', ROOT, '-B', build, '-DD20_ENABLE_COVERAGE=ON', '-DCMAKE_BUILD_TYPE=RelWithDebInfo']
        if args.juce_source:
            command += [f'-DD20_JUCE_SOURCE_DIR={args.juce_source.resolve()}']
        run(command, output=build / 'configure.log')
        # The identity test reads generated bundle metadata, including on clean builds.
        bundles = {'Darwin': ['D20Emulator_AU', 'D20Emulator_VST3'],
                   'Windows': ['D20Emulator_VST3']}.get(platform.system(), [])
        run(['cmake', '--build', build, '--target', *PUBLIC_TARGETS, *bundles, '-j', args.jobs], output=build / 'build.log')
    frozen = sources()
    stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S') + f'-{os.getpid()}'
    unit = build / 'profiles' / stamp / 'unit'
    integration = unit.parent / 'integration'
    unit.mkdir(parents=True)
    integration.mkdir()
    env = os.environ.copy()
    env['LLVM_PROFILE_FILE'] = str(unit / '%m-%p.profraw')
    run(['ctest', '--test-dir', build, '--output-on-failure'], env=env, output=unit.parent / 'ctest.log')
    listing = json.loads(subprocess.check_output(['ctest', '--test-dir', str(build), '--show-only=json-v1'], text=True))
    objects = coverage_objects(listing, build)
    unit_files = sorted(unit.glob('*.profraw'))
    if not unit_files:
        raise RuntimeError('No LLVM profiles produced; verify the coverage build configuration')
    report(build, unit_files, objects, 'unit', ['Public CTest; owned-ROM test explicitly skipped without arguments'], frozen)
    if args.firmware_dir:
        env['LLVM_PROFILE_FILE'] = str(integration / '%m-%p.profraw')
        if args.fluxengine:
            env['D20_TEST_FLUXENGINE'] = str(args.fluxengine.resolve())
        for executable in ('D20ShellTest', 'D20MidiOutputTest'):
            run([build / 'plugin' / executable, args.firmware_dir.resolve(), args.preset_dir.resolve()],
                env=env, output=unit.parent / f'{executable}.log')
        report(build, unit_files + sorted(integration.glob('*.profraw')), objects, 'combined',
               ['Public CTest', 'Actual processor with verified private ROMs',
                'Firmware MIDI/Tools comparison', 'FluxEngine integration' if args.fluxengine else 'FluxEngine not requested'], frozen)
    print('Reports:', build / 'reports', flush=True)


if __name__ == '__main__':
    main()
