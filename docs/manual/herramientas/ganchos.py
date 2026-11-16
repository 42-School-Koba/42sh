"""Ganchos de MkDocs: los mismos retoques que el PDF."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from comun import retocar  # noqa: E402


def on_page_content(html, **kwargs):
	return retocar(html)
