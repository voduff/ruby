// The scene behind the top of the page: crystals that grow from the floor and hang from the ceiling, in layers that get
// darker towards the front. A fixed seed makes the same cave every time.
function random(seed) {
  return () => {
    seed = (seed * 16807) % 2147483647
    return seed / 2147483647
  }
}

const WIDTH = 1600
const HEIGHT = 900

function crystals({ seed, count, height, spread, width, hangs }) {
  const next = random(seed)
  const base = hangs ? -20 : HEIGHT + 20
  const direction = hangs ? 1 : -1
  return Array.from({ length: count }, (_, i) => {
    const x = ((i + 0.5 + (next() - 0.5) * 0.9) / count) * WIDTH
    // Tall at the sides, low in the middle, where the text is.
    const side = Math.abs(x / WIDTH - 0.5) * 2
    const length = height + spread * side ** 1.6 * (0.55 + next() * 0.75) + next() * 40
    const half = width * (0.6 + next() * 0.7)
    const lean = (next() - 0.5) * length * 0.45
    const tip = [x + lean, base + direction * length]
    const shoulder = 0.74 + next() * 0.1
    const at = (offset, share) => [x + offset + lean * share, base + direction * length * share]
    const ridge = half * (next() * 0.7 - 0.35)
    return { left: [at(-half, 0), at(-half, shoulder), tip, at(ridge, shoulder - 0.07), at(ridge, 0)], right: [at(ridge, 0), at(ridge, shoulder - 0.07), tip, at(half, shoulder), at(half, 0)] }
  })
}

const layers = [
  { light: '#2f9d98', dark: '#23817f', seed: 11, count: 17, height: 170, spread: 330, width: 46 },
  { light: '#1a6f74', dark: '#125a60', seed: 29, count: 14, height: 110, spread: 300, width: 54 },
  { light: '#0f4a52', dark: '#0a3a42', seed: 83, count: 12, height: 60, spread: 230, width: 62 },
  { light: '#0c3c44', dark: '#082d34', seed: 47, count: 13, height: 20, spread: 330, width: 50, hangs: true },
  { light: '#072730', dark: '#051e25', seed: 5, count: 11, height: 0, spread: 210, width: 58, hangs: true },
].map((layer) => ({ ...layer, shards: crystals(layer) }))

const points = (list) => list.map(([x, y]) => `${x.toFixed(1)},${y.toFixed(1)}`).join(' ')

export default function Cave() {
  return (
    <svg className="absolute inset-0 size-full" viewBox={`0 0 ${WIDTH} ${HEIGHT}`} preserveAspectRatio="xMidYMax slice" aria-hidden="true">
      <defs>
        <linearGradient id="air" x1="0" y1="0" x2="0" y2="1">
          <stop offset="0" stopColor="#04151a" />
          <stop offset=".5" stopColor="#0b3a43" />
          <stop offset=".85" stopColor="#2a8d8a" />
          <stop offset="1" stopColor="#7fdcc0" />
        </linearGradient>
        <linearGradient id="floor" x1="0" y1="0" x2="0" y2="1">
          <stop offset="0" stopColor="#04151a" stopOpacity="0" />
          <stop offset="1" stopColor="#04151a" />
        </linearGradient>
      </defs>
      <rect width={WIDTH} height={HEIGHT} fill="url(#air)" />
      {layers.map((layer) => (
        <g key={layer.seed}>
          {layer.shards.map((shard, i) => (
            <g key={i}>
              <polygon points={points(shard.left)} fill={layer.light} />
              <polygon points={points(shard.right)} fill={layer.dark} />
            </g>
          ))}
        </g>
      ))}
      <rect y={HEIGHT - 220} width={WIDTH} height="221" fill="url(#floor)" />
    </svg>
  )
}

const ridge = [
  { light: '#0f4a52', dark: '#0a3a42', seed: 61, count: 19, height: 90, spread: 150, width: 44 },
  { light: '#0a323a', dark: '#07262d', seed: 37, count: 16, height: 40, spread: 130, width: 52 },
].map((layer) => ({ ...layer, shards: crystals(layer) }))

/** A low row of crystals, to stand on the footer. */
export function Ridge() {
  return (
    <svg className="block h-28 w-full sm:h-44" viewBox={`0 ${HEIGHT - 280} ${WIDTH} 280`} preserveAspectRatio="xMidYMax slice" aria-hidden="true">
      {ridge.flatMap((layer) => layer.shards.flatMap((shard, i) => [
        <polygon key={`${layer.seed}l${i}`} points={points(shard.left)} fill={layer.light} />,
        <polygon key={`${layer.seed}r${i}`} points={points(shard.right)} fill={layer.dark} />,
      ]))}
    </svg>
  )
}
