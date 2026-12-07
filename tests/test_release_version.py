import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


SCRIPT = Path(__file__).resolve().parents[1] / "tools" / "next-release-version.py"


class ReleaseVersionTest(unittest.TestCase):
    def setUp(self):
        repo = tempfile.TemporaryDirectory()
        self.addCleanup(repo.cleanup)
        self.repo = repo.name
        self.git("init", "-q")
        self.git("config", "user.name", "Release Test")
        self.git("config", "user.email", "release-test@example.invalid")
        self.commit("feat: initialize the game")

    def git(self, *args):
        return subprocess.check_output(("git", *args), text=True, cwd=self.repo).strip()

    def commit(self, message):
        self.git("-c", "commit.gpgsign=false", "commit", "-q", "--allow-empty", "-m", message)
        return self.git("rev-parse", "HEAD")

    def tag(self, version):
        self.git("tag", "--no-sign", "-a", "-m", version, version)

    def version(self, commit="HEAD"):
        result = subprocess.run(
            (sys.executable, str(SCRIPT), commit), cwd=self.repo, text=True, capture_output=True, check=True
        )
        return result.stdout.strip()

    def test_initial_release_uses_plain_semver(self):
        self.assertEqual(self.version(), "v0.1.0")

    def test_patch_bumps_even_for_docs_and_nonconventional_commits(self):
        self.tag("v0.9.8")
        for message in ("docs: update instructions", "Merge branch 'work'", "fix: correct input"):
            with self.subTest(message=message):
                self.commit(message)
                self.assertEqual(self.version(), "v0.9.9")

    def test_feature_wins_over_later_fix_and_uses_previous_preview_as_base(self):
        self.tag("v0.1.0-preview.1")
        self.commit("feat(ui): add a song dialog")
        self.commit("fix: correct input")
        self.assertEqual(self.version(), "v0.2.0")

    def test_breaking_header_wins_over_later_feature(self):
        self.tag("v2.5.9")
        self.commit("fix(input)!: change pad mappings")
        self.commit("feat: add calibration")
        self.assertEqual(self.version(), "v3.0.0")

    def test_breaking_footers_reset_minor_and_patch(self):
        self.tag("v1.9.9")
        for marker in ("BREAKING CHANGE", "BREAKING-CHANGE"):
            with self.subTest(marker=marker):
                self.commit(f"refactor: change the format\n\n{marker}: old data is incompatible")
                self.assertEqual(self.version(), "v2.0.0")
                self.git("reset", "--hard", "HEAD^")

    def test_rerun_reuses_the_assigned_tag_and_next_push_bumps_it(self):
        self.tag("v0.1.0")
        self.commit("feat: add calibration")
        self.tag("v0.2.0")
        self.assertEqual(self.version(), "v0.2.0")
        self.commit("fix: correct input")
        self.assertEqual(self.version(), "v0.2.1")

    def test_stale_untagged_commit_cannot_publish_after_a_later_release(self):
        old_commit = self.commit("fix: correct input")
        self.commit("feat: add calibration")
        self.tag("v0.2.0")
        self.assertEqual(self.version(old_commit), "")
