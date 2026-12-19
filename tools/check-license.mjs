import { existsSync, readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const root = join(dirname(fileURLToPath(import.meta.url)), "..");
const errors = [];

function check(condition, message) {
  if (!condition) {
    errors.push(message);
  }
}

function read(path) {
  return readFileSync(join(root, path), "utf8");
}

const licensePath = join(root, "LICENSE");
check(existsSync(licensePath), "LICENSE is missing");

if (existsSync(licensePath)) {
  const license = read("LICENSE");
  check(
    /^# PolyForm Internal Use License 1\.0\.0\s*$/m.test(license),
    "LICENSE does not contain the PolyForm Internal Use 1.0.0 heading",
  );
  check(
    license.includes(
      "https://polyformproject.org/licenses/internal-use/1.0.0",
    ),
    "LICENSE does not link to the official PolyForm Internal Use 1.0.0 text",
  );
  check(
    license.includes("Required Notice: Copyright 2026 Artem Durynin"),
    "LICENSE lacks the Required Notice",
  );
  check(
    !/Draft for review|not an effective license grant|LicenseRef-SketchCAD-Source-Available-1\.0/.test(
      license,
    ),
    "LICENSE still contains the obsolete custom draft",
  );
}

check(
  !existsSync(join(root, "LICENSE.draft.md")),
  "LICENSE.draft.md must be removed",
);

const activeLicenseDocs = [
  "README.md",
  "AGENTS.md",
  "CLAUDE.md",
  "docs/modules/ROOT/pages/licensing.adoc",
  "docs/modules/ROOT/pages/product-vision.adoc",
  "docs/modules/ROOT/pages/decision-log.adoc",
  "docs/modules/ROOT/pages/backlog-0.1.adoc",
  "docs/modules/ROOT/pages/roadmap.adoc",
  "docs/modules/ROOT/pages/competitive-gap-solidcraft.adoc",
];

const licenseName = "PolyForm Internal Use 1.0.0";

for (const path of activeLicenseDocs) {
  const content = read(path);
  check(
    content.includes(licenseName),
    `${path} does not name ${licenseName}`,
  );
  check(
    !content.includes("LICENSE.draft.md"),
    `${path} still references LICENSE.draft.md`,
  );
}

check(
  !read("README.md").includes("license remains undecided"),
  "README.md still says the license is undecided",
);

for (const stale of [
  "Paid copies/access/bundles",
  "Free redistribution требует",
  "LicenseRef-SketchCAD-Source-Available-1.0",
]) {
  check(
    !read("docs/modules/ROOT/pages/licensing.adoc").includes(stale),
    `licensing.adoc still contains old policy: ${stale}`,
  );
}

for (const stale of [
  "Бесплатные изменённые сборки разрешаются",
  "НЕ вступивший в силу текст лицензии",
]) {
  check(
    !read("docs/modules/ROOT/pages/product-vision.adoc").includes(stale),
    `product-vision.adoc still contains old policy: ${stale}`,
  );
}

check(
  !read("docs/modules/ROOT/pages/backlog-0.1.adoc").includes(
    "free fork предоставляет source",
  ),
  "backlog-0.1.adoc still contains the old fork policy",
);

if (errors.length > 0) {
  for (const error of errors) {
    console.error(`FAIL: ${error}`);
  }
  process.exit(1);
}

console.log("PASS: PolyForm Internal Use 1.0.0 license package is consistent");
