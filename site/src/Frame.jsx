import { useState } from 'react'
import { frames } from './data.js'

const LONGEST = frames.vanilla.total
const colors = {
  physics: 'bg-[#e9c46a] text-night',
  objects: 'bg-ruby text-[#2a0410]',
  sprites: 'bg-mint text-night',
  wait: 'bg-[#4a7077] text-frost',
}
const at = (time) => `${(time / LONGEST) * 100}%`

function Lane({ name, parts, tall }) {
  return (
    <div className="grid grid-cols-[4.5rem_1fr] items-center gap-3 sm:grid-cols-[6.5rem_1fr]">
      <span className="text-sm text-fog">{name}</span>
      <div className={`relative bg-night/70 ${tall ? 'h-11' : 'h-4'}`}>
        {parts.map((part) => (
          <div
            key={part.from}
            className={`absolute inset-y-0 overflow-hidden ${colors[part.kind]}`}
            style={{ left: at(part.from), width: `calc(${at(part.to - part.from)} - 2px)` }}
          >
            {part.label && <span className="hidden h-full items-center justify-center px-1 text-center text-xs leading-tight font-medium sm:flex">{part.label}</span>}
          </div>
        ))}
      </div>
    </div>
  )
}

/** One frame of the game in slow motion, with a switch for Ruby. */
export default function Frame() {
  const [isOn, setIsOn] = useState(true)
  const frame = isOn ? frames.ruby : frames.vanilla
  return (
    <div className="cut bg-panel p-5 text-left sm:p-8 [--cut:20px]">
      <div className="flex flex-wrap items-center justify-between gap-x-8 gap-y-4">
        <p className="text-3xl font-semibold tabular-nums sm:text-4xl" aria-live="polite">
          {frame.total.toFixed(2)} ms <span className="text-base font-normal text-fog">for one frame of a busy level</span>
        </p>
        <button type="button" role="switch" aria-checked={isOn} onClick={() => setIsOn(!isOn)} className="flex min-h-11 cursor-pointer items-center gap-3 px-2 font-medium">
          Ruby
          <span className={`cut relative h-8 w-15 transition-colors [--cut:7px] ${isOn ? 'bg-ruby' : 'bg-line'}`}>
            <span className={`cut absolute top-1 size-6 bg-frost transition-[left] [--cut:5px] ${isOn ? 'left-8' : 'left-1'}`} />
          </span>
          <span className="w-7 text-left">{isOn ? 'on' : 'off'}</span>
        </button>
      </div>
      <div className="relative mt-6 grid gap-1.5">
        <Lane name="Main thread" parts={frame.main} tall />
        {frame.helpers.map((parts, i) => <Lane key={i} name={`Helper ${i + 1}`} parts={parts} />)}
        <Lane name="Swap" parts={frame.swap} />
        <div className="pointer-events-none absolute inset-y-0 right-0 left-[5.25rem] sm:left-[7.25rem]" aria-hidden="true">
          <div key={frame.total} className="absolute inset-y-0 w-0.5 animate-sweep bg-frost motion-reduce:hidden" style={{ '--sweep': `${frame.total * 3}s`, '--sweep-to': at(frame.total) }} />
        </div>
      </div>
      <ul className="mt-5 flex flex-wrap gap-x-6 gap-y-2 text-sm text-fog">
        {[['physics', 'Physics'], ['objects', 'Find and colour objects'], ['sprites', 'Place and draw sprites'], ['wait', 'Wait for the system']].map(([kind, name]) => (
          <li key={kind} className="flex items-center gap-2"><span className={`size-3 ${colors[kind]}`} />{name}</li>
        ))}
      </ul>
      <p className="mt-4 text-sm text-fog">Measured with v1.2.0. Since v1.2.1 the main thread waits for the system itself, so a frame takes a bit longer.</p>
    </div>
  )
}
