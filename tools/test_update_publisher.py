"""Publisher tests have no network, GitHub credentials or hardware requirements."""
import contextlib
import io
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import update_publisher as pub


class PublisherTests(unittest.TestCase):
    def setUp(self):
        self.files = {name: b"return true\n" for name in pub.REQUIRED}
        self.info = pub.metadata({"ver": "1.1.0011b"}, "Test")

    def test_direct_usb(self):
        devices = [{"port": "COM5", "hwid": "USB VID:PID=303A:1001"},
                   {"port": "COM7", "hwid": "USB VID:PID=1A86:7523"},
                   {"port": "COM9", "hwid": "USB VID:PID=2E8A:000A"}]
        with patch.object(Path, "is_file", return_value=True), patch.object(
                pub.subprocess, "check_output", return_value=json.dumps(devices)) as detect, patch.object(
                pub.subprocess, "run") as run:
            for choice in ("3", "1", "2", "12", "13", "23", "123"):
                pub.upload_usb(dict.fromkeys(choice, ""))
                args = run.call_args.kwargs
                self.assertEqual(args["stdin"], pub.subprocess.DEVNULL)
                env = args["env"]
                self.assertEqual(env["C3_PUBLISH_BOARDS"], choice)
                self.assertEqual(env["C3_DIRECT_UPLOAD"], "1")
                if choice == "3":
                    detect.assert_not_called()
                for k, port in (("1", "COM5"), ("2", "COM7")):
                    if k in choice:
                        self.assertEqual(env["C3_PORT_" + k], port)
            pub.upload_usb({"1": "8", "2": "com6"})
            self.assertEqual(run.call_args.kwargs["env"]["C3_PORT_1"], "COM8")
            run.reset_mock()
            detect.return_value = json.dumps(devices + [devices[1] | {"port": "COM8"}])
            for invalid in ({}, {"4": ""}, {"1": "COM5", "2": "5"}, {"2": ""}):
                with self.assertRaises(pub.Stop):
                    pub.upload_usb(invalid)
            run.assert_not_called()

    def test_version_and_hashes(self):
        self.assertEqual(self.info["ver"], "1.1.0012b")
        self.files["data/commands/hi there.lua"] = b"abc"
        release = pub.build_manifest(self.info, "a"*40, self.files)
        entry = release["updates_file"][0]
        self.assertEqual(entry["size"], 3)
        self.assertIn("hi%20there.lua", entry["url"])
        self.assertNotIn("/main/", entry["url"])
        self.assertEqual(entry["sha256"], pub.hashlib.sha256(b"abc").hexdigest())

    def test_reject_invalid(self):
        for path in ("data/cfg/user_prefs.lua", "data/lib/../x.lua", "data/security/other.lua",
                     "data/systemd//evil.lua", "data/lib/a.exe"):
            with self.assertRaises(pub.Stop):
                pub.build_manifest(self.info, "a"*40, {**self.files, path:b"test"})
        for value in (b"", b"x"*262145):
            with self.assertRaises(pub.Stop):
                pub.build_manifest(self.info,"a"*40,{**self.files,"data/init.lua":value})
        with self.assertRaises(pub.Stop):
            pub.build_manifest(self.info, "a"*40, {})
        with self.assertRaises(pub.Stop):
            pub.build_manifest(self.info, "a"*40, {**self.files, **{
                f"data/lib/{i}.lua": b"return 1" for i in range(20)}})
        with self.assertRaises(pub.Stop):
            pub.version_after("bad")

    def test_candidate_and_promotion(self):
        with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stdout(io.StringIO()):
            root = Path(tmp)/"repo"
            remote = Path(tmp)/"offline.git"
            root.mkdir()
            with patch.object(pub,"ROOT",root):
                git=pub.git
                git("init","-b","main")
                git("config","user.email","local@example.invalid")
                git("config","user.name","Publisher Test")
                git("config","core.autocrlf","true")
                git("init","--bare",str(remote))
                git("remote","add","origin",str(remote))
                def put(name, content):
                    p=root/name
                    p.parent.mkdir(parents=True,exist_ok=True)
                    p.write_bytes(content)
                for name in (*pub.TOOLS, pub.PREFS, *self.files):
                    put(name,b"return true\n")
                put(pub.MANIFEST,b'{"ver":"1.1.0011b","updates_file":[]}\n')
                git("add",".")
                git("commit","-m","base")
                git("push","origin","main")
                base=git("rev-parse","HEAD")
                put("data/init.lua",b"return false\r\nreturn true\r\n")
                put("data/commands/new.lua",b"print('added')\r\n")
                put("private.txt",b"never upload")
                tree=pub.snapshot(root,["data",*pub.TOOLS])
                rows=pub.changes(root,base,tree,["data"],True)
                self.assertEqual(rows,{"data/init.lua":"M","data/commands/new.lua":"A"})
                self.assertEqual(git("diff","--cached","--name-only"),"")
                files=pub.read_files(tree)
                del files[pub.PREFS]
                release=pub.make_release(base,tree,files,self.info)
                git("update-ref",pub.PENDING,release)
                self.assertEqual(git("rev-parse","HEAD"),base)
                self.assertNotIn("private.txt",git("ls-tree","-r","--name-only",release))
                manifest=json.loads(pub.blob(release,pub.MANIFEST))
                self.assertEqual(manifest["commit"],git("rev-parse",release+"^"))
                for row in manifest["updates_file"]:
                    raw=pub.blob(release,"data"+row["local_path"])
                    self.assertEqual(pub.hashlib.sha256(raw).hexdigest(),row["sha256"])
                    self.assertNotIn(b"\r",raw)
                with patch.object(pub,"stable",return_value=base):
                    with patch.object(pub,"check_actions",side_effect=pub.Stop("CI failed")):
                        self.assertRaises(pub.Stop,pub.promote,release)
                    self.assertEqual(git("rev-parse","main",repo=remote),base)
                    with patch.object(pub,"check_actions"), patch("builtins.input",return_value="NO"):
                        pub.promote(release)
                    self.assertEqual(git("rev-parse","main",repo=remote),base)
                    with patch.object(pub,"check_actions"), patch("builtins.input",return_value="RILIS 1.1.0012b"):
                        pub.promote(release)
                self.assertEqual(git("rev-parse","main",repo=remote),release)
                self.assertEqual(git("status","--porcelain"),"?? private.txt")
                with patch.object(pub,"check_boot"), patch.dict(os.environ,GITHUB_REF_NAME="publish/test"):
                    pub.ci()
                (root/"data/commands/new.lua").unlink()
                deleted=pub.snapshot(root,["data"])
                self.assertEqual(pub.changes(root,release,deleted,["data"],False),{"data/commands/new.lua":"D"})
                with patch.object(pub,"check_boot"):
                    self.assertRaises(pub.Stop,pub.validate,deleted,manifest)


if __name__=="__main__":
    unittest.main()
