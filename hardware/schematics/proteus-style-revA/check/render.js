const { chromium } = require('playwright');
const fs = require('fs');
(async () => {
  const svg = fs.readFileSync(process.argv[2], 'utf8');
  const html = `<!doctype html><html><head><meta charset="utf-8"><style>@page{size:420mm 297mm;margin:0}html,body{margin:0;padding:0}svg{display:block;width:420mm;height:297mm}</style></head><body>${svg}</body></html>`;
  const b = await chromium.launch({ executablePath: '/opt/pw-browsers/chromium-1194/chrome-linux/chrome' });
  const p = await b.newPage({ viewport: { width: 1588, height: 1123 }, deviceScaleFactor: Number(process.argv[5] || 2) });
  await p.setContent(html);
  await p.pdf({ path: process.argv[3], width: '420mm', height: '297mm', printBackground: true, pageRanges: '1' });
  await p.screenshot({ path: process.argv[4], fullPage: true });
  await b.close();
})();
