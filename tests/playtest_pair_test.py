"""The local listing mirror and the UDP relay have different lifetimes."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import playtest_pair as pair


class PairTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        root = Path(temporary.name)
        self.host = root / "host"
        self.host.mkdir()
        self.guest = root / "guest"
        self.guest.mkdir()
        self.udp = Mock()
        self.udp.getsockname.return_value = (pair.IP, 17171)
        self.link = pair.Link(self.udp, "wifi", 193)
        self.file = self.host / "123456.room"
        self.file.write_text(json.dumps(dict(game="ogan", port=12345, access=2, room=123456)))
        self.mirror()

    def mirror(self):
        pair.mirror(self.link, self.host, self.guest)

    @patch.object(pair.select, "select")
    @patch.object(pair.time, "monotonic")
    def test_close_reaches_guest_after_listing_disappears(self, clock, _wait):
        guest = (pair.IP, 18282)
        changed = self.guest / self.file.name
        room = json.loads(changed.read_text())
        self.assertEqual((room["access"], room["port"]), (2, 17171))
        self.assertEqual(self.link.host, (pair.IP, 12345))
        self.link.guest = guest
        self.udp.recvfrom.side_effect = [(b"host closed", self.link.host), BlockingIOError, BlockingIOError]
        clock.return_value = 10
        self.link.pump()
        self.file.unlink()
        self.mirror()
        self.assertFalse(changed.exists())
        self.udp.sendto.assert_not_called()
        clock.return_value += .2
        self.link.pump()
        self.udp.sendto.assert_called_once_with(b"host closed", guest)
        clock.return_value += .4
        self.mirror()
        self.assertIsNone(self.link.host)

    def test_new_room_discards_packets_and_old_route(self):
        self.link.pending.append((10, 1, (pair.IP, 12345), b"previous session"))
        self.link.guest = (pair.IP, 18282)
        self.file.unlink()
        self.mirror()
        (self.host / "456789.room").write_text(json.dumps(dict(game="ogan", port=54321)))
        self.mirror()
        self.assertEqual(self.link.host, (pair.IP, 54321))
        self.assertIsNone(self.link.guest)
        self.assertFalse(self.link.pending)


if __name__ == "__main__":
    unittest.main()
