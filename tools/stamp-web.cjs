// Adds a version to the page's links so browsers fetch the new build instead of a cached one
const fs = require("fs");
const file = "site/index.html";
const version = Date.now().toString(36);
fs.writeFileSync(file, fs.readFileSync(file, "utf8").replace(/(app\.js|[\w-]+\.css)"/g, `$1?v=${version}"`));

// the download page too
const page = "site/instalar/index.html";
if (fs.existsSync(page)) fs.writeFileSync(page, fs.readFileSync(page, "utf8").replace(/(instalar\.(?:js|css))"/g, `$1?v=${version}"`));
