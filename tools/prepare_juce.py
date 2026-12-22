"""Prepare a private, checked JUCE 8.0.15 tree for bounded D-20 MIDI input."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PATCHES = ROOT / 'patches/juce-8.0.15'


def read_text(path):
    return path.read_text(encoding='utf-8')


def write_text(path, content):
    path.write_text(content, encoding='utf-8', newline='\n')


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError('JUCE patch anchor changed; refusing an ambiguous patch')
    return text.replace(old, new, 1)


def replace_class(text, name, replacement):
    start = text.index('class ' + name + '\n')
    end = text.index('\n};', start) + len('\n};')
    return text[:start] + replacement.rstrip() + text[end:]


def prepare(source, output):
    source, output = source.resolve(), output.resolve()
    if source == output or output.is_relative_to(source) or source.is_relative_to(output):
        raise ValueError('Use separate upstream and build-copy JUCE directories')
    expected = json.loads(read_text(PATCHES / 'upstream-sha256.json'))
    for name, sha in expected.items():
        content = read_text(source / name)
        if hashlib.sha256(content.encode()).hexdigest() != sha:
            raise ValueError(f'JUCE 8.0.15 source mismatch: {name}; use the pinned, unmodified release')
    inputs = {p.name: hashlib.sha256(read_text(p).encode()).hexdigest() for p in sorted(PATCHES.iterdir())
              if p.is_file() and not p.name.startswith('.')}
    inputs['prepare-script'] = hashlib.sha256(read_text(Path(__file__)).encode()).hexdigest()
    fingerprint = hashlib.sha256(json.dumps(inputs, sort_keys=True).encode()).hexdigest()
    marker = output / '.d20-sysex-patch.json'
    if marker.exists():
        saved = json.loads(read_text(marker))
        if saved.get('fingerprint') == fingerprint and saved.get('upstream') == str(source) and set(saved.get('patched_files', {})) == set(expected) and all(
                (output / name).is_file() and not (output / name).is_symlink() and hashlib.sha256((output / name).read_bytes()).hexdigest() == sha
                for name, sha in saved.get('patched_files', {}).items()):
            return saved
        # Delete only a previously prepared tree, never an arbitrary directory.
        if saved.get('policy') != 'D20-4096-v1':
            raise ValueError('Refusing to replace an unrecognized JUCE output tree')
    elif output.exists():
        raise ValueError('JUCE output directory exists without its preparation marker')
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.d20-juce-', dir=output.parent) as scratch:
        stage = Path(scratch) / 'tree'
        saved = patch_tree(source, stage, expected, fingerprint)
        if output.exists():
            # A recipe/documentation-only change need not recompile unchanged
            # module contents. Preserve timestamps only after comparing bytes.
            for name in expected:
                old, new = output / name, stage / name
                if old.is_file() and not old.is_symlink() and old.read_bytes() == new.read_bytes():
                    shutil.copystat(old, new)
            shutil.rmtree(output)
        stage.rename(output)
        return saved


def patch_tree(source, output, expected, fingerprint):
    def ignore_copy_entries(directory, names):
        ignored = {name for name in names if name in {'.git', '.DS_Store'}}
        # JUCE uses extras/Build for its CMake modules on every platform.
        if Path(directory) == source:
            ignored.update(name for name in names if name.casefold() == 'build')
        return ignored

    shutil.copytree(source, output, ignore=ignore_copy_entries)
    array_header = output / 'modules/juce_core/containers/juce_Array.h'
    write_text(array_header, replace_once(read_text(array_header),
        '    inline ElementType* getRawDataPointer() noexcept',
        '    // D-20: inspect preallocated storage without growing it on the audio thread.\n'
        '    int getStorageCapacity() const noexcept { return values.capacity(); }\n\n'
        '    inline ElementType* getRawDataPointer() noexcept'))
    basic = output / 'modules/juce_audio_basics/midi'
    path = basic / 'juce_MidiDataConcatenator.h'
    text = replace_class(read_text(path), 'MidiDataConcatenator',
                         read_text(PATCHES / 'BoundedSysex.h') + '\n' +
                         read_text(PATCHES / 'MidiDataConcatenator.h'))
    # System Reset is a real-time byte, including when interleaved with SysEx.
    text = replace_once(text, 'return std::byte (0xf8) <= byte && byte <= std::byte (0xfe);',
                              'return std::byte (0xf8) <= byte;')
    write_text(path, text)
    for filename, name in [('juce_UMPDispatcher.h', 'BytestreamToUMPDispatcher'),
                           ('juce_UMPMidi1ToBytestreamTranslator.h', 'SingleGroupMidi1ToBytestreamTranslator')]:
        path = basic / 'ump' / filename
        write_text(path, replace_class(read_text(path), name, read_text(PATCHES / (name + '.h'))))
    devices = output / 'modules/juce_audio_devices/midi_io'
    path = devices / 'juce_MidiDevices.h'
    text = read_text(path)
    text = replace_once(text, '    void start();',
        '    // D-20: call with the sender stopped; clears this client\'s partial assembly.\n'
        '    void resetPendingSysex();\n    void start();')
    text = replace_once(text, '    virtual ~MidiInputCallback()  = default;',
        '    virtual ~MidiInputCallback()  = default;\n'
        '    // D-20 private JUCE extension; called on the MIDI input thread.\n'
        '    virtual void handleSysexInputError (MidiInput*, const String&) {}')
    write_text(path, text)
    path = devices / 'juce_MidiDevices.cpp'
    text = read_text(path)
    text = replace_once(text, '    void start()\n',
        '    void resetPendingSysex()\n    {\n'
        '        const SpinLock::ScopedLockType lock { spinLock };\n'
        '        converter.reset();\n    }\n\n    void start()\n')
    text = replace_once(text, '        connection.addConsumer (*this);',
        '        converter.translator.setD20SysexCallbacks (\n'
        '            [this] (const uint8* data, int size, double time)\n'
        '            {\n'
        '                callbacks.call ([&] (MidiInputCallback& cb) { cb.handlePartialSysexMessage (owner, data, size, time); });\n'
        '            },\n'
        '            [this] (const char* reason)\n'
        '            {\n'
        '                callbacks.call ([&] (MidiInputCallback& cb) { cb.handleSysexInputError (owner, String (reason)); });\n'
        '            });\n'
        '        connection.addConsumer (*this);')
    text = replace_once(text, 'MidiInput::MidiInput() = default;',
        'void MidiInput::resetPendingSysex() { pimpl->resetPendingSysex(); }\n\nMidiInput::MidiInput() = default;')
    write_text(path, text)
    path = output / 'modules/juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h'
    text = replace_once(read_text(path), 'namespace juce\n{',
                        'namespace d20 {\n'
                        'bool saveResume (juce::AudioProcessor&, juce::PropertySet&);\n'
                        'void restoreResume (juce::AudioProcessor&, const juce::String&);\n'
                        'bool canReset (juce::AudioProcessor&);\n'
                        'bool readStateFile (const juce::File&, juce::MemoryBlock&);\n'
                        'void loadStandaloneStateFile (juce::AudioProcessor&, const juce::MemoryBlock&, const juce::File&);\n'
                        '}\n\nnamespace juce\n{')
    text = replace_once(text,
                        '            if (fc.getResult().loadFileAsData (data))\n'
                        '            {\n'
                        '                processor->setStateInformation (data.getData(), (int) data.getSize());',
                        '            if (fc.getResult().loadFileAsData (data))\n'
                        '            {\n'
                        '                d20::loadStandaloneStateFile (*processor, data, fc.getResult());')
    text = replace_once(text, 'if (fc.getResult().loadFileAsData (data))',
                        'if (d20::readStateFile (fc.getResult(), data))')
    text = replace_once(text, """            MemoryBlock data;
            processor->getStateInformation (data);

            settings->setValue ("filterState", data.toBase64Encoding());""",
                        '            d20::saveResume (*processor, *settings);')
    text = replace_once(text, """            MemoryBlock data;

            if (data.fromBase64Encoding (settings->getValue ("filterState")) && data.getSize() > 0)
                processor->setStateInformation (data.getData(), (int) data.getSize());""",
                        '            d20::restoreResume (*processor, settings->getValue ("filterState"));')
    text = replace_once(text, '    void resetToDefaultState()\n    {',
                        '    void resetToDefaultState()\n    {\n'
                        '        if (! d20::canReset (*getAudioProcessor())) return;')
    text = replace_once(text, '            if (! fc.getResult().replaceWithData',
                        '            if (data.getSize() == 0 || ! fc.getResult().replaceWithData')
    write_text(path, text)
    saved = {'policy': 'D20-4096-v1', 'fingerprint': fingerprint, 'upstream': str(source),
             'patched_files': {name: hashlib.sha256((output / name).read_bytes()).hexdigest() for name in expected}}
    write_text(output / '.d20-sysex-patch.json', json.dumps(saved, indent=2) + '\n')
    return saved


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(prepare(args.source, args.output)))
