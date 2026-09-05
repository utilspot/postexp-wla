// RUN npm run clean

import { rm } from "node:fs/promises";
import { fileURLToPath } from "node:url";

const directories = [ "build", "dist", "node_modules" ];

for (const name of directories) {
  // Resolve against the project root, not the current working directory.
  const path = fileURLToPath(new URL(`../${name}`, import.meta.url));
  await rm(path, { recursive: true, force: true });
  console.log(`Removed ${name}`);
}
