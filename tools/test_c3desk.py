"""Run with python -B tools/test_c3desk.py on a machine with Tk."""
import base64
import unittest
import tempfile
import zlib
from pathlib import Path
from unittest.mock import Mock, patch

from c3desk import Desk, pixels, UPLOAD_BLOCK


class DeskTests(unittest.TestCase):
    def test_tiles(self):
        frame = base64.b64encode(bytes([129]) + bytes(1023))
        data = pixels(frame).split(b"255\n", 1)[1]
        self.assertEqual(len(data), 128 * 64 * 3)
        self.assertEqual(data[:3], data[128*7*3:128*7*3+3])
        self.assertNotEqual(data[:3], data[3:6])
        with self.assertRaises(ValueError):
            pixels(b"AA==")

    def test_session(self):
        app = Desk()
        app.withdraw()
        self.addCleanup(app.destroy)
        usb = app.usb = Mock()
        app.receive("@D READY")
        usb.write.assert_called_with(b"@D HELLO\n")
        usb.read.side_effect = [b"@D OK ", b"1\r\n@D F " + base64.b64encode(bytes(1024)) + b"\n"]
        app.poll()
        self.assertFalse(app.ready)
        app.poll()
        self.assertEqual(app.photo.width(), 512)
        app.key(2)
        usb.write.assert_called_with(b"@D KEY 2\n")
        app.ls("/")
        app.receive("@D I D 0 Apps")
        app.receive("@D END")
        app.ls("/Apps")
        usb.write.assert_called_with(b"@D LS /Apps\n")
        app.receive("@D I F 13 my app.lua")
        app.receive("@D END")
        item, = app.tree.get_children()
        self.assertEqual(app.tree.item(item, "text"), "my app.lua")
        app.receive("@D L 0 0 0 0")
        app.receive("@D L 1 2 3 4")
        self.assertIn("+4", app.activity.get("1.0", "end"))
        app.receive("Boot start")
        self.assertFalse(app.ready)
        app.receive("@D READY")
        app.receive("@D OK 1")
        self.assertTrue(app.ready)
        app.close_port("offline")
        usb.close.assert_called_once()


    def connected(self):
        app = Desk()
        app.withdraw()
        self.addCleanup(app.destroy)
        app.usb = Mock()
        app.receive("@D OK 2")
        return app

    def test_retry_and_listing_recovery(self):
        app = self.connected()
        app.tabs.select(1)
        app.wait_for_device("boot")
        app.service_device(app.next_hello)
        app.service_device(app.next_hello)
        self.assertEqual(app.attempts, 2)
        app.receive("boot log@D OK 2")
        self.assertTrue(app.ready)
        app.usb.write.assert_called_with(b"@D LS /\n")
        app.changed()
        app.receive("@D OK 2")
        self.assertEqual(app.listing, 1)
        app.receive("@D I D 0 Game")
        app.service_device(app.list_deadline + 1)
        self.assertFalse(app.ready)
        self.assertEqual(app.listing, 0)
        app.service_device(app.next_hello)
        app.receive("@D OK 2")
        app.receive("@D I D 0 Game")
        app.receive("@D END")
        self.assertEqual(len(app.tree.get_children()), 1)
        self.assertEqual(app.listing, 0)

    def test_recovery_console_stops_handshake(self):
        app = self.connected()
        app.receive("Boot start")
        app.receive("RCPM 115200 | help")
        app.usb.write.reset_mock()
        app.service_device(app.next_hello + 2)
        app.usb.write.assert_not_called()
        app.receive("@D READY")
        app.usb.write.assert_called_with(b"@D HELLO\n")
        app.receive("@D OK 2")
        self.assertTrue(app.ready)


    def test_lost_oled(self):
        app = self.connected()
        app.service_device(100)
        app.service_device(106)
        self.assertFalse(app.ready)
        app.service_device(app.next_hello)
        app.usb.write.assert_called_with(b"@D HELLO\n")


    def test_binary_upload(self):
        app = self.connected()
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "my app.lua"
            raw = bytes(range(256)) * 4
            path.write_bytes(raw)
            app.path = "/apps"
            app.start_upload(path)
            app.usb.write.assert_called_with(b"@D PUT START 1024 /apps/my app.lua\n")
            for pos in range(0, len(raw), UPLOAD_BLOCK):
                app.receive(f"@D PUT ACK {pos}")
                app.usb.write.assert_called_with(f"@D PUT DATA {pos} ".encode() +
                    base64.b64encode(raw[pos:pos+UPLOAD_BLOCK]) + b"\n")
            app.receive("@D PUT ACK 1024")
            app.usb.write.assert_called_with(f"@D PUT END {zlib.crc32(raw):08x}\n".encode())
            app.receive("@D PUT DONE")
            self.assertIsNone(app.upload)
            app.usb.write.assert_called_with(b"@D LS /apps\n")

    def test_cancel_error_empty(self):
        app = self.connected()
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "empty.bin"
            path.touch()
            app.start_upload(path)
            app.receive("@D PUT ERR Nama sudah dipakai")
            self.assertIn("Nama sudah dipakai", app.note["text"])
            app.start_upload(path)
            app.cancel_upload()
            app.usb.write.assert_called_with(b"@D PUT CANCEL\n")
            app.start_upload(path)
            app.receive("@D PUT ACK 0")
            app.usb.write.assert_called_with(b"@D PUT END 00000000\n")
            app.receive("@D PUT DONE")
            self.assertIsNone(app.upload)

    def test_short_and_duplicate_ack(self):
        app = self.connected()
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "dinorun.ch8"
            raw = bytes(range(256))*2 + bytes(8)
            path.write_bytes(raw)
            app.path = "/Game"
            app.start_upload(path)
            received = bytearray()
            while len(received) < len(raw):
                line = f"@D PUT ACK {len(received)}"
                app.receive(line)
                count = app.usb.write.call_count
                app.receive(line)
                self.assertEqual(app.usb.write.call_count, count)
                packet = app.usb.write.call_args.args[0]
                self.assertLessEqual(len(packet), 256)
                _, _, _, offset, payload = packet.split()
                self.assertEqual(int(offset), len(received))
                data = base64.b64decode(payload)
                received.extend(data if received else data[:63])
            self.assertEqual(received, raw)
            app.receive("@D PUT ACK 520")
            app.receive("@D PUT ACK 520")
            app.usb.write.assert_called_with(f"@D PUT END {zlib.crc32(raw):08x}\n".encode())
            app.receive("@D PUT DONE")
            self.assertIn("CRC32", app.note["text"])
            app.start_upload(path)
            app.receive("@D PUT ACK 999")
            self.assertIn("E_ACK", app.note["text"])
            self.assertIn("/Game/dinorun.ch8", app.log.get("1.0","end"))
            app.usb.write.assert_called_with(b"@D PUT CANCEL\n")


    def test_tasks_snapshot_and_stop(self):
        app = self.connected()
        panel = app.tasks
        app.tabs.select(5)
        app.service_device(2)
        app.usb.write.assert_called_with(b"@D TASKS\n")
        app.receive("@D TM BEGIN 10000 160 423 300000 180000 412 2 9 500 100 1 30000 7 2")
        app.receive("@D TM ROW A7 1000 9000 123 2048 1 Background runStopwatch")
        app.receive("@D TM ROW T2 1000 9000 0 819 0 Blocked usb")
        app.receive("@D TM ROW P2-deadbeef 100 9900 -1 4600 1 Running Clock app\t/prism/images/clock\t100")
        app.receive("@D TM END 3")
        self.assertEqual(panel.cards[0][0]["text"], "42.3%")
        self.assertEqual(panel.rows["A7:1000"].values()[3],"12.3%")
        self.assertEqual(panel.rows["P2-deadbeef:100"].location,"/prism/images/clock")
        panel.table.selection_set("T2:1000")
        panel.controls()
        self.assertTrue(panel.stop.instate(["disabled"]))
        panel.table.selection_set("A7:1000")
        panel.properties()
        self.assertIn("runStopwatch",panel.details["text"])
        with patch("tkinter.messagebox.askyesno", return_value=False):
            panel.end()
        app.usb.write.assert_called_once_with(b"@D TASKS\n")
        with patch("tkinter.messagebox.askyesno", return_value=True):
            panel.end()
        app.usb.write.assert_called_with(b"@D STOP A7 1000\n")
        app.receive("@D TM STOP OK")
        app.receive("@D TM BEGIN 11000 160 300 300000 200000 414 2 10 120500 130 1 30000 8 1")
        app.receive("@D TM ROW P2-deadbeef 100 10900 -1 4600 1 Running Clock app\t/prism/images/clock\t10100")
        app.receive("@D TM END 1")
        self.assertEqual(panel.cards[3][0]["text"],"12.0%")
        self.assertIsNone(panel.pending_stop)
        self.assertNotIn("A7:1000", panel.rows)
        self.assertEqual(panel.rows["P2-deadbeef:100"].cpu,10)
        app.close_port("offline")
        self.assertFalse(panel.rows)

    def test_stop_background_and_force_app(self):
        app = self.connected()
        panel = app.tasks
        app.receive("@D TM BEGIN 20000 160 55 300000 280000 387 1 0 0 0 0 -1 -1 3")
        app.receive("@D TM ROW T8 1000 19000 0 1024 1 Blocked WiFiMonitor")
        app.receive("@D TM ROW T9 1000 19000 0 1024 0 Blocked SerialRecovery")
        app.receive("@D TM ROW A4 10000 10000 42 2050 2 Waiting runSettings")
        app.receive("@D TM END 3")
        with patch("tkinter.messagebox.askyesno", return_value=True) as confirm:
            panel.table.selection_set("T9:1000")
            panel.end()
            confirm.assert_not_called()
            panel.table.selection_set("T8:1000")
            panel.end()
            self.assertIn("background", confirm.call_args.args[1])
            app.usb.write.assert_called_with(b"@D STOP T8 1000\n")
            app.receive("@D TM STOP DENIED")
            panel.table.selection_set("A4:10000")
            panel.controls()
            self.assertEqual(panel.stop["text"], "Force End Task")
            panel.end()
            self.assertIn("paksa", confirm.call_args.args[1])
            app.usb.write.assert_called_with(b"@D STOP FORCE A4 10000\n")

    def test_stop_capability_changes_during_confirmation(self):
        app = self.connected()
        panel = app.tasks
        app.receive("@D TM BEGIN 20000 160 55 300000 280000 387 1 0 0 0 0 -1 -1 1")
        app.receive("@D TM ROW A7 1000 19000 0 1024 1 Parked runSettings")
        app.receive("@D TM END 1")
        panel.table.selection_set("A7:1000")
        app.usb.write.reset_mock()
        def changed(*args, **kwargs):
            panel.rows["A7:1000"].force = True
            return True
        with patch("tkinter.messagebox.askyesno", side_effect=changed):
            panel.end()
        app.usb.write.assert_not_called()

    def test_program_file_properties(self):
        app = self.connected()
        app.receive("@D TM BEGIN 20000 160 55 300000 280000 387 1 0 0 0 0 -1 -1 1")
        app.receive("@D TM ROW A4 10000 10000 42 2050 1 Foreground runChip8\t/Game/Space Test.ch8")
        app.receive("@D TM END 1")
        panel = app.tasks
        panel.table.selection_set("A4:10000")
        panel.properties()
        self.assertIn("/Game/Space Test.ch8", panel.details["text"])
        self.assertIn("160 MHz", panel.details["text"])
        self.assertIn("2,050 byte", panel.details["text"])
        self.assertIsNone(panel.history[3][-1])

    def test_task_partial_and_stale(self):
        app = self.connected()
        panel = app.tasks
        header = "@D TM BEGIN 10000 160 423 300000 180000 412 1 0 0 0 0 -1 -1 2"
        app.receive(header)
        app.receive("@D TM ROW A7 1000 9000 123 2048 1 Foreground runStopwatch")
        app.receive("@D TM END 2")
        self.assertFalse(panel.rows)
        app.receive(header)
        app.receive("@D TM ROW A7 1000 9000 123 2048 1 Foreground runStopwatch")
        app.receive("@D TM END 1")
        panel.table.selection_set("A7:1000")
        panel.fresh = 0
        app.usb.write.reset_mock()
        with patch("tkinter.messagebox.askyesno", return_value=True):
            panel.end()
        app.usb.write.assert_not_called()


    def test_link_rates(self):
        app = self.connected()
        app.sample_links((1, 2, 3, 4), 10)
        app.sample_links((5, 50, 9, 100), 12)
        self.assertEqual(app.series[-1][1], (2, 3))
        app.sample_links((5, 51, 9, 101), 13)
        self.assertEqual(app.series[-1][1], (0, 0))
        app.sample_links((100, 200, 300, 400), 75)
        self.assertEqual(app.series, [(75, None)])
        app.sample_links((0, 0, 0, 0), 76)
        self.assertEqual(app.series, [(76, None)])
        app.close_port("offline")
        self.assertFalse(app.series)

    def test_console(self):
        app = self.connected()
        app.run_rc("fs info")
        app.usb.write.assert_called_with(b"@D RC fs info\n")
        app.receive("@D RC BEGIN")
        app.receive("used=123")
        app.receive("@D RC END")
        self.assertIn("used=123", app.terminal.get("1.0","end"))
        self.assertFalse(app.rc_busy)
        app.receive("@D OK 1")
        app.usb.write.reset_mock()
        app.run_rc("help")
        app.usb.write.assert_not_called()


if __name__ == "__main__":
    unittest.main()
