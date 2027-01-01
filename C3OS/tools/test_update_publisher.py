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
        self.context = contextlib.ExitStack()
        self.addCleanup(self.context.close)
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

    def repository(self, prefix=""):
        tmp = Path(self.context.enter_context(tempfile.TemporaryDirectory()))
        self.repo = tmp / "repo"
        self.repo.mkdir()
        self.remote = tmp / "offline.git"
        self.git("init", "-b", "main")
        self.git("config", "user.email", "local@example.invalid")
        self.git("config", "user.name", "Publisher Test")
        self.git("config", "core.autocrlf", "true")
        for path in (*self.files, pub.PREFS, *pub.TOOLS):
            self.put(prefix + path, b"return true\n")
        self.put(pub.WORKFLOW, b"name: Test\n")
        self.put(prefix + pub.MANIFEST, pub.encode({"ver": "1.1.0011b", "updates_file": []}))
        self.put("shared/tracked.txt", b"initial\n")
        self.context.enter_context(contextlib.redirect_stdout(io.StringIO()))
        self.context.enter_context(patch.object(pub, "check_boot"))
        self.context.enter_context(patch.dict(os.environ, GITHUB_REF_NAME=""))
        self.context.enter_context(patch.object(pub, "PROJECT_ROOT", self.repo / prefix))
        return self.commit("base")

    def git(self, *args):
        return pub.git(*args, repo=self.repo)

    def put(self, path, content):
        dest = self.repo / path
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(content)

    def commit(self, message):
        self.git("add", ".")
        self.git("commit", "-m", message)
        return self.git("rev-parse", "HEAD")

    def publish_legacy_fixture(self, base):
        self.put("data/init.lua", b"-- legacy change\nreturn true\n")
        tree = pub.snapshot(self.repo, ["data"])
        files = pub.read_files(tree, self.repo)
        del files[pub.PREFS]
        release = pub.make_release(self.repo, base, tree, files, self.info)
        self.git("reset", "--hard", release)
        return release

    def migrate(self):
        (self.repo / "C3OS").mkdir()
        self.git("mv", "data", "tools", "docs", "C3OS/")
        if (self.repo / pub.VERSION).exists():
            self.git("mv", "releases", "C3OS/")
        migrated = self.commit("migrate to monorepo")
        self.context.enter_context(patch.object(pub, "PROJECT_ROOT", self.repo / "C3OS"))
        return migrated

    def test_legacy_and_migrated_pin(self):
        base = self.repository()
        legacy = self.publish_legacy_fixture(base)
        manifest, pin = pub.previous(legacy, self.repo)
        self.assertEqual(pub.project_prefix(self.repo, pin), "")
        self.assertIn(f"/{pin}/data/", manifest["updates_file"][0]["url"])
        with patch.dict(os.environ, GITHUB_REF_NAME="publish/legacy"):
            pub.ci()
        migrated = self.migrate()
        self.assertEqual(pub.previous(migrated, self.repo), (manifest, pin))
        self.assertEqual(pub.data_changes(self.repo, pin, migrated), {pub.MANIFEST: "M"})
        pub.ci()
        self.put("C3OS/data/init.lua", b"-- monorepo change\nreturn true\n")
        tree = pub.snapshot(self.repo, ["C3OS/data"])
        self.assertEqual(pub.project_prefix(self.repo, tree), "C3OS/")
        expected = {pub.MANIFEST: "M", "data/init.lua": "M"}
        self.assertEqual(pub.data_changes(self.repo, pin, tree), expected)
        self.assertEqual(pub.data_changes(self.repo, tree, pin), expected)

    def test_unpinned_baseline_before_move_and_staged_preview(self):
        base = self.repository()
        self.put("data/init.lua", b"-- after the old manifest\nreturn true\n")
        self.commit("change Lua after baseline")
        migrated = self.migrate()
        self.assertEqual(pub.previous(migrated, self.repo)[1], base)
        self.put("shared/tracked.txt", b"staged\n")
        self.git("add", "shared/tracked.txt")
        index_before = self.git("write-tree")
        with contextlib.redirect_stdout(io.StringIO()) as output:
            pub.prepare(detail=True)
        self.assertIn("[M]", output.getvalue())
        self.assertNotIn("[D]", output.getvalue())
        self.assertEqual(self.git("write-tree"), index_before)

    def test_monorepo_ci_checks_legacy_channel(self):
        base = self.repository("C3OS/")
        pub.ci()
        files = pub.read_files(base, self.repo)
        del files[pub.PREFS]
        release = pub.make_release(self.repo, base, base, files, self.info)
        self.git("reset", "--hard", release)
        with patch.dict(os.environ, GITHUB_REF_NAME="publish/monorepo"):
            pub.ci()
        legacy = json.loads(pub.blob(release, pub.MANIFEST, repo=self.repo))
        legacy["updates_config"]["url"] = legacy["updates_config"]["url"].replace(
            "/releases/", "/C3OS/releases/")
        self.put(pub.MANIFEST, pub.encode(legacy))
        self.commit("wrong OTA channel URL")
        with self.assertRaisesRegex(pub.Stop, "Manifest kompatibilitas"):
            pub.ci()

    def test_local_monorepo_publishing(self):
        legacy = self.repository()
        self.publish_legacy_fixture(legacy)
        self.migrate()
        self.put(pub.MANIFEST, (self.repo / "C3OS" / pub.MANIFEST).read_bytes())
        base = self.commit("preserve OTA channel during migration")
        pub.ci()
        self.git("init", "--bare", str(self.remote))
        self.git("remote", "add", "origin", str(self.remote))
        self.git("push", "origin", "main")

        def remote_head():
            return pub.git("rev-parse", "main", repo=self.remote)

        project = "C3OS/"
        self.put(project + "data/init.lua", b"-- new init\r\nreturn true\r\n")
        self.put(project + "data/commands/new name.lua", b"return true\r\n")
        self.put(pub.WORKFLOW, b"name: Monorepo\n")
        self.put("shared/tracked.txt", b"local edit\n")
        self.put("ESP8266C3/private.txt", b"never upload")
        self.put("C3OS/docs/notes.txt", b"local notes")
        # Keep stable's production remote URL guard enabled. Only the test
        # substitutes its result, and all Git transport targets are local.
        with self.assertRaisesRegex(pub.Stop, "URL origin"):
            pub.stable()
        with patch.object(pub, "stable", side_effect=remote_head):
            self.put(project + "data/private.txt", b"never upload")
            with self.assertRaisesRegex(pub.Stop, "di luar paket"):
                pub.prepare(publish=True, ask=lambda _: "Test")
            (self.repo / project / "data/private.txt").unlink()
            self.put("data/init.lua", b"local collision\n")
            with self.assertRaisesRegex(pub.Stop, "lokal berubah"):
                pub.prepare(publish=True, ask=lambda _: "Test")
            (self.repo / "data/init.lua").unlink()
            with patch.object(pub, "promote") as promote:
                pub.prepare(publish=True, ask=lambda _: "NO")
                promote.assert_not_called()
                self.assertEqual(self.git("for-each-ref", pub.PENDING), "")
                pub.prepare(publish=True, ask=lambda prompt: "KIRIM" if "KIRIM" in prompt else "Test")
                promote.assert_called_once()
            release = self.git("rev-parse", pub.PENDING)
            self.assertEqual(self.git("rev-parse", "HEAD"), base)
            self.assertEqual(self.git("diff", "--cached", "--name-only"), "")
            self.assertEqual(pub.blob(release, pub.WORKFLOW, repo=self.repo), b"name: Monorepo\n")
            self.assertEqual(pub.blob(release, "shared/tracked.txt", repo=self.repo), b"initial\n")
            self.assertNotIn("private.txt", self.git("ls-tree", "-r", "--name-only", release))
            self.assertNotIn("notes.txt", self.git("ls-tree", "-r", "--name-only", release))
            for prefix in (project, ""):
                manifest = json.loads(pub.blob(release, prefix + pub.MANIFEST, repo=self.repo))
                pin = self.git("rev-parse", release + "^")
                self.assertEqual(manifest["commit"], pin)
                self.assertEqual(manifest["updates_config"]["url"], f"{pub.RAW}/{pin}/{prefix}{pub.VERSION}")
                for row in manifest["updates_file"]:
                    path = prefix + "data" + row["local_path"]
                    raw = pub.blob(pin, path, repo=self.repo)
                    self.assertEqual(row["url"], f"{pub.RAW}/{pin}/{pub.quote(path)}")
                    self.assertEqual(pub.hashlib.sha256(raw).hexdigest(), row["sha256"])
                    self.assertEqual(len(raw), row["size"])
                    self.assertNotIn(b"\r", raw)
            with pub.index(self.repo, release) as env:
                pub.add_blob(self.repo, env, "private.txt", b"never upload")
                tree = pub.git("write-tree", env=env, repo=self.repo)
            forged = self.git("commit-tree", tree, "-p", pin, "-m", "out of scope")
            with self.assertRaisesRegex(pub.Stop, "di luar daftar rilis"):
                pub.promote(forged)
            branch = "publish/" + forged[:16]
            self.assertEqual(pub.git("for-each-ref", f"refs/heads/{branch}", repo=self.remote), "")
            with patch.object(pub, "check_actions", side_effect=pub.Stop("CI failed")):
                with self.assertRaisesRegex(pub.Stop, "CI failed"):
                    pub.promote(release)
            self.assertEqual(remote_head(), base)
            with patch.object(pub, "check_actions"):
                pub.promote(release, ask=lambda _: "NO")
                self.assertEqual(remote_head(), base)
                pub.promote(release, ask=lambda _: "RILIS 1.1.0013b")
        self.assertEqual(remote_head(), release)
        self.assertEqual(self.git("rev-parse", "HEAD"), release)
        self.assertEqual(self.git("for-each-ref", pub.PENDING), "")
        self.assertEqual(self.git("status", "--porcelain").splitlines(),
                         [" M shared/tracked.txt", "?? C3OS/docs/notes.txt", "?? ESP8266C3/"])
        with patch.dict(os.environ, GITHUB_REF_NAME="publish/test"):
            pub.ci()
        self.put(project + "data/init.lua", b"-- next release\nreturn true\n")
        with patch.object(pub, "stable", side_effect=remote_head), patch.object(pub, "promote") as promote:
            pub.prepare(publish=True, ask=lambda prompt: "KIRIM" if "KIRIM" in prompt else "Next")
            promote.assert_called_once()
        (self.repo / project / "data/commands/new name.lua").unlink()
        with self.assertRaisesRegex(pub.Stop, "Penghapusan Lua"):
            pub.prepare()


if __name__ == "__main__":
    unittest.main()
