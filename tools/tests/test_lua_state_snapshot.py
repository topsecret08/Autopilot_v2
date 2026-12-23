"""Regression tests for the Lua process-state read boundary."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


class LuaStateSnapshotTests(unittest.TestCase):
    def test_lua_state_api_uses_one_local_snapshot(self):
        source = read("main/script/lua_engine.c")
        start = source.index("static int l_state(lua_State *l)")
        end = source.index("\nstatic const luaL_Reg AUTOPILOT_API[]", start)
        callback = source[start:end]
        self.assertIn("state_snapshot(&snapshot)", callback)
        self.assertIn("snapshot.is_running", callback)
        self.assertIn("snapshot.is_paused", callback)
        self.assertIn("snapshot.emergency", callback)
        self.assertNotIn("state_get()", callback)
        self.assertEqual(callback.count("state_snapshot(&snapshot)"), 1)


if __name__ == "__main__":
    unittest.main()
