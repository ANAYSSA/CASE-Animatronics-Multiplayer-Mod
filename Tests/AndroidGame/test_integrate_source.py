import importlib.util
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

path = Path(__file__).resolve().parents[2] / "tools/android-game/integrate_source.py"
spec = importlib.util.spec_from_file_location("integrate_source", path)
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)


class SourceIntegration(unittest.TestCase):
    def test_inserts_unique_top_level_method_without_touching_nested_or_comments(self):
        source = """class Interactible_Door {
          // bool TryInteract(GameObject fake) { }
          class Nested { bool TryInteract(GameObject child) { return true; } }
          public override bool TryInteract(UnityEngine.GameObject who) { return Native(who); }
        }"""
        args = next(h for h in tool.HOOKS if h[0] == "Interactible_Door")
        edit = tool.add_guard(source, *args)
        self.assertEqual(edit.count("RouteDoorIntent"), 1)
        self.assertIn("RouteDoorIntent(this, who)", edit)
        self.assertIn("return Native(who)", edit)
        self.assertEqual(edit, tool.add_guard(edit, *args))

    def test_plan_fails_closed_and_is_repeatable(self):
        with TemporaryDirectory() as d:
            root = Path(d)
            game = root / "Assets"
            game.mkdir()
            (root / "ProjectSettings").mkdir()
            (root / "ProjectSettings/ProjectVersion.txt").touch()
            dep = root / "Packages/com.casecoop.lan"
            dep.mkdir(parents=True)
            (dep / "package.json").touch()
            declarations = {}
            for name, returns, method, params, _ in tool.HOOKS:
                arg = ("Collider c" if name == "PickupItem" else "GameObject player") if params else ""
                declarations[name] = declarations.get(name, "") + f"{returns} {method}({arg}) {{ }}\n"
            for name, body in declarations.items():
                (game / (name + ".cs")).write_text(f"class {name} {{ {body} }}")
            edits = tool.plan(root)
            self.assertEqual(len(edits), len(declarations) + 2)
            for file, data in edits.items(): tool.replace(file, data)
            self.assertFalse(tool.plan(root))
            # An unrelated class drift aborts before writing any other file.
            (game / "Owl.cs").write_text("class Owl { }")
            before = (game / "PlayerHandler.cs").read_bytes()
            with self.assertRaises(ValueError): tool.plan(root)
            self.assertEqual(before, (game / "PlayerHandler.cs").read_bytes())

if __name__ == "__main__": unittest.main()
