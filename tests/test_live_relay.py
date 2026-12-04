import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
from tools.probe import run_interactive


class LiveRelayTests(unittest.TestCase):
    def test_rom_prefix_then_control_and_eof(self):
        script = ('import sys; from pathlib import Path; '
                  'rom=sys.stdin.buffer.read(3); command=sys.stdin.buffer.readline(); '
                  'Path(sys.argv[1]).write_bytes(rom+command)')
        for control in (b'quit\n', b''):
            with self.subTest(control=control), tempfile.TemporaryDirectory() as folder:
                output = Path(folder) / 'received.bin'
                source = io.TextIOWrapper(io.BytesIO(control))
                with patch('tools.probe.sys.stdin', source):
                    run_interactive([sys.executable, '-c', script, str(output)], b'ROM')
                self.assertEqual(output.read_bytes(), b'ROM' + control)
