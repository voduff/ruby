import tailwindcss from '@tailwindcss/vite'
import react from '@vitejs/plugin-react'
import { defineConfig } from 'vite'

export default defineConfig({
  base: '/ruby/', // GitHub Pages serves the site at voduff.github.io/ruby/
  plugins: [react(), tailwindcss()],
})
