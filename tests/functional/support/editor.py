import json
from pathlib import Path

BUS_NAME = "org.gnome.nm_connection_editor"


class Editor:
    def __init__(self, sidebar):
        self.sidebar = sidebar
        self.home = Path(sidebar.env["HOME"])
        self.opened = self.home / "opened"

    def running(self):
        return self.sidebar.session.name_has_owner(BUS_NAME)

    def info(self):
        self.sidebar.wait(self.opened.is_file, "external editor to open")
        assert self.running()
        return json.loads(self.opened.read_text())

    def exit(self, save=False, name=None):
        self.info()
        tmp = self.home / "reply"
        tmp.write_text(json.dumps([save, name]))
        tmp.rename(self.home / "response")
        self.sidebar.wait(lambda: not self.running(), "external editor to exit")
        assert not self.opened.exists()
