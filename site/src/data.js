export const repo = 'https://github.com/voduff/ruby'
export const release = 'v1.2.1'

const file = (game) => `voduff.ruby-${game}.geode`
export const versions = [
  {
    game: '2.2091',
    geode: 'Geode 6.1.0 or a later version 6',
    file: file('2.2091'),
    runs: [
      { level: 'Thinking Space II', vanilla: 853, ruby: 2082 },
      { level: 'Amethyst', vanilla: 1153, ruby: 2441 },
    ],
    about: 'Average of three runs each, over the first 5000 frames. Measured with v1.2.0. Expect a bit less with v1.2.1, which fixes a frozen picture.',
  },
  {
    game: '2.209',
    geode: 'Geode 5.11.2',
    file: file('2.209'),
    note: 'Geode has no menu in the game on 2.209, so you can’t change Ruby’s settings there.',
    runs: [
      { level: 'Thinking Space II', vanilla: 795, ruby: 1624 },
      { level: 'Amethyst', vanilla: 1104, ruby: 1821 },
    ],
    about: 'Average of three runs each, over the first 5000 frames. Measured with v1.2.0. Expect a bit less with v1.2.1, which fixes a frozen picture.',
  },
  {
    game: '2.2081',
    geode: 'Geode 5.10.1 or a later version 5',
    file: file('2.2081'),
    runs: [
      { level: 'Thinking Space II', vanilla: 555, ruby: 1807 },
      { level: 'Amethyst', vanilla: 1158, ruby: 2443 },
      { level: 'Flamewall', vanilla: 2214, ruby: 4018 },
      { level: 'Through the Decay', vanilla: 3338, ruby: 3146 },
    ],
    about: 'Through the Decay has little on screen. Ruby made it 6% slower. Measured with v1.1.0. Expect a bit less with v1.2.1, which fixes a frozen picture.',
  },
]

// One frame, in milliseconds. Both runs stayed on one chip of the CPU, at 240 steps per second.
const helper = (i) => [
  { from: 0.23, to: 0.265, kind: 'objects' },
  { from: 0.29, to: 0.385, kind: 'objects' },
  { from: 0.44, to: 0.53 + (i % 3) * 0.012, kind: 'sprites' },
]
export const frames = {
  vanilla: {
    total: 1.63,
    main: [
      { from: 0, to: 0.21, kind: 'physics', label: 'Physics' },
      { from: 0.21, to: 0.9, kind: 'objects', label: 'Find and colour objects' },
      { from: 0.9, to: 1.49, kind: 'sprites', label: 'Place and draw sprites' },
      { from: 1.49, to: 1.63, kind: 'wait', label: 'Wait' },
    ],
    helpers: [[], [], [], [], []],
    swap: [],
  },
  ruby: {
    total: 0.65,
    main: [
      { from: 0, to: 0.22, kind: 'physics', label: 'Physics' },
      { from: 0.22, to: 0.44, kind: 'objects', label: 'Objects' },
      { from: 0.44, to: 0.65, kind: 'sprites', label: 'Draw' },
    ],
    helpers: [0, 1, 2, 3, 4].map(helper),
    swap: [{ from: 0, to: 0.14, kind: 'wait' }],
  },
}

export const questions = [
  {
    q: 'Does it change how the game plays?',
    a: 'No. Ruby leaves physics and triggers to the game. A test build compared its work with the game’s own, byte by byte, and found no differences on at least seven levels in each version.',
  },
  {
    q: 'Will it help on my PC?',
    a: 'It helps if your CPU holds the game back, which is common in levels with thousands of objects. With four cores, the busiest part of Amethyst went from 536 to 1172 fps. If your graphics card is the slow part, or you play with vertical sync, you won’t gain anything.',
  },
  {
    q: 'Does it get along with other mods?',
    a: 'If another mod changes a function that Ruby needs, Ruby hands that part back to the game and writes a line in Geode’s log. On 2.2081 it ran next to 15 mods, Mega Hack and Click Between Frames among them. It misses one function that Mega Hack changes, so an option there may not work properly. Nobody has tested other mods on the newer versions yet.',
  },
  {
    q: 'Can I use it on my phone or a Mac?',
    a: 'No. Ruby needs the Windows version of the game. On Linux, that version runs through Proton.',
  },
  {
    q: 'Why can’t I find it in Geode’s mod list?',
    a: 'Claude wrote the code, and Geode doesn’t list mods written by AI. You have to download it here.',
  },
]
