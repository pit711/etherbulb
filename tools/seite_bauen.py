"""Setzt die Weboberfläche zusammen: www/seite.html + www/tabellen.json → www/index.html."""
import pathlib
www = pathlib.Path(__file__).parent.parent / "firmware/main/www"
seite = (www / "seite.html").read_text()
tab = (www / "tabellen.json").read_text()
assert "/*TABELLEN*/null" in seite
(www / "index.html").write_text(seite.replace("/*TABELLEN*/null", tab))
print(f"index.html: {len(seite) + len(tab)} Zeichen")
