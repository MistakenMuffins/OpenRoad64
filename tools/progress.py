"""Draws docs/progress.svg, the progress bar in the README, from docs/progress.json.

Set a part to true once it is finished and tested, then run: python tools/progress.py
Every step counts the same. A step's share is how many of its parts are finished.
What is under "later" is only named below the steps and doesn't count.
"""
import json
from html import escape
from pathlib import Path

DOCS = Path(__file__).resolve().parent.parent / 'docs'
WIDTH, MARGIN, ROW, TOP = 720, 28, 30, 118
BAR_X, BAR_WIDTH = 330, 310
FONT = 'font-family="Segoe UI, Helvetica, Arial, sans-serif"'


def text(x, y, size, color, words, extra=''):
    return f'<text x="{x}" y="{y}" {FONT} font-size="{size}" fill="{color}" {extra}>{escape(words)}</text>'


def bar(x, y, width, height, share):
    empty = f'<rect x="{x}" y="{y}" width="{width}" height="{height}" rx="{height / 2}" fill="#3a1a14"/>'
    if share == 0:
        return empty
    filled = max(width * share, height)  # at least a dot
    return empty + f'<rect x="{x}" y="{y}" width="{filled:.1f}" height="{height}" rx="{height / 2}" fill="url(#sunset)"/>'


def draw(steps, later):
    shares = [sum(step['parts'].values()) / len(step['parts']) for step in steps]
    total = sum(shares) / len(shares)
    height = TOP + ROW * (len(steps) + bool(later)) + 14
    lines = [
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {WIDTH} {height}" width="{WIDTH}" height="{height}" role="img" '
        f'aria-label="Open Road 64: {total:.0%} done">',
        '<defs><linearGradient id="sunset"><stop offset="0" stop-color="#e02a1b"/><stop offset="1" stop-color="#f5a623"/></linearGradient></defs>',
        f'<rect width="{WIDTH}" height="{height}" rx="12" fill="#160b0a"/>',
        text(MARGIN, 42, 22, '#f3e6cf', 'Open Road 64', 'font-weight="700"'),
        text(WIDTH - MARGIN, 42, 22, '#f5a623', f'{total:.0%}', 'font-weight="700" text-anchor="end"'),
        bar(MARGIN, 58, WIDTH - 2 * MARGIN, 18, total),
    ]
    for number, (step, share) in enumerate(zip(steps, shares), 1):
        y = TOP + ROW * (number - 1)
        color = '#f3e6cf' if share > 0 else '#a08c7c'
        done = f'{sum(step["parts"].values())} / {len(step["parts"])}'
        lines += [text(MARGIN, y, 15, color, f'{number}. {step["name"]}'), bar(BAR_X, y - 10, BAR_WIDTH, 10, share),
                  text(WIDTH - MARGIN, y, 13, color, done, 'text-anchor="end"')]
    if later:
        lines.append(text(MARGIN, TOP + ROW * len(steps), 13, '#a08c7c', 'Planned for later: ' + ', '.join(later)))
    return '\n'.join(lines + ['</svg>', ''])


if __name__ == '__main__':
    progress = json.loads((DOCS / 'progress.json').read_text(encoding='utf-8'))
    (DOCS / 'progress.svg').write_text(draw(progress['steps'], progress['later']), encoding='utf-8', newline='\n')
