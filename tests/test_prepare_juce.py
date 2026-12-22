import hashlib
import json
from pathlib import Path
import shutil
import tempfile
import unittest
from unittest.mock import patch

from tools import prepare_juce as juce


class PrepareJuceTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.source, self.output = self.root / 'upstream', self.root / 'prepared'
        self.patches = self.root / 'patches'
        shutil.copytree(juce.PATCHES, self.patches)
        basic = 'modules/juce_audio_basics/midi/'
        devices = 'modules/juce_audio_devices/midi_io/'
        self.standalone_header = 'modules/juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h'
        self.files = {
            basic + 'juce_MidiDataConcatenator.h': 'return std::byte (0xf8) <= byte && byte <= std::byte (0xfe);\nclass MidiDataConcatenator\n{\n};\n',
            'modules/juce_core/containers/juce_Array.h': '    inline ElementType* getRawDataPointer() noexcept\n',
            basic + 'ump/juce_UMPDispatcher.h': 'class BytestreamToUMPDispatcher\n{\n};\n',
            basic + 'ump/juce_UMPMidi1ToBytestreamTranslator.h': 'class SingleGroupMidi1ToBytestreamTranslator\n{\n};\n',
            devices + 'juce_MidiDevices.h': '    void start();\n    virtual ~MidiInputCallback()  = default;\n',
            devices + 'juce_MidiDevices.cpp': '    void start()\n    { }\n        connection.addConsumer (*this);\nMidiInput::MidiInput() = default;\n',
            self.standalone_header: (
                """            MemoryBlock data;
            processor->getStateInformation (data);

            settings->setValue ("filterState", data.toBase64Encoding());
            MemoryBlock data;

            if (data.fromBase64Encoding (settings->getValue ("filterState")) && data.getSize() > 0)
                processor->setStateInformation (data.getData(), (int) data.getSize());
    void resetToDefaultState()
    {
            if (! fc.getResult().replaceWithData (data.getData(), data.getSize()))
"""
                'namespace juce\n{\n'
                '            if (fc.getResult().loadFileAsData (data))\n'
                '            {\n'
                '                processor->setStateInformation (data.getData(), (int) data.getSize());\n'
                '            }\n}\n'
            ),
        }
        for name, text in self.files.items():
            path = self.source / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding='utf-8', newline='\n')
        self.write_hashes()
        self.mock = patch.object(juce, 'PATCHES', self.patches)
        self.mock.start()
        self.addCleanup(self.mock.stop)

    def write_hashes(self):
        hashes = {n: hashlib.sha256(t.encode()).hexdigest() for n, t in self.files.items()}
        (self.patches / 'upstream-sha256.json').write_text(json.dumps(hashes), encoding='utf-8')

    def test_private_copy_leaves_upstream_unchanged_and_reuses_checked_cache(self):
        result = juce.prepare(self.source, self.output)
        self.assertEqual(result['policy'], 'D20-4096-v1')
        for name, original in self.files.items():
            self.assertEqual(juce.read_text(self.source / name), original)
            self.assertNotEqual(juce.read_text(self.output / name), original)
        standalone = juce.read_text(self.output / self.standalone_header)
        for hook in ('readStateFile', 'saveResume', 'restoreResume', 'canReset'):
            self.assertEqual(standalone.count('d20::' + hook), 1)
        self.assertNotIn('loadFileAsData', standalone)
        self.assertIn('d20::loadStandaloneStateFile (*processor, data, fc.getResult())', standalone)
        marker = self.output / '.d20-sysex-patch.json'
        before = marker.stat().st_mtime_ns
        (self.patches / '.DS_Store').write_bytes(b'\xff\x00Finder metadata')
        self.assertEqual(juce.prepare(self.source, self.output), result)
        self.assertEqual(marker.stat().st_mtime_ns, before)

    def test_copy_keeps_nested_juce_build_modules(self):
        module = Path('extras/Build/CMake/JUCEModuleSupport.cmake')
        generated = self.source / 'build'
        generated.mkdir()
        (generated / 'CMakeCache.txt').write_text('local build', encoding='utf-8')
        module_source = self.source / module
        module_source.parent.mkdir(parents=True)
        module_source.write_text('# JUCE modules', encoding='utf-8')

        juce.prepare(self.source, self.output)

        self.assertFalse((self.output / 'build').exists())
        self.assertEqual((self.output / module).read_text(encoding='utf-8'), '# JUCE modules')

    def test_modified_upstream_rejected_without_touching_prepared_copy(self):
        juce.prepare(self.source, self.output)
        marker = (self.output / '.d20-sysex-patch.json').read_bytes()
        (self.source / next(iter(self.files))).write_text('changed', encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'source mismatch'):
            juce.prepare(self.source, self.output)
        self.assertEqual((self.output / '.d20-sysex-patch.json').read_bytes(), marker)

    def test_line_endings_portable_and_tampered_output_rebuilt(self):
        for name, text in self.files.items():
            (self.source / name).write_bytes(text.replace('\n', '\r\n').encode())
        first = juce.prepare(self.source, self.output)
        victim = self.output / next(iter(self.files))
        victim.write_text('tampered', encoding='utf-8')
        second = juce.prepare(self.source, self.output)
        self.assertEqual(first, second)
        self.assertNotEqual(juce.read_text(victim), 'tampered')

    def test_unknown_destination_is_preserved(self):
        self.output.mkdir()
        sentinel = self.output / 'personal.txt'
        sentinel.write_text('keep')
        with self.assertRaisesRegex(ValueError, 'without its preparation marker'):
            juce.prepare(self.source, self.output)
        self.assertEqual(sentinel.read_text(), 'keep')

    def test_patch_failure_is_transactional(self):
        juce.prepare(self.source, self.output)
        marker = (self.output / '.d20-sysex-patch.json').read_bytes()
        name = next(iter(self.files))
        self.files[name] = self.files[name].replace('return std::byte (0xf8) <= byte && byte <= std::byte (0xfe);', 'changed anchor')
        (self.source / name).write_text(self.files[name], encoding='utf-8')
        self.write_hashes()
        with self.assertRaisesRegex(ValueError, 'anchor changed'):
            juce.prepare(self.source, self.output)
        self.assertEqual((self.output / '.d20-sysex-patch.json').read_bytes(), marker)
        self.assertFalse(list(self.root.glob('.d20-juce-*')))
