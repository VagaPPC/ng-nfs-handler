#!/usr/bin/env python3
"""Converte doc/nfs-handler*.txt in AmigaGuide.

  txt2guide.py INPUT.txt OUTPUT.guide

Righe lasciate come sono (niente @wordwrap: elenchi e tabelle restano
allineati). Il titolo (riga sottolineata con '=') e l'introduzione vanno
nel nodo MAIN
con l'indice; ogni sezione "N. Titolo" sottolineata con '-' diventa un
nodo. Testo in Latin-1 come vuole AmigaGuide; '@' e '\\' vengono protetti.
"""
import re
import sys


def esc(line):
    return line.replace('\\', '\\\\').replace('@', '\\@')


def main(argv):
    if len(argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    lines = open(argv[1], encoding='utf-8').read().split('\n')
    title = lines[0].strip()
    intro, sections, cur = [], [], None
    i = 2 if len(lines) > 1 and set(lines[1].strip()) == {'='} else 1
    while i < len(lines):
        ln = lines[i]
        nxt = lines[i + 1] if i + 1 < len(lines) else ''
        m = re.match(r'^(\d+)\.\s+(.*\S)\s*$', ln)
        if m and nxt.strip() and set(nxt.strip()) == {'-'}:
            cur = [m.group(1), m.group(2), []]
            sections.append(cur)
            i += 2
            continue
        (cur[2] if cur else intro).append(ln)
        i += 1

    def trim(body):
        while body and not body[0].strip():
            body.pop(0)
        while body and not body[-1].strip():
            body.pop()
        return body

    name = argv[2].split('/')[-1]
    m = re.search(r'(\d+(?:\.\d+)+)', title)
    out = ['@database "%s"' % name,
           '@$VER: %s %s' % (name, m.group(1) if m else ''),
           '@author "VagaPPC (Benedetto Lorello)"',
           '@(c) "LGPL 2.1"', '',
           '@node MAIN "%s"' % esc(title), esc(title), '']
    out += [esc(l) for l in trim(intro)]
    out += ['']
    for num, name, _ in sections:
        out.append('  @{" %s. %s " link S%s}' % (num, esc(name), num))
    out += ['@endnode', '']
    for idx, (num, name, body) in enumerate(sections):
        out.append('@node S%s "%s. %s"' % (num, num, esc(name)))
        if idx > 0:
            out.append('@prev S%s' % sections[idx - 1][0])
        if idx + 1 < len(sections):
            out.append('@next S%s' % sections[idx + 1][0])
        out.append('%s. %s' % (num, esc(name)))
        out.append('')
        out += [esc(l) for l in trim(body)]
        out += ['@endnode', '']
    open(argv[2], 'w', encoding='latin-1', errors='replace').write('\n'.join(out))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
