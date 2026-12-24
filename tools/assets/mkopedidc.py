r"""Build the Director's Cut pedia add-on from its UTF-8 master.

    python tools/assets/mkopedidc.py [--out PATH]

The game finds the add-on through the asset index: a custom\opedidc<language suffix>.txt
beside the packs (src/pedia/PediaIndex.cpp, GetPediaAddonFileName). Nothing is repacked -
the custom directory is mounted as an asset index beside the packs - so the file is written
where the game (or the device push) picks it up.

The master is UTF-8. The game's text files are UTF-16LE with a BOM and CRLF endings
(TextFileStream::DetectEncoding), and pedia text is converted from wide to narrow through
the ANSI code page, so anything above ASCII would be lost: this script enforces that and
writes the output.
"""
import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
MASTER = os.path.join(HERE, 'opedidc_enu.master.txt')


def main():
    parser = argparse.ArgumentParser(description='build custom/opedidc_enu.txt from the master')
    parser.add_argument('--out', default=os.path.join('custom', 'opedidc_enu.txt'),
                        help='output file (default: custom/opedidc_enu.txt under the working directory)')
    args = parser.parse_args()

    with open(MASTER, 'r', encoding='utf-8') as f:
        text = f.read()
    for number, line in enumerate(text.splitlines(), 1):
        for char in line:
            if ord(char) > 127:
                sys.exit('%s:%d: non-ASCII character %r: the game converts the pedia text '
                         'through the ANSI code page' % (MASTER, number, char))

    out = args.out
    parent = os.path.dirname(out)
    if parent:
        os.makedirs(parent, exist_ok=True)
    with open(out, 'wb') as f:
        f.write(b'\xff\xfe')  # the UTF-16LE mark: DetectEncoding reads the file as wide text
        f.write(text.replace('\r\n', '\n').replace('\n', '\r\n').encode('utf-16-le'))
    print('-> %s (%d bytes)' % (out, os.path.getsize(out)))


if __name__ == '__main__':
    main()