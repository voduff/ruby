import { useState } from 'react'
import ruby from './ruby.webp'
import vanilla from './vanilla.webp'

/** The same frame of Amethyst twice, with a line to drag between them. */
export default function Compare() {
  const [split, setSplit] = useState(50)
  const label = 'absolute top-3 bg-night/85 px-3 py-1 text-sm font-medium'
  return (
    <figure>
      <div className="cut relative aspect-[800/370] overflow-hidden bg-night has-focus-visible:outline-3 has-focus-visible:-outline-offset-3 has-focus-visible:outline-mint [--cut:20px]">
        <img src={ruby} width="800" height="370" alt="Amethyst with Ruby" className="absolute inset-0 size-full object-cover" />
        <span className={`${label} right-3`}>With Ruby</span>
        <div className="absolute inset-0" style={{ clipPath: `inset(0 ${100 - split}% 0 0)` }}>
          <img src={vanilla} width="800" height="370" alt="Amethyst without Ruby" className="size-full object-cover" />
          <span className={`${label} left-6`}>Without</span>
        </div>
        <div className="pointer-events-none absolute inset-y-0 w-1 -translate-x-1/2 bg-frost" style={{ left: `${split}%` }}>
          <span className="absolute top-1/2 left-1/2 size-9 -translate-1/2 rotate-45 border-4 border-frost bg-ruby" />
        </div>
        <input
          type="range" min="0" max="100" value={split} onChange={(event) => setSplit(Number(event.target.value))}
          aria-label="Move the line between the picture without and with Ruby"
          className="absolute inset-0 size-full cursor-ew-resize touch-pan-y opacity-0"
        />
      </div>
      <figcaption className="mt-3 text-sm text-fog">Drag the line. The game scatters particles at random, so those differ in any two runs.</figcaption>
    </figure>
  )
}
