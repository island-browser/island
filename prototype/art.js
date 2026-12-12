// Local vector landscape. Seeded details stay still when the UI redraws.
function landscape() {
  let seed = 92;
  const rand = () => (seed = (seed * 16807) % 2147483647) / 2147483647;
  const many = (n, fn) => Array.from({ length: n }, (_, i) => fn(i)).join("");
  function ridge(points, color, trees) {
    let line = "",
      forest = "";
    for (let i = 1; i < points.length; i++) {
      const [x, y] = points[i - 1],
        [xx, yy] = points[i];
      for (let j = x; j < xx; j += 2) {
        const h = y + ((yy - y) * (j - x)) / (xx - x) + rand() * 2 + Math.sin(j * 0.16);
        line += " " + j + "," + h.toFixed(1);
        if (trees && rand() > 0.25) {
          const t = (3 + rand() ** 3 * 29) * Math.min(1, Math.abs(j - 400) / 260) * trees;
          forest +=
            '<path d="M' +
            j +
            " " +
            (h + 3) +
            "l" +
            t * 0.2 +
            " 0 -" +
            t * 0.2 +
            " -" +
            t +
            " -" +
            t * 0.2 +
            " " +
            t +
            'Z"/>';
        }
      }
    }
    return (
      '<g fill="' +
      color +
      '"><polygon points="' +
      line +
      " " +
      points.at(-1)[0] +
      ",151 " +
      points[0][0] +
      ',151"/>' +
      forest +
      "</g>"
    );
  }
  return `<svg class="scene" viewBox="0 0 800 200" aria-hidden="true">
  <defs>
   <radialGradient id="sky" cx=".5" cy=".72" r=".59"><stop stop-color="#ffbf9b"/><stop offset=".35" stop-color="#ffe2c9"/><stop offset=".72" stop-color="#e4dcff"/><stop offset="1" stop-color="#cbcafa"/></radialGradient>
   <linearGradient id="lake" x2="0" y2="1"><stop stop-color="#a497d5"/><stop offset="1" stop-color="#eadffa"/></linearGradient>
   <filter id="grain"><feTurbulence baseFrequency=".67" numOctaves="3"/></filter>
  </defs>
  <rect width="800" height="155" fill="url(#sky)"/>
  <circle cx="406" cy="93" r="37" fill="#ff956b"/>
  ${ridge(
    [
      [0, 94],
      [155, 78],
      [217, 100],
      [290, 77],
      [330, 87],
      [376, 111],
      [419, 118],
      [485, 89],
      [515, 83],
      [551, 95],
      [634, 60],
      [800, 90],
    ],
    "#c0aedf",
  )}
  ${ridge(
    [
      [0, 87],
      [135, 67],
      [198, 86],
      [235, 97],
      [270, 95],
      [331, 122],
      [398, 136],
      [500, 109],
      [548, 112],
      [600, 87],
      [720, 64],
      [800, 90],
    ],
    "#9c8bcd",
  )}
  ${ridge(
    [
      [0, 79],
      [168, 95],
      [239, 115],
      [305, 120],
      [389, 148],
      [469, 136],
      [548, 120],
      [590, 113],
      [723, 77],
      [800, 80],
    ],
    "#7366af",
    0.33,
  )}
  <rect y="149" width="800" height="51" fill="url(#lake)"/>
  ${many(135, () => `<rect x="${rand() * 800}" y="${150 + rand() * 50}" width="${rand() * 62}" height=".9" fill="#fff" opacity=".55"/>`)}
  ${many(32, (i) => `<rect x="${394 - i + rand() * 20}" y="${150 + i * 1.35}" width="${12 + rand() * (i + 13)}" height="1.6" fill="#ffdfbc"/>`)}
  ${ridge(
    [
      [0, 89],
      [140, 108],
      [197, 128],
      [244, 134],
      [270, 145],
      [310, 151],
    ],
    "#423a80",
    1,
  )}
  ${ridge(
    [
      [502, 151],
      [543, 140],
      [571, 137],
      [595, 121],
      [634, 115],
      [709, 91],
      [800, 90],
    ],
    "#433a80",
    1.25,
  )}
  <path fill="#433a80" d="M0 148H280L323 153L125 158L239 168H0ZM800 146H530L486 153L671 158L563 164H800Z"/>
  <g fill="none" stroke="#493d74" stroke-width="2" stroke-linecap="round">${[
    [306, 56, 1],
    [336, 44, 0.68],
    [354, 64, 0.55],
    [501, 69, 0.65],
  ]
    .map(
      ([x, y, s]) =>
        `<path transform="translate(${x} ${y}) scale(${s})" d="M-9 -4 Q-3 -4 0 1 Q2 -4 8 -6"/>`,
    )
    .join("")}</g>
  <rect width="800" height="200" filter="url(#grain)" opacity=".13"/>
  </svg>`;
}
const panorama = landscape();

Object.assign(glyphs, {
  layers: '<path d="m2 8 10-5 10 5-10 5L2 8Zm0 7 10 5 10-5"/>',
  panel: '<rect x="3" y="4" width="18" height="16" rx="3"/><path d="M9 4v16"/>',
  search: '<circle cx="10.5" cy="10.5" r="7"/><path d="m16 16 5 5"/>',
  library: '<path d="M4 4v16M9 4v16M14 5l6 15"/>',
  tasks: '<circle cx="12" cy="12" r="9"/><path d="m8 12 3 3 5-6"/>',
  auto: '<path d="M14 2 4 14h7l-1 8 10-12h-7Z"/>',
  down: '<path d="m6 9 6 6 6-6"/>',
  up: '<path d="M12 20V4m-7 7 7-7 7 7"/>',
  sliders:
    '<path d="M3 7h6m4 0h8M3 17h10m4 0h4"/><circle cx="11" cy="7" r="2"/><circle cx="15" cy="17" r="2"/>',
  sun: '<circle cx="12" cy="12" r="4"/><path d="M12 2v2m0 16v2M2 12h2m16 0h2M5 5l1 1m12 12 1 1M5 19l1-1M18 6l1-1"/>',
  compass: '<circle cx="12" cy="12" r="9"/><path d="m16 8-3 5-5 3 3-5Z"/>',
  source:
    '<path d="M9 15l6-6m-4-2 2-2a4.25 4.25 0 1 1 6 6l-2 2m-10-2-2 2a4.25 4.25 0 1 0 6 6l2-2"/>',
  more: '<path stroke-width="3" d="M5 12h.1m6.9 0h.1m6.9 0h.1"/>',
  island:
    '<path fill="currentColor" stroke="none" d="M1 17Q6 16 9 7Q11 2 14 9L16 13Q18 7 20 14L23 17ZM4 19H20Q12 23 4 19"/> <circle fill="currentColor" stroke="none" cx="18" cy="6" r="2"/>',
});
function icon(key) {
  return `<svg class="icon" aria-hidden="true" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linejoin="round" stroke-linecap="round">${glyphs[key]}</svg>`;
}
function mark(name) {
  const marks = {
    Figma:
      '<circle cx="9" cy="18" r="3" fill="#0acf83"/><circle cx="15" cy="12" r="3" fill="#1abcfe"/><path fill="#a259ff" d="M12 9H9a3 3 0 000 6h3Z"/><rect x="6" y="3" width="12" height="6" rx="3" fill="#ff7262"/><path fill="#f24e1e" d="M12 3H9a3 3 0 000 6h3Z"/>',
    Linear:
      '<circle cx="12" cy="12" r="9" fill="white"/><path stroke="#5d62df" stroke-width="1.5" d="m1 4 19 19M0 8l15 15M0 13l11 11"/>',
    YouTube:
      '<rect x="1" y="5" width="22" height="14" rx="4" fill="red"/><path fill="white" d="M10 9v6l6-3Z"/>',
    Gmail:
      '<path fill="none" stroke-width="3.7" stroke="#e94335" d="M3 6l9 7 9-7"/><path stroke="#4285f4" stroke-width="4" d="M3 7v12"/><path stroke="#34a853" stroke-width="4" d="M21 7v12"/><path stroke="#fbbc04" stroke-width="4" d="M21 5v4"/>',
    Calendar:
      '<rect x="2" y="3" width="20" height="19" rx="3" fill="#fff"/><path fill="#ed5448" d="M2 9V5q0-2 2-2h16q2 0 2 2v4Z"/><text x="12" y="19" font-size="11" fill="black" text-anchor="middle">12</text>',
    Notion:
      '<rect x="3" y="3" width="18" height="18" rx="2" fill="white" stroke="black" stroke-width="1.6"/><text x="12" y="18" font-family="Georgia" font-size="17" font-weight="bold" text-anchor="middle">N</text>',
    Dribbble:
      '<circle cx="12" cy="12" r="11" fill="#ec699d"/><path d="M6 3q8 8 10 19M2 10q13 1 17-6M5 20q6-10 18-7" stroke="#913560" stroke-width="1.5" fill="none"/>',
  };
  return marks[name]
    ? `<svg aria-hidden="true" class="mark ${name}" viewBox="0 0 24 24">${marks[name]}</svg>`
    : icon("globe");
}
