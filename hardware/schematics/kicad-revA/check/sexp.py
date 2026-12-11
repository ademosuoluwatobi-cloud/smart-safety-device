"""Tiny s-expression reader/writer for KiCad files."""
import re
TOK = re.compile(r'\s*(\(|\)|"(?:[^"\\]|\\.)*"|[^\s()"]+)')
def parse(s):
    stack, cur = [], []
    for m in TOK.finditer(s):
        t = m.group(1)
        if t == '(':
            stack.append(cur); cur = []
        elif t == ')':
            done = cur; cur = stack.pop(); cur.append(done)
        else:
            cur.append(t)
    return cur
def dump(x, ind=0):
    if isinstance(x, str): return x
    if all(isinstance(i, str) for i in x) or len(x) <= 3 and not any(isinstance(i, list) and any(isinstance(j, list) for j in i) for i in x):
        return '(' + ' '.join(dump(i) for i in x) + ')'
    return '(' + ' '.join(dump(i) if isinstance(i, str) else '' for i in x[:1]) + ''.join(
        (' ' + i) if isinstance(i, str) else ('\n' + '  ' * (ind + 1) + dump(i, ind + 1)) for i in x[1:]) + ')'
def find_symbol(lib_tree, name):
    for item in lib_tree[0][1:]:
        if isinstance(item, list) and item[0] == 'symbol' and item[1].strip('"') == name:
            return item
    raise KeyError(name)
