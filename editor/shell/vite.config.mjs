import { defineConfig } from 'vite'
import weft from 'weft/vite'

export default defineConfig({
  base: './',
  plugins: [weft()],
  resolve: { preserveSymlinks: true },
  build: { outDir: 'dist', target: 'esnext', emptyOutDir: true },
})
