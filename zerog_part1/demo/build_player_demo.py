# python3 demo/build_player_demo.py : inlines player_core.js into player_template.html -> player_demo.html (one self-contained file)
import pathlib
d = pathlib.Path(__file__).parent
t = (d / 'player_template.html').read_text(); c = (d / 'player_core.js').read_text()
assert '/*CORE*/' in t
(d / 'player_demo.html').write_text(t.replace('/*CORE*/', c))
print('built', d / 'player_demo.html')
