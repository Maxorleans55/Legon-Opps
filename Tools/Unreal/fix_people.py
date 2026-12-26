"""Legon Ops - gives the people their materials again without importing the meshes (quick)."""
import os
LEGON_MATERIALS = True
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "import_people.py"), encoding="utf-8").read(), globals())
