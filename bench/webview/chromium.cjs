const { chromium } = require("playwright-core");
const { pathToFileURL } = require("node:url");

(async () => {
  const browser = await chromium.launch({ executablePath: process.env.CHROMIUM });
  try {
    const page = await browser.newPage();
    await page.goto(pathToFileURL("prototype/index.html").href);
    const click = (key) =>
      page
        .locator('[data-do="' + key + '"]:visible')
        .first()
        .click();
    await page.waitForSelector("#composer input");
    await click("toggle");
    await click("collapse");
    await page.click('[popovertarget="more"]');
    await page.waitForSelector("#more:popover-open");
    await click("groups");
    await page.waitForSelector("dialog[open]");
    console.log(
      await page.evaluate(() => ({
        userAgent: navigator.userAgent,
        tabs: document.querySelectorAll('aside nav [data-do^="tab:"]').length,
        webUSB: !!navigator.usb,
        webSerial: !!navigator.serial,
        showOpenFilePicker: !!window.showOpenFilePicker,
        webGPU: !!navigator.gpu,
      })),
    );
  } finally {
    await browser.close();
  }
})();
