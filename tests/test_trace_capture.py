import json
import unittest
from tools.trace_capture import read_capture, export_html


class CaptureTests(unittest.TestCase):
    def capture(self, **changes):
        state = dict(type='state', time_ms=1, lcd=[32]*32, glyphs=[0]*64)
        state.update(changes)
        return 'ROM verified\n' + json.dumps(state) + '\n' + json.dumps(dict(type='end', message='Boundary'))

    def test_valid_capture_keeps_lcd_bytes(self):
        self.assertEqual(read_capture(self.capture(lcd=[0, 255]+[32]*30))[0]['lcd'][:2], [0,255])

    def test_ready_snapshot_is_complete(self):
        text = self.capture().replace('"type": "end"', '"type": "ready"')
        self.assertEqual(read_capture(text)[-1]['type'], 'ready')

    def test_rejects_invalid_lcd_or_glyph_data(self):
        for changes in [dict(lcd=[]), dict(glyphs=[0]*63), dict(lcd=[256]*32), dict(lcd=[True]*32)]:
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                read_capture(self.capture(**changes))

    def test_rejects_truncated_and_backward_capture(self):
        with self.assertRaises(ValueError):
            read_capture(self.capture().splitlines()[1])
        states = [json.loads(self.capture().splitlines()[1]) for _ in range(2)]
        states[0]['time_ms'] = 10
        with self.assertRaises(ValueError):
            read_capture('\n'.join(map(json.dumps, states)))

    def test_html_embedding_cannot_close_script(self):
        rendered = export_html([dict(message='</script>')], 'const capture=/*CAPTURE*/[];')
        self.assertNotIn('</script>', rendered)
        self.assertIn('\\u003c', rendered)
