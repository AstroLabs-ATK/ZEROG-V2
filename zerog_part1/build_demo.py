# python3 demo/build_demo.py : inlines universe_core.js into demo_template.html -> universe_demo.html (one self-contained file)
import pathlib
d = pathlib.Path(__file__).parent
t = (d / 'demo_template.html').read_text(); c = (d / 'universe_core.js').read_text()
assert '/*CORE*/' in t
(d / 'universe_demo.html').write_text(t.replace('/*CORE*/', c))
print('built', d / 'universe_demo.html')
