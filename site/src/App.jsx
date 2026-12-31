import { BookOpen, ChevronDown, Download, Gauge, MessageCircleQuestion } from 'lucide-react'
import { useState } from 'react'
import Cave, { Ridge } from './Cave.jsx'
import Compare from './Compare.jsx'
import { questions, release, repo, versions } from './data.js'
import Frame from './Frame.jsx'
import { Button, GitHub, VersionTabs } from './parts.jsx'

function Section({ id, title, intro, children }) {
  return (
    <section id={id} className="mx-auto w-full max-w-5xl scroll-mt-8 px-4 py-14 sm:px-6 sm:py-20">
      <h2 className="text-3xl font-semibold sm:text-4xl">{title}</h2>
      {intro && <p className="mt-4 max-w-2xl text-lg text-fog">{intro}</p>}
      <div className="mt-8">{children}</div>
    </section>
  )
}

function Bar({ name, fps, most, color }) {
  return (
    <div className="grid grid-cols-[4.5rem_1fr] items-center gap-3">
      <span className="text-sm text-fog">{name}</span>
      <div className="flex items-center gap-3">
        <div className={`h-6 transition-[width] duration-500 ${color}`} style={{ width: `calc((100% - 5.5rem) * ${fps / most})` }} />
        <span className="font-medium whitespace-nowrap tabular-nums">{fps} fps</span>
      </div>
    </div>
  )
}

function Speed() {
  const [current, setCurrent] = useState(0)
  const { runs, about } = versions[current]
  const most = Math.max(...runs.flatMap((run) => [run.vanilla, run.ruby]))
  return (
    <div className="cut bg-panel p-5 sm:p-8 [--cut:20px]">
      <VersionTabs versions={versions} current={current} onChange={setCurrent} label="Version of Geometry Dash to show speeds for" />
      <ul className="mt-8 grid gap-8">
        {runs.map((run) => (
          <li key={run.level}>
            <h3 className="mb-3 flex items-baseline justify-between gap-4 text-xl font-medium">
              {run.level}
              <span className={run.ruby > run.vanilla ? 'text-mint' : 'text-blush'}>{(run.ruby / run.vanilla).toFixed(1)}x</span>
            </h3>
            <div className="grid gap-2">
              <Bar name="Without" fps={run.vanilla} most={most} color="bg-[#4a7077]" />
              <Bar name="Ruby" fps={run.ruby} most={most} color="bg-ruby" />
            </div>
          </li>
        ))}
      </ul>
      <p className="mt-8 text-sm text-fog">
        {about} Test PC: Ryzen 9 7950X3D and RTX 5080, at 240 steps per second. Ruby also keeps the game on the half of that CPU with more cache, and part of the gain comes from there.
      </p>
    </div>
  )
}

function Install() {
  const [current, setCurrent] = useState(0)
  const { game, geode, file, note } = versions[current]
  const steps = [
    <>Install <a className="text-mint underline underline-offset-4 hover:text-frost" href="https://geode-sdk.org/install">Geode</a>. For {game} you need {geode}.</>,
    <>Take any older Ruby file out of <code className="text-blush">geode/mods</code> in the game’s folder, and put this one in.</>,
    <>Start the game and turn vertical sync off. With it on, the game waits for your screen.</>,
  ]
  return (
    <div className="cut grid gap-10 bg-panel p-5 sm:p-8 lg:grid-cols-[1fr_1.2fr] [--cut:20px]">
      <div>
        <h3 className="mb-4 text-xl font-medium">Your version of Geometry Dash</h3>
        <VersionTabs versions={versions} current={current} onChange={setCurrent} label="Your version of Geometry Dash" />
        <div className="mt-6">
          <Button href={`${repo}/releases/download/${release}/${file}`} icon={Download} look="main">Download for {game}</Button>
        </div>
        <p className="mt-4 text-sm break-words text-fog">{file}, Ruby {release.slice(1)}</p>
        {note && <p className="mt-4 text-blush">{note}</p>}
      </div>
      <ol className="grid content-start gap-5">
        {steps.map((step, i) => (
          <li key={i} className="grid grid-cols-[2.5rem_1fr] items-start gap-4">
            <span className="cut grid size-10 place-items-center bg-line font-semibold text-mint [--cut:8px]">{i + 1}</span>
            <p className="pt-1.5 text-lg">{step}</p>
          </li>
        ))}
      </ol>
    </div>
  )
}

export default function App() {
  return (
    <>
      <header className="relative isolate overflow-hidden">
        <Cave />
        <div className="relative mx-auto max-w-5xl px-4 pb-28 text-center sm:px-6">
          <nav aria-label="Main" className="flex flex-wrap gap-2 py-4 sm:gap-3">
            <Button href="#speed" icon={Gauge}>Speed</Button>
            <Button href="#questions" icon={MessageCircleQuestion}>Questions</Button>
          </nav>
          <div className="mt-8 flex items-center justify-center gap-4 sm:mt-10 sm:gap-6">
            <img src={`${import.meta.env.BASE_URL}logo.svg`} alt="" width="128" height="128" className="size-20 sm:size-32" />
            <h1 className="text-7xl font-bold tracking-tight sm:text-9xl">Ruby</h1>
          </div>
          <p className="mx-auto mt-6 max-w-2xl text-xl font-medium sm:text-2xl">
            Geometry Dash draws your level on one CPU core. Ruby puts <span className="text-blush">your other cores</span> to work, so busy levels run about twice as fast.
          </p>
          <div className="mt-8 flex flex-wrap justify-center gap-3">
            <Button href="#install" icon={Download} look="main">Download</Button>
            <Button href={repo} icon={GitHub}>Source code</Button>
          </div>
          <div className="mt-14"><Frame /></div>
        </div>
      </header>

      <main>
        <Section id="look" title="The picture stays the same" intro="Ruby does the game’s own calculations in the game’s own order. A test build checks every sprite, colour and corner against what the game would have drawn.">
          <Compare />
        </Section>
        <Section id="speed" title="Measured speed" intro="Levels full of objects gain the most. Pick a version to see its runs.">
          <Speed />
        </Section>
        <Section id="install" title="Install Ruby" intro="Each version of the game has its own file. Ruby stays off if you pick the wrong one.">
          <Install />
        </Section>
        <Section id="questions" title="Questions">
          <div className="grid gap-3">
            {questions.map(({ q, a }) => (
              <details key={q} className="cut group bg-panel">
                <summary className="flex min-h-14 cursor-pointer list-none items-center justify-between gap-4 px-5 py-4 text-lg font-medium hover:text-mint sm:px-7 [&::-webkit-details-marker]:hidden">
                  {q}
                  <ChevronDown className="size-5 shrink-0 text-mint transition-transform group-open:rotate-180" aria-hidden="true" />
                </summary>
                <p className="max-w-3xl px-5 pb-6 text-lg text-fog sm:px-7">{a}</p>
              </details>
            ))}
          </div>
        </Section>
      </main>

      <Ridge />
      <footer className="bg-[#07262d]">
        <div className="mx-auto flex max-w-5xl flex-wrap items-center gap-x-8 gap-y-4 px-4 py-10 text-fog sm:px-6">
          <a className="inline-flex min-h-11 items-center gap-2 hover:text-frost" href={repo}><GitHub className="size-5" aria-hidden="true" />Source code</a>
          <a className="inline-flex min-h-11 items-center gap-2 hover:text-frost" href={`${repo}#how-it-works`}><BookOpen className="size-5" aria-hidden="true" />How it works</a>
          <a className="inline-flex min-h-11 items-center gap-2 hover:text-frost" href={`${repo}/issues`}><MessageCircleQuestion className="size-5" aria-hidden="true" />Report a problem</a>
          <p className="w-full text-sm">Geometry Dash belongs to RobTop Games. Neither RobTop nor the Geode team has anything to do with Ruby.</p>
        </div>
      </footer>
    </>
  )
}
