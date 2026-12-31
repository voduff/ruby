const looks = {
  main: 'bg-ruby text-[#2a0410] hover:bg-blush',
  dark: 'bg-[#03100f] text-mint hover:bg-[#0b2f33]',
}

export function Button({ href, icon: Icon, look = 'dark', children }) {
  return (
    <a href={href} className={`cut inline-flex min-h-13 items-center justify-center gap-3 px-6 py-3 font-medium transition-colors ${looks[look]}`}>
      <Icon className="size-5 shrink-0" aria-hidden="true" />
      {children}
    </a>
  )
}

export function GitHub(props) {
  return (
    <svg viewBox="0 0 24 24" fill="currentColor" {...props}>
      <path d="M12 .5a11.5 11.5 0 0 0-3.64 22.41c.58.1.79-.25.79-.56v-2c-3.2.7-3.88-1.37-3.88-1.37-.53-1.33-1.28-1.69-1.28-1.69-1.05-.71.08-.7.08-.7 1.15.08 1.76 1.19 1.76 1.19 1.03 1.76 2.7 1.25 3.35.96.1-.75.4-1.25.73-1.54-2.56-.29-5.25-1.28-5.25-5.69 0-1.26.45-2.28 1.19-3.09-.12-.29-.52-1.46.11-3.05 0 0 .97-.31 3.17 1.18a11 11 0 0 1 5.77 0c2.2-1.49 3.17-1.18 3.17-1.18.63 1.59.23 2.76.11 3.05.74.81 1.19 1.83 1.19 3.09 0 4.42-2.7 5.4-5.27 5.68.41.36.78 1.06.78 2.14v3.17c0 .31.21.67.8.56A11.5 11.5 0 0 0 12 .5Z" />
    </svg>
  )
}

/** Tabs for the versions of the game. Arrow keys move between them. */
export function VersionTabs({ versions, current, onChange, label }) {
  const move = (event) => {
    const step = { ArrowRight: 1, ArrowLeft: -1 }[event.key]
    if (!step) return
    event.preventDefault()
    const next = (current + step + versions.length) % versions.length
    onChange(next)
    event.currentTarget.children[next].focus()
  }
  return (
    <div role="radiogroup" aria-label={label} onKeyDown={move} className="flex flex-wrap gap-2">
      {versions.map((version, i) => (
        <button
          key={version.game}
          type="button"
          role="radio"
          aria-checked={i === current}
          tabIndex={i === current ? 0 : -1}
          onClick={() => onChange(i)}
          className={`cut min-h-11 cursor-pointer px-5 font-medium tabular-nums transition-colors [--cut:9px] ${i === current ? 'bg-mint text-night' : 'bg-line text-frost hover:bg-[#2a626a]'}`}
        >
          {version.game}
        </button>
      ))}
    </div>
  )
}
