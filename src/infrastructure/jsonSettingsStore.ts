import { mkdirSync, readFileSync, renameSync, writeFileSync } from "node:fs";
import { dirname } from "node:path";
import type { SettingsStore } from "../application/ports";
import { DEFAULT_SETTINGS } from "../domain/catalog";
import type { Settings } from "../domain/types";

export class JsonSettingsStore implements SettingsStore {
  constructor(private readonly file: string) {}

  load(): Settings {
    try {
      return { ...DEFAULT_SETTINGS, ...JSON.parse(readFileSync(this.file, "utf8")) };
    } catch {
      return { ...DEFAULT_SETTINGS };
    }
  }

  save(settings: Settings): void {
    mkdirSync(dirname(this.file), { recursive: true });
    // write then rename: a crash mid-write never leaves a half file (that would reset everything, custom coats included)
    const tmp = `${this.file}.tmp`;
    writeFileSync(tmp, JSON.stringify(settings, null, 2));
    renameSync(tmp, this.file);
  }
}
