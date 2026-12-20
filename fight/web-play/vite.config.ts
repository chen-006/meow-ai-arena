import { defineConfig } from 'vite';
import { resolve } from 'node:path';

export default defineConfig({
  build: {
    target: 'es2022',
    modulePreload: { polyfill: false },
    rollupOptions: {
      input: ['index', 'play', 'watch', 'replay', 'source'].map(p => resolve(__dirname, 'ep15', p + '.html')),
    },
  },
  worker: { format: 'es' },
  server: { host: '127.0.0.1', port: 4374 },
  preview: { host: '127.0.0.1', port: 4374 },
});
