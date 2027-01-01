import unittest
from build import build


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

