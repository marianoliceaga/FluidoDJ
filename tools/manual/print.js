// Prints an HTML file to PDF with the pre-installed Chromium (Playwright).
// Usage: node print.js <in.html> <out.pdf>
const { chromium } = require('playwright');
(async () => {
  const [input, output] = process.argv.slice(2);
  const browser = await chromium.launch();
  const page = await browser.newPage();
  await page.goto('file://' + require('path').resolve(input), { waitUntil: 'networkidle' });
  await page.pdf({ path: output, format: 'A4', printBackground: true, preferCSSPageSize: true,
                   displayHeaderFooter: true, headerTemplate: '<span></span>',
                   footerTemplate: '<div style="width:100%;text-align:center;font:8pt Inter,sans-serif;color:#888"><span class="pageNumber"></span></div>',
                   margin: { top: '18mm', bottom: '20mm', left: '16mm', right: '16mm' } });
  await browser.close();
})();
