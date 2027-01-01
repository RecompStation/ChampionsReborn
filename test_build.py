import unittest
from build import build, archive, published, version, notes_url


class WebsiteTests(unittest.TestCase):
    def test_release(self):
        latest = dict(tag_name="v0.7.0", body="# Update\n- **New armor.** A <script> & more",
                      assets=[dict(name="Champions-Setup.zip"), dict(name="Champions-Setup-Linux.tar.gz")])
        html = build(latest, [latest, dict(tag_name="v0.8.0", prerelease=True),
                              dict(tag_name="v0.6.2"), dict(tag_name="v0.6.1"), dict(tag_name="v0.6.0")])
        self.assertIn("Version 0.7.0", html)
        self.assertEqual(html.count('class="card"'), 3)
        self.assertNotIn("0.8.0", html)
        self.assertIn("A &lt;script&gt; &amp; more", html)
        self.assertIn("/latest/download/Champions-Setup.zip", html)
        self.assertIn("/latest/download/Champions-Setup-Linux.tar.gz", html)
        self.assertIn("/tag/v0.7.0", html)

    def test_missing_download(self):
        page = build(dict(tag_name="v1.0.0", assets=[]), [])
        self.assertNotIn("/latest/download/", page)
        self.assertIn("/tag/v1.0.0", page)

    def test_archive(self):
        latest = dict(tag_name="v1.0.0", body="# Champions Reborn 1.0.0\n## Multiplayer\n- **Test** <script>", assets=[])
        history = [latest, dict(tag_name="v0.9.0", body="- Fixed a crash"), dict(tag_name="v2.0.0", draft=True),
                   dict(tag_name="v3.0.0", prerelease=True)]
        page, feed = archive(build(latest, history), published(latest, history), version, notes_url)
        self.assertEqual(feed["latest"], "1.0.0")
        self.assertEqual(len(feed["releases"]), 2)
        self.assertEqual(feed["releases"][0]["sections"], [{"category":"Multiplayer", "items":["Test <script>"]}])
        self.assertEqual(feed["releases"][1]["sections"][0]["category"], "Bug Fixes")
        self.assertIn("Test &lt;script&gt;", page)
        self.assertEqual(page.count('class="latest"'), 1)
